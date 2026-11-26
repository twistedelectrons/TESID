#include <stddef.h>
#include <stdint.h>

#include <emscripten/emscripten.h>

#include "sid_engine.h"

extern "C" {

EMSCRIPTEN_KEEPALIVE
void sid_init(uint32_t sample_rate_hz) {
  sid_engine_init(sample_rate_hz);
  sid_engine_reset();
}

EMSCRIPTEN_KEEPALIVE
void sid_reset(void) {
  sid_engine_reset();
}

EMSCRIPTEN_KEEPALIVE
int sid_write(uint32_t addr, uint32_t value) {
  return sid_engine_write(static_cast<uint8_t>(addr & 0xffu),
                          static_cast<uint8_t>(value & 0xffu)) ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE
int16_t sid_clock(void) {
  return sid_engine_clock_sample();
}

EMSCRIPTEN_KEEPALIVE
void sid_process(int16_t *out, int32_t frames) {
  if (out == nullptr || frames <= 0) {
    return;
  }

  for (int32_t i = 0; i < frames; ++i) {
    out[i] = sid_engine_clock_sample();
  }
}

EMSCRIPTEN_KEEPALIVE
void sid_set_model(uint32_t model) {
  sid_engine_set_model(
      model == SID_ENGINE_MODEL_MOS6581 ? SID_ENGINE_MODEL_MOS6581
                                        : SID_ENGINE_MODEL_MOS8580);
}

EMSCRIPTEN_KEEPALIVE
void sid_set_filter_mode(uint32_t mode) {
  sid_engine_set_filter_mode(
      mode == SID_ENGINE_FILTER_MODE_SRR ? SID_ENGINE_FILTER_MODE_SRR
                                         : SID_ENGINE_FILTER_MODE_RESID);
}

EMSCRIPTEN_KEEPALIVE
void sid_set_waveform_alternates(uint32_t alternates) {
  sid_engine_set_waveform_alternates(
      static_cast<sid_engine_waveform_alternates_t>(alternates & 0x0fu));
}

EMSCRIPTEN_KEEPALIVE
uint32_t sid_pending_writes(void) {
  return sid_engine_pending_writes();
}

EMSCRIPTEN_KEEPALIVE
uint32_t sid_dropped_writes(void) {
  return sid_engine_dropped_writes();
}

}  // extern "C"
