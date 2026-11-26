#ifndef DRIVERS_AUDIO_GAIN_H
#define DRIVERS_AUDIO_GAIN_H
#include <stdint.h>

struct audio_gain_result_t {
  int16_t sample;
  bool clipped;
};

inline audio_gain_result_t audio_gain_saturate(int32_t scaled) {
  if (scaled > 32767) return {32767, true};
  if (scaled < -32768) return {-32768, true};
  return {static_cast<int16_t>(scaled), false};
}

// Q8 gain, symmetric rounding, and saturation instead of signed wraparound.
inline audio_gain_result_t audio_gain_apply(int16_t sample, uint16_t gain_q8) {
  const int32_t product = static_cast<int32_t>(sample) * gain_q8;
  return audio_gain_saturate((product + (product >= 0 ? 128 : -128)) / 256);
}

// DC-removed 12-bit ADC counts can span -4095..4095 during a DC step.
// Combine PCM16 conversion (*16) and Q8 gain (/256) before saturation,
// keeping the intermediate wide so large input excursions never wrap.
inline audio_gain_result_t audio_adc12_gain_apply(int32_t centered_adc, uint16_t gain_q8) {
  const int32_t product = centered_adc * gain_q8;
  return audio_gain_saturate((product + (product >= 0 ? 8 : -8)) / 16);
}
#endif
