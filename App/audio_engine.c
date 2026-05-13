#include "audio_engine.h"

#include <stddef.h>

#include "sid_project_config.h"

static audio_engine_config_t g_audio_engine = {
    SID_PROJECT_AUDIO_SAMPLE_RATE_HZ,
    SID_ENGINE_MODEL_MOS8580,
    SID_ENGINE_FILTER_MODE_RESID,
};

void audio_engine_init(const audio_engine_config_t *config) {
  if (config != NULL) {
    g_audio_engine = *config;
  } else {
    g_audio_engine.sample_rate_hz = SID_PROJECT_AUDIO_SAMPLE_RATE_HZ;
    g_audio_engine.sid_model = SID_ENGINE_MODEL_MOS8580;
    g_audio_engine.filter_mode = SID_ENGINE_FILTER_MODE_RESID;
  }

  sid_engine_init(g_audio_engine.sample_rate_hz);
  sid_engine_set_model(g_audio_engine.sid_model);
  sid_engine_set_filter_mode(g_audio_engine.filter_mode);
  sid_engine_reset();
}

void audio_engine_reset(void) {
  sid_engine_reset();
}

bool audio_engine_write_sid(uint8_t address, uint8_t data) {
  return sid_engine_write(address, data);
}

bool audio_engine_write_sid_instance(uint8_t sid_index, uint8_t address, uint8_t data) {
  return sid_engine_write_instance(sid_index, address, data);
}

bool audio_engine_set_model(sid_engine_model_t model) {
  if (model != SID_ENGINE_MODEL_MOS6581 && model != SID_ENGINE_MODEL_MOS8580) {
    return false;
  }

  g_audio_engine.sid_model = model;
  sid_engine_set_model(model);
  return true;
}

sid_engine_model_t audio_engine_sid_model(void) {
  g_audio_engine.sid_model = sid_engine_model();
  return g_audio_engine.sid_model;
}

const char *audio_engine_sid_model_name(void) {
  return audio_engine_sid_model() == SID_ENGINE_MODEL_MOS6581 ? "6581" : "8580";
}

bool audio_engine_set_filter_mode(sid_engine_filter_mode_t mode) {
  if (mode != SID_ENGINE_FILTER_MODE_RESID && mode != SID_ENGINE_FILTER_MODE_SRR) {
    return false;
  }

  g_audio_engine.filter_mode = mode;
  sid_engine_set_filter_mode(mode);
  return true;
}

sid_engine_filter_mode_t audio_engine_filter_mode(void) {
  g_audio_engine.filter_mode = sid_engine_filter_mode();
  return g_audio_engine.filter_mode;
}

const char *audio_engine_filter_mode_name(void) {
  return audio_engine_filter_mode() == SID_ENGINE_FILTER_MODE_SRR ? "srr" : "filter";
}

bool audio_engine_set_waveform_alternates(sid_engine_waveform_alternates_t alternates) {
  if ((alternates & ~0x0fu) != 0u) {
    return false;
  }

  sid_engine_set_waveform_alternates(alternates);
  return true;
}

sid_engine_waveform_alternates_t audio_engine_waveform_alternates(void) {
  return sid_engine_waveform_alternates();
}

void audio_engine_render(int16_t *buffer, size_t frames) {
  sid_engine_render(buffer, frames);
}

uint16_t audio_engine_pending_writes(void) {
  return sid_engine_pending_writes();
}

uint32_t audio_engine_dropped_writes(void) {
  return sid_engine_dropped_writes();
}

uint32_t audio_engine_sample_rate_hz(void) {
  return sid_engine_sample_rate_hz();
}

void audio_engine_note_host_activity(void) {
  sid_engine_note_host_activity();
}
