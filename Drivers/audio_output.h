#ifndef DRIVERS_AUDIO_OUTPUT_H
#define DRIVERS_AUDIO_OUTPUT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum audio_output_backend {
  AUDIO_OUTPUT_BACKEND_DAC1 = 0,
  AUDIO_OUTPUT_BACKEND_PT8211 = 1
} audio_output_backend_t;

typedef struct audio_output_config {
  uint32_t sample_rate_hz;
  /* PT8211 DMA requires a multiple of 8 frames for cache-line alignment. */
  size_t block_frames;
  audio_output_backend_t backend;
} audio_output_config_t;

bool audio_output_init(const audio_output_config_t *config);
void audio_output_service(void);
void audio_output_stop(void);
audio_output_backend_t audio_output_backend(void);
const char *audio_output_backend_name(void);
uint32_t audio_output_underrun_count(void);
uint32_t audio_output_i2s_transfer_count(void);
uint32_t audio_output_i2s_last_status(void);
uint32_t audio_output_i2s_error(void);
uint16_t audio_output_ring_used(void);
uint16_t audio_output_low_water_mark(void);

#ifdef __cplusplus
}
#endif

#endif  /* DRIVERS_AUDIO_OUTPUT_H */
