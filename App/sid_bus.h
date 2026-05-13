#ifndef APP_SID_BUS_H
#define APP_SID_BUS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void sid_bus_init(void);
void sid_bus_reset(void);
bool sid_bus_receive_write(uint8_t address, uint8_t data);
bool sid_bus_receive_write_instance(uint8_t sid_index, uint8_t address, uint8_t data);
void sid_bus_note_transport_activity(void);

#ifdef __cplusplus
}
#endif

#endif  /* APP_SID_BUS_H */
