#include "audio_gain.h"
#include "sid_project_config.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>

int main() {
  int previous = -32768;
  int default_previous = -32768;
  for (int delta = -4095; delta <= 4095; ++delta) {
    const int unity = delta * 16;
    const int expected = unity > 32767 ? 32767 : (unity < -32768 ? -32768 : unity);
    const auto result = audio_adc12_gain_apply(delta, 256);
    assert(result.sample == expected);
    assert(result.clipped == (unity != expected));
    const auto mute = audio_adc12_gain_apply(delta, 0);
    assert(mute.sample == 0 && !mute.clipped);
    const auto boosted = audio_adc12_gain_apply(delta, 819);
    assert(boosted.sample >= previous);
    previous = boosted.sample;
    const auto configured = audio_adc12_gain_apply(delta, SID_PROJECT_AUDIO_INPUT_GAIN_Q8);
    assert(configured.sample >= default_previous);
    default_previous = configured.sample;
  }
  assert(audio_adc12_gain_apply(256, 512).sample == 8192);
  assert(audio_adc12_gain_apply(-256, 512).sample == -8192);
  assert(audio_adc12_gain_apply(1023, 512).sample == 32736);
  assert(!audio_adc12_gain_apply(1023, 512).clipped);
  assert(audio_adc12_gain_apply(1024, 512).clipped);
  assert(audio_adc12_gain_apply(-1024, 512).sample == -32768);
  assert(!audio_adc12_gain_apply(-1024, 512).clipped);
  assert(audio_adc12_gain_apply(-1025, 512).clipped);
  assert(audio_adc12_gain_apply(256, 384).sample == 6144);
  assert(audio_adc12_gain_apply(-256, 384).sample == -6144);
  assert(audio_adc12_gain_apply(1365, 384).sample == 32760);
  assert(!audio_adc12_gain_apply(1365, 384).clipped);
  assert(!audio_adc12_gain_apply(-1365, 384).clipped);
  assert(audio_adc12_gain_apply(1366, 384).clipped);
  assert(audio_adc12_gain_apply(-1366, 384).clipped);
  assert(audio_adc12_gain_apply(256, 819).sample == 13104);
  assert(audio_adc12_gain_apply(-256, 819).sample == -13104);
  assert(audio_adc12_gain_apply(640, 819).sample == 32760);
  assert(audio_adc12_gain_apply(-640, 819).sample == -32760);
  assert(!audio_adc12_gain_apply(640, 819).clipped);
  assert(!audio_adc12_gain_apply(-640, 819).clipped);
  for (int delta : {-641, -4095, 641, 4095}) {
    const auto result = audio_adc12_gain_apply(delta, 819);
    assert(result.sample == (delta < 0 ? -32768 : 32767));
    assert(result.clipped);
  }
  // Maximum configurable gain also stays within int32_t arithmetic.
  assert(audio_adc12_gain_apply(4095, 65535).sample == 32767);
  assert(audio_adc12_gain_apply(-4095, 65535).sample == -32768);
  std::puts("PASS: ADC gain, full delta range, headroom boundaries and DC-step saturation");
}
