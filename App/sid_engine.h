#ifndef APP_SID_ENGINE_H
#define APP_SID_ENGINE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "sid_project_config.h"

/*
 * Project-local SID wrapper API.
 *
 * This header defines the boundary between firmware code and the future
 * third-party reSID import under ThirdParty/reSID/.
 *
 * Compliance note:
 * - reSID is third-party GPL code
 * - preserve upstream notices and license headers when importing it
 * - keep local changes documented in ThirdParty/reSID/README.import
 * - firmware linked with reSID must be distributed under GPL-compatible terms
 *
 * This note is informational only and not legal advice.
 */

#ifdef __cplusplus
extern "C" {
#endif

typedef enum sid_engine_model {
  SID_ENGINE_MODEL_MOS6581 = 0,
  SID_ENGINE_MODEL_MOS8580 = 1
} sid_engine_model_t;

typedef uint8_t sid_engine_waveform_alternates_t;

enum {
  SID_ENGINE_WAVEFORM_ALT_SAW_SINE = SID_PROJECT_TESID_WAVEFORM_ALT_SAW_SINE,
  SID_ENGINE_WAVEFORM_ALT_TRIANGLE_NES = SID_PROJECT_TESID_WAVEFORM_ALT_TRIANGLE_NES,
  SID_ENGINE_WAVEFORM_ALT_SQUARE_BIG = SID_PROJECT_TESID_WAVEFORM_ALT_SQUARE_BIG,
  SID_ENGINE_WAVEFORM_ALT_NOISE_NES = SID_PROJECT_TESID_WAVEFORM_ALT_NOISE_NES,
};

typedef enum sid_engine_filter_mode {
  SID_ENGINE_FILTER_MODE_RESID = 0,
  SID_ENGINE_FILTER_MODE_SRR = 1
} sid_engine_filter_mode_t;

/* Optional mono EXT IN source, called once per rendered sample. NULL = silence. */
typedef int16_t (*sid_engine_input_callback_t)(void);
void sid_engine_set_input_callback(sid_engine_input_callback_t callback);

void sid_engine_init(uint32_t sample_rate_hz);
void sid_engine_reset(void);
bool sid_engine_write(uint8_t addr, uint8_t data);
bool sid_engine_write_instance(uint8_t sid_index, uint8_t addr, uint8_t data);
/* Last published POTX, POTY, OSC3 and ENV3 values, packed low byte first. */
uint32_t sid_engine_readback_snapshot(void);
int16_t sid_engine_clock_sample(void);
void sid_engine_render(int16_t *buffer, size_t frames);
uint16_t sid_engine_pending_writes(void);
uint32_t sid_engine_dropped_writes(void);
void sid_engine_set_model(sid_engine_model_t model);
sid_engine_model_t sid_engine_model(void);
void sid_engine_set_filter_mode(sid_engine_filter_mode_t mode);
sid_engine_filter_mode_t sid_engine_filter_mode(void);
void sid_engine_set_waveform_alternates(sid_engine_waveform_alternates_t alternates);
sid_engine_waveform_alternates_t sid_engine_waveform_alternates(void);
uint32_t sid_engine_sample_rate_hz(void);
void sid_engine_note_host_activity(void);

#ifdef __cplusplus
}
#endif

#endif  /* APP_SID_ENGINE_H */
