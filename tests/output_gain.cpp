#include "audio_gain.h"
#include <cassert>
#include <cstdio>
int main() {
  for (int s = -32768; s <= 32767; ++s) {
    const auto unity = audio_gain_apply(s, 256);
    assert(unity.sample == s && !unity.clipped);
    const auto mute = audio_gain_apply(s, 0);
    assert(mute.sample == 0 && !mute.clipped);
  }
  assert(audio_gain_apply(1000, 362).sample == 1414);
  assert(audio_gain_apply(-1000, 362).sample == -1414);
  assert(audio_gain_apply(16853, 362).sample == 23831);
  assert(!audio_gain_apply(16853, 362).clipped);
  assert(audio_gain_apply(32767, 362).sample == 32767);
  assert(audio_gain_apply(32767, 362).clipped);
  assert(audio_gain_apply(-32768, 362).sample == -32768);
  assert(audio_gain_apply(-32768, 362).clipped);
  int previous = -32768;
  for (int s = -32768; s <= 32767; ++s) {
    const auto result = audio_gain_apply(s, 362);
    assert(result.sample >= previous);
    previous = result.sample;
  }
  std::puts("PASS: gain, full-range unity/mute, monotonicity and both saturation rails");
}
