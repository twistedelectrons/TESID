#ifndef DRIVERS_SID_BUS_SPI_H
#define DRIVERS_SID_BUS_SPI_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void sid_bus_spi_init(void);
void sid_bus_spi_poll(void);
bool sid_bus_spi_reset_active(void);
uint32_t sid_bus_spi_frame_count(void);
uint32_t sid_bus_spi_captured_writes(void);

#ifdef __cplusplus
}
#endif

#endif  /* DRIVERS_SID_BUS_SPI_H */
