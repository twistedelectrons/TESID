#ifndef TESID_SPI_PROTOCOL_H
#define TESID_SPI_PROTOCOL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * TESID SPI frame format:
 * - byte 0: [7:5] command, [4:0] argument
 * - byte 1: payload
 *
 * Responses are returned on the next frame because SPI slave transmit data is
 * prepared after the current frame has been received.
 */

#define TESID_SPI_PROTOCOL_VERSION 1u

#define TESID_SPI_CMD_NOP 0u
#define TESID_SPI_CMD_WRITE 1u
#define TESID_SPI_CMD_RESET 2u
#define TESID_SPI_CMD_PING 3u
#define TESID_SPI_CMD_STATUS 4u

#define TESID_SPI_STATUS_READY 0x01u
#define TESID_SPI_STATUS_RESET_ACTIVE 0x02u
#define TESID_SPI_STATUS_LAST_WRITE_OK 0x04u
#define TESID_SPI_STATUS_LAST_WRITE_DROPPED 0x08u

#define TESID_SPI_RESPONSE_ID0 0xA5u
#define TESID_SPI_RESPONSE_ID1 0x5Au
#define TESID_SPI_RESPONSE_STATUS_PREFIX 0x80u

static inline uint8_t tesid_spi_make_header(uint8_t command, uint8_t argument) {
  return (uint8_t)(((command & 0x07u) << 5) | (argument & 0x1Fu));
}

static inline uint8_t tesid_spi_header_command(uint8_t header) {
  return (uint8_t)((header >> 5) & 0x07u);
}

static inline uint8_t tesid_spi_header_argument(uint8_t header) {
  return (uint8_t)(header & 0x1Fu);
}

#ifdef __cplusplus
}
#endif

#endif  /* TESID_SPI_PROTOCOL_H */
