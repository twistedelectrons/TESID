#ifndef DRIVERS_AUDIO_INPUT_H
#define DRIVERS_AUDIO_INPUT_H
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
bool audio_input_init(uint32_t sample_rate_hz);
// Match the output divider when both peripherals derive from the same clock.
bool audio_input_set_sample_clock(uint32_t source_hz, uint32_t clocks_per_frame);
int16_t audio_input_read(void);
uint32_t audio_input_sample_count(void);
uint32_t audio_input_overrun_count(void);
uint32_t audio_input_underrun_count(void);
uint32_t audio_input_error(void);
uint32_t audio_input_clipped_count(void);
uint32_t audio_input_peak_abs(void);
uint32_t audio_input_adc_rail_count(void);
#ifdef __cplusplus
}
#endif
#endif
