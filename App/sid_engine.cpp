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

static_assert(kResidRegisterReplayCount <= SID_PROJECT_SID_REGISTER_COUNT,
              "reSID register replay count exceeds cached register image size");

struct SidQueuedWrite {
  uint8_t addr;
  uint8_t data;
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
          armsid_config_active(false),
          armsid_data_pending(false),
          host_activity_seen(false),
          initialized(false) {
      memset(registers, 0, sizeof(registers));
    }

    SID sid;
    uint8_t registers[SID_PROJECT_SID_REGISTER_COUNT];
    SidQueuedWrite pending_writes[SID_PROJECT_SID_WRITE_QUEUE_CAPACITY];
    volatile uint16_t pending_write_head;
    volatile uint16_t pending_write_tail;
    volatile uint32_t dropped_writes;
    uint8_t tesid_waveform_alt_stage;
    uint8_t armsid_config_stage;
    uint8_t armsid_pending_data;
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
  instance.armsid_config_active = false;
  instance.armsid_data_pending = false;
  if (clear_host_activity) {
    instance.host_activity_seen = false;
  }
  instance.sid.reset();
  instance.initialized = configureResidCore(instance);
}

void resetEngineState(bool clear_host_activity) {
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

bool queueWrite(SidEngineState::Instance &instance, uint8_t addr, uint8_t data) {
  instance.registers[addr] = data;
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

void renderInstance(SidEngineState::Instance &instance, int16_t *buffer, size_t frames) {
  if (!instance.host_activity_seen || !instance.initialized) {
    memset(buffer, 0, frames * sizeof(*buffer));
    return;
  }

  drainPendingWrites(instance, kWriteDrainBudget);

  cycle_count delta_cycles = nextRenderCycleCount(frames);
  size_t produced = 0u;

  while (produced < frames) {
    const int remaining = static_cast<int>(frames - produced);
    const int written =
        instance.sid.clock(delta_cycles, reinterpret_cast<short *>(buffer + produced), remaining);
    if (written > 0) {
      produced += static_cast<size_t>(written);
    }

    if (produced >= frames) {
      break;
    }

    if (delta_cycles <= 0) {
      delta_cycles = 1;
    }
  }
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

  if (handleTesidControlWrite(g_sid_engine.instances[sid_index], addr, data)) {
    return true;
  }

  return queueWrite(g_sid_engine.instances[sid_index], addr, data);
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
          g_sid_engine.instances[sid_index].sid.clock(static_cast<cycle_count>(delta_cycles));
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
