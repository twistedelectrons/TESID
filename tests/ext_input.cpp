#include "sid_engine.h"
#include <cassert>
#include <cmath>
#include <cstdio>
static unsigned calls;
static int16_t input() { return static_cast<int16_t>(6000 * std::sin(2 * 3.141592653589793 * (calls++ % 48) / 48)); }
static double energy(unsigned frames) {
  double sum = 0;
  int16_t block[64];
  for(unsigned i=0;i<frames/64;i++) {
    unsigned before=calls;
    sid_engine_render(block,64);
    assert(calls-before==64);
    for(auto x:block) sum+=double(x)*x;
  }
  return sum/frames;
}
int main() {
  sid_engine_init(48000);
  sid_engine_set_input_callback(input);
  sid_engine_write(0x18,15);
  energy(4096);
  double bypass=energy(4096);
  assert(bypass>100000);
  sid_engine_write(0x17,8); // Route EXT IN into filter, with no filter outputs selected.
  energy(4096);
  double muted=energy(4096);
  assert(muted<bypass/100);
  sid_engine_write(0x15,7);
  sid_engine_write(0x16,255);
  sid_engine_write(0x18,0x1f); // Low pass output enabled.
  energy(4096);
  double filtered=energy(4096);
  assert(filtered>100000);
  unsigned before=calls;
  sid_engine_clock_sample();
  assert(calls==before+1);
  sid_engine_set_input_callback(nullptr);
  int16_t block[64];
  sid_engine_render(block,64);
  assert(calls==before+1);
  std::printf("PASS: one input/sample; EXT IN bypass %.0f, muted %.0f, lowpass %.0f; detach and clock API\n",bypass,muted,filtered);
}
