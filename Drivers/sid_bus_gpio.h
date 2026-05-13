#ifndef DRIVERS_SID_BUS_GPIO_H
#define DRIVERS_SID_BUS_GPIO_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void sid_bus_gpio_init(void);
void sid_bus_gpio_poll(void);
bool sid_bus_gpio_reset_active(void);
uint32_t sid_bus_gpio_event_count(void);
uint32_t sid_bus_gpio_captured_writes(void);
uint32_t sid_bus_gpio_dropped_writes(void);
uint16_t sid_bus_gpio_pending_writes(void);
uint8_t sid_bus_gpio_last_sid(void);
uint8_t sid_bus_gpio_last_address(void);
uint8_t sid_bus_gpio_last_data(void);

#ifdef __cplusplus
}
#endif

#endif  /* DRIVERS_SID_BUS_GPIO_H */
