#include "sid_bus.h"

#include "audio_engine.h"

void sid_bus_init(void) {
}

void sid_bus_reset(void) {
  audio_engine_reset();
}

bool sid_bus_receive_write(uint8_t address, uint8_t data) {
  return sid_bus_receive_write_instance(0u, address, data);
}

bool sid_bus_receive_write_instance(uint8_t sid_index, uint8_t address, uint8_t data) {
  return audio_engine_write_sid_instance(sid_index, address, data);
}

void sid_bus_note_transport_activity(void) {
  audio_engine_note_host_activity();
}
