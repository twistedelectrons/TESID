#ifndef APP_AUDIO_ENGINE_H
#define APP_AUDIO_ENGINE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "sid_engine.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct audio_engine_config {
  uint32_t sample_rate_hz;
  sid_engine_model_t sid_model;
  sid_engine_filter_mode_t filter_mode;
} audio_engine_config_t;

void audio_engine_init(const audio_engine_config_t *config);
void audio_engine_reset(void);
bool audio_engine_write_sid(uint8_t address, uint8_t data);
bool audio_engine_write_sid_instance(uint8_t sid_index, uint8_t address, uint8_t data);
bool audio_engine_set_model(sid_engine_model_t model);
sid_engine_model_t audio_engine_sid_model(void);
const char *audio_engine_sid_model_name(void);
bool audio_engine_set_filter_mode(sid_engine_filter_mode_t mode);
sid_engine_filter_mode_t audio_engine_filter_mode(void);
const char *audio_engine_filter_mode_name(void);
bool audio_engine_set_waveform_alternates(sid_engine_waveform_alternates_t alternates);
sid_engine_waveform_alternates_t audio_engine_waveform_alternates(void);
void audio_engine_render(int16_t *buffer, size_t frames);
uint16_t audio_engine_pending_writes(void);
uint32_t audio_engine_dropped_writes(void);
uint32_t audio_engine_sample_rate_hz(void);
void audio_engine_note_host_activity(void);

#ifdef __cplusplus
}
#endif

#endif  /* APP_AUDIO_ENGINE_H */
