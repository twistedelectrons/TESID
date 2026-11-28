#include "sid_engine.h"

#include <string.h>

#include "sid.h"

/*
 * Project-local C++ wrapper around the vendored classic reSID 0.16-style core.
 *
 * The imported GPL source stays under ThirdParty/reSID/. This file is the
 * firmware-facing boundary and keeps STM32-specific code out of that subtree.
 */

namespace {

static_assert((SID_PROJECT_SID_WRITE_QUEUE_CAPACITY != 0u) &&
                  ((SID_PROJECT_SID_WRITE_QUEUE_CAPACITY &
                    (SID_PROJECT_SID_WRITE_QUEUE_CAPACITY - 1u)) == 0u),
              "SID write queue capacity must be a non-zero power of two");

constexpr uint16_t kWriteQueueMask = SID_PROJECT_SID_WRITE_QUEUE_CAPACITY - 1u;
constexpr uint16_t kWriteDrainBudget = SID_PROJECT_SID_WRITE_DRAIN_BUDGET;
constexpr uint8_t kTesidWaveformAltCmdMask = 0xF0u;
constexpr uint8_t kTesidFilterModeCmdMask = 0xFEu;
constexpr uint8_t kResidRegisterReplayCount = 25u;
constexpr uint8_t kSidVoiceCount = 3u;
constexpr uint8_t kSidVoiceStride = 7u;
constexpr uint8_t kSidFreqLo = 0u;
constexpr uint8_t kSidFreqHi = 1u;
constexpr uint8_t kSidControl = 4u;
constexpr uint8_t kSidFilterModeVolumeRegister = 0x18u;
constexpr uint8_t kSidFilterModeMask = 0x70u;
constexpr cycle_count kCircuitBendDetuneCycles = 180000;
constexpr cycle_count kCircuitBendDetuneUpdateCycles = 2048;
constexpr cycle_count kCircuitBendChainResetCycles = 2000000;
constexpr uint16_t kCircuitBendRangeBaseQ8 = 256u;
constexpr uint16_t kCircuitBendRangeMaxQ8 = 8192u;

static_assert(kResidRegisterReplayCount <= SID_PROJECT_SID_REGISTER_COUNT,
              "reSID register replay count exceeds cached register image size");

struct SidQueuedWrite {
  uint8_t addr;
  uint8_t data;
};

struct CircuitBendDetune {
  uint16_t current_frequency;
  cycle_count remaining_cycles;
  cycle_count update_cycles;
  bool active;
};

struct SidEngineState {
  struct Instance {
    Instance()
        : sid(),
          pending_write_head(0u),
          pending_write_tail(0u),
          dropped_writes(0u),
          tesid_waveform_alt_stage(0u),
          armsid_config_stage(0u),
          armsid_pending_data(0u),
          circuit_bend_rng(0x13579bdfu),
          circuit_bend_range_q8(kCircuitBendRangeBaseQ8),
          circuit_bend_chain_cycles(0),
          armsid_config_active(false),
          armsid_data_pending(false),
          host_activity_seen(false),
          initialized(false) {
      memset(registers, 0, sizeof(registers));
      memset(circuit_bend_detunes, 0, sizeof(circuit_bend_detunes));
    }

    SID sid;
    uint8_t registers[SID_PROJECT_SID_REGISTER_COUNT];
    SidQueuedWrite pending_writes[SID_PROJECT_SID_WRITE_QUEUE_CAPACITY];
    CircuitBendDetune circuit_bend_detunes[kSidVoiceCount];
    volatile uint16_t pending_write_head;
    volatile uint16_t pending_write_tail;
    volatile uint32_t dropped_writes;
    uint8_t tesid_waveform_alt_stage;
    uint8_t armsid_config_stage;
    uint8_t armsid_pending_data;
    uint32_t circuit_bend_rng;
    uint16_t circuit_bend_range_q8;
    cycle_count circuit_bend_chain_cycles;
    bool armsid_config_active;
    bool armsid_data_pending;
    bool host_activity_seen;
    bool initialized;
  };

  SidEngineState()
      : sample_rate_hz(SID_PROJECT_AUDIO_SAMPLE_RATE_HZ),
        sample_cycle_remainder(0u),
        model(SID_ENGINE_MODEL_MOS8580),
        filter_mode(SID_ENGINE_FILTER_MODE_RESID),
        waveform_alternates(SID_PROJECT_NES_TRIANGLE_DEFAULT != 0u ?
                            SID_ENGINE_WAVEFORM_ALT_TRIANGLE_NES : 0u) {
  }

  uint32_t sample_rate_hz;
  uint32_t sample_cycle_remainder;
  sid_engine_model_t model;
  sid_engine_filter_mode_t filter_mode;
  sid_engine_waveform_alternates_t waveform_alternates;
  Instance instances[SID_PROJECT_SID_INSTANCE_COUNT];
};

SidEngineState g_sid_engine;
sid_engine_input_callback_t g_input_callback = nullptr;
// A single aligned word lets the GPIO ISR read a coherent snapshot even
// when it interrupts reSID clocking or a register write.
volatile uint32_t g_readback_snapshot = 0x0000ffffu;

void publishReadback(SID &sid) {
  g_readback_snapshot = static_cast<uint32_t>(sid.read(0x19)) |
      (static_cast<uint32_t>(sid.read(0x1a)) << 8) |
      (static_cast<uint32_t>(sid.read(0x1b)) << 16) |
      (static_cast<uint32_t>(sid.read(0x1c)) << 24);
}

chip_model toResidModel(sid_engine_model_t model) {
  return model == SID_ENGINE_MODEL_MOS6581 ? MOS6581 : MOS8580;
}

bool configureResidCore(SidEngineState::Instance &instance) {
  instance.sid.set_chip_model(toResidModel(g_sid_engine.model));
  instance.sid.enable_filter(SID_PROJECT_RESID_ENABLE_FILTER != 0u);
  instance.sid.use_srr_filter(g_sid_engine.filter_mode == SID_ENGINE_FILTER_MODE_SRR);
  instance.sid.enable_external_filter(SID_PROJECT_RESID_ENABLE_EXTERNAL_FILTER != 0u);
  return instance.sid.set_sampling_parameters(static_cast<double>(SID_PROJECT_SID_CLOCK_HZ),
                                              SAMPLE_FAST,
                                              static_cast<double>(g_sid_engine.sample_rate_hz));
}

void clearPendingWrites(SidEngineState::Instance &instance) {
  instance.pending_write_tail = instance.pending_write_head;
}

void resetInstanceState(SidEngineState::Instance &instance, bool clear_host_activity) {
  memset(instance.registers, 0, sizeof(instance.registers));
  clearPendingWrites(instance);
  instance.dropped_writes = 0u;
  instance.tesid_waveform_alt_stage = 0u;
  instance.armsid_config_stage = 0u;
  instance.armsid_pending_data = 0u;
  instance.circuit_bend_rng = 0x13579bdfu;
  instance.circuit_bend_range_q8 = kCircuitBendRangeBaseQ8;
  instance.circuit_bend_chain_cycles = 0;
  memset(instance.circuit_bend_detunes, 0, sizeof(instance.circuit_bend_detunes));
  instance.armsid_config_active = false;
  instance.armsid_data_pending = false;
  if (clear_host_activity) {
    instance.host_activity_seen = false;
  }
  instance.sid.reset();
  instance.initialized = configureResidCore(instance);
}

void resetEngineState(bool clear_host_activity) {
  g_readback_snapshot = 0x0000ffffu;
  g_sid_engine.sample_cycle_remainder = 0u;
  for (size_t i = 0; i < SID_PROJECT_SID_INSTANCE_COUNT; ++i) {
    resetInstanceState(g_sid_engine.instances[i], clear_host_activity);
  }
}

uint16_t pendingWriteCount(const SidEngineState::Instance &instance) {
  return static_cast<uint16_t>(
      (instance.pending_write_head - instance.pending_write_tail) & kWriteQueueMask);
}

void drainPendingWrites(SidEngineState::Instance &instance, uint16_t max_writes) {
  uint16_t tail = instance.pending_write_tail;
  const uint16_t head = instance.pending_write_head;
  uint16_t drained = 0u;

  while (tail != head && drained < max_writes) {
    const SidQueuedWrite write = instance.pending_writes[tail];
    tail = static_cast<uint16_t>((tail + 1u) & kWriteQueueMask);
    instance.sid.write(write.addr, write.data);
    ++drained;
  }

  instance.pending_write_tail = tail;
}

bool enqueueWrite(SidEngineState::Instance &instance, uint8_t addr, uint8_t data) {
  const uint16_t head = instance.pending_write_head;
  const uint16_t next_head = static_cast<uint16_t>((head + 1u) & kWriteQueueMask);

  if (next_head == instance.pending_write_tail) {
    ++instance.dropped_writes;
    return false;
  }

  instance.pending_writes[head].addr = addr;
  instance.pending_writes[head].data = data;
  instance.pending_write_head = next_head;
  instance.host_activity_seen = true;
  return instance.initialized;
}

bool queueWrite(SidEngineState::Instance &instance, uint8_t addr, uint8_t data) {
  instance.registers[addr] = data;
  return enqueueWrite(instance, addr, data);
}

uint32_t nextCircuitBendRandom(SidEngineState::Instance &instance) {
  uint32_t x = instance.circuit_bend_rng;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  if (x == 0u) {
    x = 0x13579bdfu;
  }
  instance.circuit_bend_rng = x;
  return x;
}

uint16_t clampUnsigned16(int32_t value) {
  if (value < 0) {
    return 0u;
  }
  if (value > 0xffff) {
    return 0xffffu;
  }
  return static_cast<uint16_t>(value);
}

uint16_t nextCircuitBendRange(SidEngineState::Instance &instance) {
  if (instance.circuit_bend_chain_cycles > 0) {
    const uint32_t grown =
        static_cast<uint32_t>(instance.circuit_bend_range_q8) +
        ((static_cast<uint32_t>(instance.circuit_bend_range_q8) + 1u) >> 1);
    instance.circuit_bend_range_q8 =
        grown > kCircuitBendRangeMaxQ8 ? kCircuitBendRangeMaxQ8
                                       : static_cast<uint16_t>(grown);
  } else {
    instance.circuit_bend_range_q8 = kCircuitBendRangeBaseQ8;
  }

  instance.circuit_bend_chain_cycles = kCircuitBendChainResetCycles;
  return instance.circuit_bend_range_q8;
}

uint16_t storedVoiceFrequency(const SidEngineState::Instance &instance, uint8_t voice) {
  const uint8_t base = static_cast<uint8_t>(voice * kSidVoiceStride);
  return static_cast<uint16_t>(
      static_cast<uint16_t>(instance.registers[base + kSidFreqLo]) |
      static_cast<uint16_t>(instance.registers[base + kSidFreqHi] << 8));
}

bool voiceGateActive(const SidEngineState::Instance &instance, uint8_t voice) {
  const uint8_t base = static_cast<uint8_t>(voice * kSidVoiceStride);
  return (instance.registers[base + kSidControl] & 0x01u) != 0u;
}

void enqueueVoiceFrequency(SidEngineState::Instance &instance,
                           uint8_t voice,
                           uint16_t frequency) {
  const uint8_t base = static_cast<uint8_t>(voice * kSidVoiceStride);
  enqueueWrite(instance, static_cast<uint8_t>(base + kSidFreqLo),
               static_cast<uint8_t>(frequency & 0xffu));
  enqueueWrite(instance, static_cast<uint8_t>(base + kSidFreqHi),
               static_cast<uint8_t>(frequency >> 8));
}

void triggerCircuitBendDetune(SidEngineState::Instance &instance) {
  const uint16_t range_q8 = nextCircuitBendRange(instance);
  bool gated_voice_seen = false;
  for (uint8_t voice = 0u; voice < kSidVoiceCount; ++voice) {
    if (voiceGateActive(instance, voice) && storedVoiceFrequency(instance, voice) != 0u) {
      gated_voice_seen = true;
      break;
    }
  }

  for (uint8_t voice = 0u; voice < kSidVoiceCount; ++voice) {
    const uint16_t target = storedVoiceFrequency(instance, voice);
    if (target == 0u) {
      continue;
    }
    if (gated_voice_seen && !voiceGateActive(instance, voice)) {
      continue;
    }

    const uint32_t random = nextCircuitBendRandom(instance);
    const uint32_t depth = 8u + ((random >> 8) & 0x1fu);
    uint32_t magnitude = (static_cast<uint32_t>(target) * depth) >> 8;
    magnitude += 32u + ((random >> 16) & 0x7fu);
    magnitude = (magnitude * static_cast<uint32_t>(range_q8)) >> 8;
    if (magnitude < 64u) {
      magnitude = 64u;
    }

    const int32_t signed_delta =
        (random & 0x01u) != 0u ? static_cast<int32_t>(magnitude)
                               : -static_cast<int32_t>(magnitude);
    const uint16_t scattered =
        clampUnsigned16(static_cast<int32_t>(target) + signed_delta);

    CircuitBendDetune &detune = instance.circuit_bend_detunes[voice];
    detune.current_frequency = scattered;
    detune.remaining_cycles =
        kCircuitBendDetuneCycles + static_cast<cycle_count>((random >> 24) & 0x7fffu);
    detune.update_cycles = kCircuitBendDetuneUpdateCycles;
    detune.active = true;
    enqueueVoiceFrequency(instance, voice, scattered);
  }
}

void advanceCircuitBendDetunes(SidEngineState::Instance &instance, cycle_count cycles) {
  if (cycles <= 0) {
    return;
  }

  if (instance.circuit_bend_chain_cycles > 0) {
    if (cycles >= instance.circuit_bend_chain_cycles) {
      instance.circuit_bend_chain_cycles = 0;
      instance.circuit_bend_range_q8 = kCircuitBendRangeBaseQ8;
    } else {
      instance.circuit_bend_chain_cycles -= cycles;
    }
  }

  for (uint8_t voice = 0u; voice < kSidVoiceCount; ++voice) {
    CircuitBendDetune &detune = instance.circuit_bend_detunes[voice];
    if (!detune.active) {
      continue;
    }

    const uint16_t target = storedVoiceFrequency(instance, voice);
    const cycle_count before_cycles = detune.remaining_cycles;

    if (target == 0u || cycles >= before_cycles) {
      detune.active = false;
      detune.current_frequency = target;
      enqueueVoiceFrequency(instance, voice, target);
      continue;
    }

    detune.remaining_cycles = before_cycles - cycles;
    detune.update_cycles -= cycles;
    if (detune.update_cycles > 0) {
      continue;
    }

    const int32_t difference =
        static_cast<int32_t>(detune.current_frequency) - static_cast<int32_t>(target);
    if (difference == 0) {
      detune.active = false;
      continue;
    }

    int32_t next_frequency =
        static_cast<int32_t>(target) +
        static_cast<int32_t>(
            (static_cast<int64_t>(difference) * detune.remaining_cycles) / before_cycles);
    if (next_frequency == static_cast<int32_t>(detune.current_frequency)) {
      next_frequency += difference > 0 ? -1 : 1;
    }

    detune.current_frequency = clampUnsigned16(next_frequency);
    detune.update_cycles = kCircuitBendDetuneUpdateCycles;
    enqueueVoiceFrequency(instance, voice, detune.current_frequency);
  }
}

void restoreRegisterImage(SidEngineState::Instance &instance,
                          const uint8_t *register_image,
                          bool had_host_activity) {
  if (register_image == nullptr) {
    return;
  }

  memcpy(instance.registers, register_image, sizeof(instance.registers));

  if (!had_host_activity || !instance.initialized) {
    instance.host_activity_seen = had_host_activity;
    return;
  }

  instance.host_activity_seen = true;
  for (uint8_t addr = 0u; addr < kResidRegisterReplayCount; ++addr) {
    queueWrite(instance, addr, register_image[addr]);
  }
}

void reconfigureInstancesPreservingState(void) {
  g_readback_snapshot = 0x0000ffffu;
  uint8_t register_images[SID_PROJECT_SID_INSTANCE_COUNT][SID_PROJECT_SID_REGISTER_COUNT];
  bool host_activity_seen[SID_PROJECT_SID_INSTANCE_COUNT];

  for (size_t i = 0; i < SID_PROJECT_SID_INSTANCE_COUNT; ++i) {
    memcpy(register_images[i], g_sid_engine.instances[i].registers, sizeof(register_images[i]));
    host_activity_seen[i] = g_sid_engine.instances[i].host_activity_seen;
  }

  g_sid_engine.sample_cycle_remainder = 0u;

  for (size_t i = 0; i < SID_PROJECT_SID_INSTANCE_COUNT; ++i) {
    resetInstanceState(g_sid_engine.instances[i], false);
    restoreRegisterImage(g_sid_engine.instances[i], register_images[i], host_activity_seen[i]);
  }
}

cycle_count nextRenderCycleCount(size_t frames) {
  if (g_sid_engine.sample_rate_hz == 0u) {
    return 0u;
  }

  const uint64_t accumulator =
      static_cast<uint64_t>(g_sid_engine.sample_cycle_remainder) +
      (static_cast<uint64_t>(SID_PROJECT_SID_CLOCK_HZ) * frames);
  const uint64_t cycles = accumulator / g_sid_engine.sample_rate_hz;
  g_sid_engine.sample_cycle_remainder =
      static_cast<uint32_t>(accumulator % g_sid_engine.sample_rate_hz);

  return static_cast<cycle_count>(cycles);
}

uint32_t nextSampleCycleCount() {
  if (g_sid_engine.sample_rate_hz == 0u) {
    return 0u;
  }

  const uint64_t accumulator =
      static_cast<uint64_t>(g_sid_engine.sample_cycle_remainder) +
      SID_PROJECT_SID_CLOCK_HZ;
  const uint64_t cycles = accumulator / g_sid_engine.sample_rate_hz;
  g_sid_engine.sample_cycle_remainder =
      static_cast<uint32_t>(accumulator % g_sid_engine.sample_rate_hz);

  return static_cast<uint32_t>(cycles);
}

void renderInstance(SidEngineState::Instance &instance, int16_t *buffer, size_t frames) {
  if (!instance.host_activity_seen || !instance.initialized) {
    memset(buffer, 0, frames * sizeof(*buffer));
    return;
  }

  drainPendingWrites(instance, kWriteDrainBudget);

  cycle_count delta_cycles = nextRenderCycleCount(frames);
  const cycle_count elapsed_cycles = delta_cycles;
  size_t produced = 0u;
  bool input_loaded = false;

  while (produced < frames) {
    // With EXT IN attached, stop at every output sample boundary.
    if (g_input_callback != nullptr && !input_loaded) {
      instance.sid.input(g_input_callback());
      input_loaded = true;
    }
    const int remaining = g_input_callback != nullptr ? 1 : static_cast<int>(frames - produced);
    const int written =
        instance.sid.clock(delta_cycles, reinterpret_cast<short *>(buffer + produced), remaining);
    if (written > 0) {
      produced += static_cast<size_t>(written);
      input_loaded = false;
    }

    if (produced >= frames) {
      break;
    }

    if (delta_cycles <= 0) {
      delta_cycles = 1;
    }
  }

  advanceCircuitBendDetunes(instance, elapsed_cycles);
#if defined(TESID_SID_RW_ENABLED)
  publishReadback(instance.sid);
#endif
}

bool handleTesidControlWrite(SidEngineState::Instance &instance, uint8_t addr, uint8_t data) {
  if (addr == SID_PROJECT_TESID_FILTER_MODE_REGISTER) {
    if ((data & kTesidFilterModeCmdMask) == SID_PROJECT_TESID_FILTER_MODE_CMD_BASE) {
      sid_engine_set_filter_mode((data & 0x01u) != 0u ? SID_ENGINE_FILTER_MODE_SRR
                                                      : SID_ENGINE_FILTER_MODE_RESID);
    }
    return true;
  }

  if (instance.armsid_config_active) {
    if (addr == SID_PROJECT_ARMSID_CONFIG_DATA_REGISTER) {
      instance.armsid_pending_data = data;
      instance.armsid_data_pending = true;
      return true;
    }

    if (addr == SID_PROJECT_ARMSID_CONFIG_COMMAND_REGISTER) {
      if (instance.armsid_data_pending &&
          data == SID_PROJECT_ARMSID_CONFIG_COMMAND_EMULATION) {
        if (instance.armsid_pending_data == SID_PROJECT_ARMSID_CONFIG_EMULATION_6581) {
          sid_engine_set_model(SID_ENGINE_MODEL_MOS6581);
        } else if (instance.armsid_pending_data ==
                   SID_PROJECT_ARMSID_CONFIG_EMULATION_8580) {
          sid_engine_set_model(SID_ENGINE_MODEL_MOS8580);
        }
      }

      instance.armsid_data_pending = false;
      return true;
    }

    if (addr == SID_PROJECT_ARMSID_CONFIG_SIGNAL_REGISTER) {
      if (data == 0u) {
        instance.armsid_config_active = false;
      }
      instance.armsid_data_pending = false;
      return true;
    }
  }

  if (addr == SID_PROJECT_TESID_WAVEFORM_ALT_STAGE1_REGISTER) {
    instance.tesid_waveform_alt_stage =
        data == SID_PROJECT_TESID_WAVEFORM_ALT_STAGE1_VALUE ? 1u : 0u;
    instance.armsid_config_stage =
        data == SID_PROJECT_ARMSID_CONFIG_STAGE1_VALUE ? 1u : 0u;
    return true;
  }

  if (addr == SID_PROJECT_TESID_WAVEFORM_ALT_STAGE2_REGISTER) {
    if (instance.tesid_waveform_alt_stage == 1u &&
        data == SID_PROJECT_TESID_WAVEFORM_ALT_STAGE2_VALUE) {
      instance.tesid_waveform_alt_stage = 2u;
    } else {
      instance.tesid_waveform_alt_stage = 0u;
    }

    if (instance.armsid_config_stage == 1u &&
        data == SID_PROJECT_ARMSID_CONFIG_STAGE2_VALUE) {
      instance.armsid_config_stage = 2u;
    } else {
      instance.armsid_config_stage = 0u;
    }
    return true;
  }

  if (addr != SID_PROJECT_TESID_WAVEFORM_ALT_STAGE3_REGISTER) {
    return false;
  }

  if (instance.armsid_config_stage == 2u &&
      data == SID_PROJECT_ARMSID_CONFIG_STAGE3_VALUE) {
    instance.armsid_config_stage = 0u;
    instance.armsid_config_active = true;
    instance.armsid_data_pending = false;
    return true;
  }

  instance.armsid_config_stage = 0u;

  if (instance.tesid_waveform_alt_stage != 2u ||
      (data & kTesidWaveformAltCmdMask) != SID_PROJECT_TESID_WAVEFORM_ALT_CMD_BASE) {
    instance.tesid_waveform_alt_stage = 0u;
    return true;
  }

  instance.tesid_waveform_alt_stage = 0u;
  sid_engine_set_waveform_alternates(data & 0x0fu);
  return true;
}

}  // namespace

extern "C" {

uint32_t sid_engine_readback_snapshot(void) {
  return g_readback_snapshot;
}

void sid_engine_set_input_callback(sid_engine_input_callback_t callback) {
  g_input_callback = callback;
  if (callback == nullptr) {
    for (auto &instance : g_sid_engine.instances) {
      instance.sid.input(0);
    }
  }
}

void sid_engine_init(uint32_t sample_rate_hz) {
  g_sid_engine.sample_rate_hz =
      sample_rate_hz != 0u ? sample_rate_hz : SID_PROJECT_AUDIO_SAMPLE_RATE_HZ;
  sid_engine_set_waveform_alternates(g_sid_engine.waveform_alternates);
  resetEngineState(true);
}

void sid_engine_reset(void) {
  resetEngineState(true);
}

bool sid_engine_write(uint8_t addr, uint8_t data) {
  return sid_engine_write_instance(0u, addr, data);
}

bool sid_engine_write_instance(uint8_t sid_index, uint8_t addr, uint8_t data) {
  if (sid_index >= SID_PROJECT_SID_INSTANCE_COUNT || addr >= SID_PROJECT_SID_REGISTER_COUNT) {
    return false;
  }

  SidEngineState::Instance &instance = g_sid_engine.instances[sid_index];

  if (handleTesidControlWrite(instance, addr, data)) {
    return true;
  }

  const bool circuit_bend_mode =
      g_sid_engine.filter_mode == SID_ENGINE_FILTER_MODE_SRR &&
      addr == kSidFilterModeVolumeRegister;
  const uint8_t old_mode_bits = instance.registers[addr] & kSidFilterModeMask;
  const bool queued = queueWrite(instance, addr, data);

  if (circuit_bend_mode) {
    const uint8_t new_mode_bits = data & kSidFilterModeMask;
    if (new_mode_bits != old_mode_bits) {
      triggerCircuitBendDetune(instance);
    }
  }

  return queued;
}

int16_t sid_engine_clock_sample(void) {
#if SID_PROJECT_SID_INSTANCE_COUNT == 1u
  SidEngineState::Instance &instance = g_sid_engine.instances[0];
  if (!instance.host_activity_seen || !instance.initialized) {
    return 0;
  }

  const uint16_t pending = pendingWriteCount(instance);
  if (pending != 0u) {
    drainPendingWrites(instance, pending);
  }

  instance.sid.input(g_input_callback != nullptr ? g_input_callback() : 0);
  const uint32_t delta_cycles = nextSampleCycleCount();
  if (delta_cycles != 0u) {
    instance.sid.clock(static_cast<cycle_count>(delta_cycles));
    advanceCircuitBendDetunes(instance, static_cast<cycle_count>(delta_cycles));
  }
#if defined(TESID_SID_RW_ENABLED)
  publishReadback(instance.sid);
#endif

  return static_cast<int16_t>(instance.sid.output());
#else
  bool active_instance_seen = false;
  for (size_t sid_index = 0; sid_index < SID_PROJECT_SID_INSTANCE_COUNT; ++sid_index) {
    SidEngineState::Instance &instance = g_sid_engine.instances[sid_index];
    if (!instance.host_activity_seen || !instance.initialized) {
      continue;
    }

    const uint16_t pending = pendingWriteCount(instance);
    if (pending != 0u) {
      drainPendingWrites(instance, pending);
    }
    active_instance_seen = true;
  }

  if (!active_instance_seen) {
    return 0;
  }

  const uint32_t delta_cycles = nextSampleCycleCount();
  if (delta_cycles != 0u) {
    for (size_t sid_index = 0; sid_index < SID_PROJECT_SID_INSTANCE_COUNT; ++sid_index) {
      SidEngineState::Instance &instance = g_sid_engine.instances[sid_index];
      if (instance.host_activity_seen && instance.initialized) {
        instance.sid.clock(static_cast<cycle_count>(delta_cycles));
        advanceCircuitBendDetunes(instance, static_cast<cycle_count>(delta_cycles));
      }
    }
  }

  int32_t mixed_sample = 0;
  size_t active_outputs = 0u;
  for (size_t sid_index = 0; sid_index < SID_PROJECT_SID_INSTANCE_COUNT; ++sid_index) {
    SidEngineState::Instance &instance = g_sid_engine.instances[sid_index];
    if (!instance.host_activity_seen || !instance.initialized) {
      continue;
    }

    mixed_sample += static_cast<int16_t>(instance.sid.output());
    ++active_outputs;
  }

  if (active_outputs > 1u) {
    mixed_sample /= static_cast<int32_t>(active_outputs);
  }

  if (mixed_sample > 32767) {
    mixed_sample = 32767;
  } else if (mixed_sample < -32768) {
    mixed_sample = -32768;
  }

  return static_cast<int16_t>(mixed_sample);
#endif
}

void sid_engine_render(int16_t *buffer, size_t frames) {
  if (buffer == nullptr || frames == 0u) {
    return;
  }

  if (SID_PROJECT_AUDIO_CHANNELS == 0u) {
    return;
  }

  if (g_sid_engine.sample_rate_hz == 0u) {
    memset(buffer, 0, frames * SID_PROJECT_AUDIO_CHANNELS * sizeof(*buffer));
    return;
  }

#if SID_PROJECT_SID_INSTANCE_COUNT == 1u
  SidEngineState::Instance &instance = g_sid_engine.instances[0];
  renderInstance(instance, buffer, frames);
#else
  for (size_t i = 0; i < frames; ++i) {
    for (size_t sid_index = 0; sid_index < SID_PROJECT_SID_INSTANCE_COUNT; ++sid_index) {
      if (g_sid_engine.instances[sid_index].host_activity_seen) {
        drainPendingWrites(g_sid_engine.instances[sid_index], kWriteDrainBudget);
      }
    }

    const uint32_t delta_cycles = nextSampleCycleCount();
    if (delta_cycles != 0u) {
      for (size_t sid_index = 0; sid_index < SID_PROJECT_SID_INSTANCE_COUNT; ++sid_index) {
        if (g_sid_engine.instances[sid_index].host_activity_seen &&
            g_sid_engine.instances[sid_index].initialized) {
          SidEngineState::Instance &instance = g_sid_engine.instances[sid_index];
          instance.sid.clock(static_cast<cycle_count>(delta_cycles));
          advanceCircuitBendDetunes(instance, static_cast<cycle_count>(delta_cycles));
        }
      }
    }

    int32_t mixed_sample = 0;
    size_t active_outputs = 0u;
    for (size_t sid_index = 0; sid_index < SID_PROJECT_SID_INSTANCE_COUNT; ++sid_index) {
      SidEngineState::Instance &instance = g_sid_engine.instances[sid_index];
      if (instance.host_activity_seen && instance.initialized) {
        mixed_sample += static_cast<int16_t>(instance.sid.output());
        ++active_outputs;
      }
    }

    if (active_outputs > 1u) {
      mixed_sample /= static_cast<int32_t>(active_outputs);
    }

    if (mixed_sample > 32767) {
      mixed_sample = 32767;
    } else if (mixed_sample < -32768) {
      mixed_sample = -32768;
    }

    buffer[i] = static_cast<int16_t>(mixed_sample);
  }
#endif
}

uint16_t sid_engine_pending_writes(void) {
  uint16_t pending = 0u;
  for (size_t i = 0; i < SID_PROJECT_SID_INSTANCE_COUNT; ++i) {
    pending = static_cast<uint16_t>(pending + pendingWriteCount(g_sid_engine.instances[i]));
  }
  return pending;
}

uint32_t sid_engine_dropped_writes(void) {
  uint32_t dropped = 0u;
  for (size_t i = 0; i < SID_PROJECT_SID_INSTANCE_COUNT; ++i) {
    dropped += g_sid_engine.instances[i].dropped_writes;
  }
  return dropped;
}

void sid_engine_set_model(sid_engine_model_t model) {
  if (model != SID_ENGINE_MODEL_MOS6581 && model != SID_ENGINE_MODEL_MOS8580) {
    return;
  }

  if (g_sid_engine.model == model) {
    return;
  }

  g_sid_engine.model = model;
  reconfigureInstancesPreservingState();
}

sid_engine_model_t sid_engine_model(void) {
  return g_sid_engine.model;
}

void sid_engine_set_filter_mode(sid_engine_filter_mode_t mode) {
  if (mode != SID_ENGINE_FILTER_MODE_RESID && mode != SID_ENGINE_FILTER_MODE_SRR) {
    return;
  }

  if (g_sid_engine.filter_mode == mode) {
    return;
  }

  g_sid_engine.filter_mode = mode;
  reconfigureInstancesPreservingState();
}

sid_engine_filter_mode_t sid_engine_filter_mode(void) {
  return g_sid_engine.filter_mode;
}

void sid_engine_set_waveform_alternates(sid_engine_waveform_alternates_t alternates) {
  alternates &= 0x0fu;
  g_sid_engine.waveform_alternates = alternates;
  WaveformGenerator::use_waveform_alternates(alternates);
}

sid_engine_waveform_alternates_t sid_engine_waveform_alternates(void) {
  return g_sid_engine.waveform_alternates;
}

uint32_t sid_engine_sample_rate_hz(void) {
  return g_sid_engine.sample_rate_hz;
}

void sid_engine_note_host_activity(void) {
  /* Per-instance writes mark activity; this hook is kept for API compatibility. */
}

}  // extern "C"
