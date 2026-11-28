#include "sid_engine.h"

#include <cassert>
#include <cstdio>

int main() {
  sid_engine_init(48000);
  assert(sid_engine_readback_snapshot() == 0x0000ffffu);

  assert(sid_engine_write(0x0e, 0x64));  // Voice 3 frequency low
  assert(sid_engine_write(0x0f, 0x20));  // Voice 3 frequency high
  assert(sid_engine_write(0x13, 0x00));  // Fast attack
  assert(sid_engine_write(0x14, 0xf0));  // Full sustain
  assert(sid_engine_write(0x12, 0x21));  // Saw + gate

  int16_t block[64];
  sid_engine_render(block, 64);
  const uint32_t first = sid_engine_readback_snapshot();
  assert((first & 0xffffu) == 0xffffu);
  assert((first >> 24) != 0);  // ENV3 rises after note-on.
  sid_engine_render(block, 64);
  const uint32_t second = sid_engine_readback_snapshot();
  assert((first & 0x00ff0000u) != (second & 0x00ff0000u));  // OSC3 advances.

  sid_engine_reset();
  assert(sid_engine_readback_snapshot() == 0x0000ffffu);
  std::puts("PASS: POT defaults, live OSC3/ENV3, and reset");
}
