#include "sid_bus_spi.h"

#include <Arduino.h>

#include "sid_bus.h"
#include "sid_project_config.h"
#include "tesid_pinmap.h"
#include "tesid_spi_protocol.h"

namespace {

SPI_HandleTypeDef g_hspi2 = {};
volatile bool g_transfer_armed = false;
volatile bool g_reset_active = false;
volatile bool g_last_write_ok = true;
volatile uint32_t g_frame_count = 0;
volatile uint32_t g_captured_writes = 0;

uint8_t g_rx_frame[2] = {0u, 0u};
uint8_t g_tx_frame[2] = {TESID_SPI_RESPONSE_STATUS_PREFIX | TESID_SPI_STATUS_READY,
                         TESID_SPI_PROTOCOL_VERSION};

void prepareStatusResponse(void) {
  uint8_t flags = TESID_SPI_STATUS_READY;

  if (g_reset_active) {
    flags |= TESID_SPI_STATUS_RESET_ACTIVE;
  }

  if (g_last_write_ok) {
    flags |= TESID_SPI_STATUS_LAST_WRITE_OK;
  } else {
    flags |= TESID_SPI_STATUS_LAST_WRITE_DROPPED;
  }

  g_tx_frame[0] = (uint8_t)(TESID_SPI_RESPONSE_STATUS_PREFIX | flags);
  g_tx_frame[1] = TESID_SPI_PROTOCOL_VERSION;
}

void prepareIdResponse(void) {
  g_tx_frame[0] = TESID_SPI_RESPONSE_ID0;
  g_tx_frame[1] = TESID_SPI_RESPONSE_ID1;
}

void configureInputPin(GPIO_TypeDef *port, uint16_t pin_mask) {
  GPIO_InitTypeDef gpio = {};
  gpio.Pin = pin_mask;
  gpio.Mode = GPIO_MODE_INPUT;
  gpio.Pull = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(port, &gpio);
}

void configureResetPin(void) {
  __HAL_RCC_GPIOA_CLK_ENABLE();
  configureInputPin(TESID_PORT_SID_RES, TESID_MASK_SID_RES);
}

void configureSpiPins(void) {
  __HAL_RCC_GPIOB_CLK_ENABLE();

  GPIO_InitTypeDef gpio = {};
  gpio.Pin = TESID_MASK_SPI_PINS;
  gpio.Mode = GPIO_MODE_AF_PP;
  gpio.Pull = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  gpio.Alternate = GPIO_AF5_SPI2;
  HAL_GPIO_Init(TESID_PORT_SPI, &gpio);
}

bool resetAsserted(void) {
  return (TESID_PORT_SID_RES->IDR & TESID_MASK_SID_RES) == 0u;
}

void startTransfer(void) {
  g_transfer_armed = false;

  if (HAL_SPI_GetState(&g_hspi2) != HAL_SPI_STATE_READY) {
    return;
  }

  if (HAL_SPI_TransmitReceive_IT(&g_hspi2, g_tx_frame, g_rx_frame,
                                 sizeof(g_rx_frame)) == HAL_OK) {
    g_transfer_armed = true;
  }
}

void processFrame(uint8_t header, uint8_t payload) {
  const uint8_t command = tesid_spi_header_command(header);
  const uint8_t argument = tesid_spi_header_argument(header);

  ++g_frame_count;
  sid_bus_note_transport_activity();

  switch (command) {
    case TESID_SPI_CMD_WRITE:
      if (g_reset_active) {
        g_last_write_ok = false;
      } else {
        g_last_write_ok = sid_bus_receive_write(argument, payload);
        if (g_last_write_ok) {
          ++g_captured_writes;
        }
      }
      prepareStatusResponse();
      break;

    case TESID_SPI_CMD_RESET:
      sid_bus_reset();
      g_last_write_ok = true;
      prepareStatusResponse();
      break;

    case TESID_SPI_CMD_PING:
      g_last_write_ok = true;
      prepareIdResponse();
      break;

    case TESID_SPI_CMD_STATUS:
    case TESID_SPI_CMD_NOP:
    default:
      prepareStatusResponse();
      break;
  }
}

void initSpiPeripheral(void) {
  __HAL_RCC_SPI2_CLK_ENABLE();

  g_hspi2.Instance = SPI2;
  g_hspi2.Init.Mode = SPI_MODE_SLAVE;
  g_hspi2.Init.Direction = SPI_DIRECTION_2LINES;
  g_hspi2.Init.DataSize = SPI_DATASIZE_8BIT;
  g_hspi2.Init.CLKPolarity = SPI_POLARITY_LOW;
  g_hspi2.Init.CLKPhase = SPI_PHASE_1EDGE;
  g_hspi2.Init.NSS = SPI_NSS_HARD_INPUT;
  g_hspi2.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_2;
  g_hspi2.Init.FirstBit = SPI_FIRSTBIT_MSB;
  g_hspi2.Init.TIMode = SPI_TIMODE_DISABLE;
  g_hspi2.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
  g_hspi2.Init.CRCPolynomial = 7u;
  g_hspi2.Init.CRCLength = SPI_CRC_LENGTH_DATASIZE;
  g_hspi2.Init.NSSPMode = SPI_NSS_PULSE_DISABLE;
  g_hspi2.Init.NSSPolarity = SPI_NSS_POLARITY_LOW;
  g_hspi2.Init.FifoThreshold = SPI_FIFO_THRESHOLD_01DATA;
  g_hspi2.Init.TxCRCInitializationPattern = SPI_CRC_INITIALIZATION_ALL_ZERO_PATTERN;
  g_hspi2.Init.RxCRCInitializationPattern = SPI_CRC_INITIALIZATION_ALL_ZERO_PATTERN;
  g_hspi2.Init.MasterSSIdleness = SPI_MASTER_SS_IDLENESS_00CYCLE;
  g_hspi2.Init.MasterInterDataIdleness = SPI_MASTER_INTERDATA_IDLENESS_00CYCLE;
  g_hspi2.Init.MasterReceiverAutoSusp = SPI_MASTER_RX_AUTOSUSP_DISABLE;
  g_hspi2.Init.MasterKeepIOState = SPI_MASTER_KEEP_IO_STATE_DISABLE;
  g_hspi2.Init.IOSwap = SPI_IO_SWAP_DISABLE;

  HAL_SPI_Init(&g_hspi2);
  HAL_NVIC_SetPriority(SPI2_IRQn, 5u, 0u);
  HAL_NVIC_EnableIRQ(SPI2_IRQn);
}

}  // namespace

extern "C" {

void sid_bus_spi_init(void) {
  configureResetPin();
  configureSpiPins();
  initSpiPeripheral();

  g_reset_active = resetAsserted();
  g_last_write_ok = true;
  prepareStatusResponse();
  startTransfer();
}

void sid_bus_spi_poll(void) {
  const bool reset_active = resetAsserted();
  const bool previous_reset_active = g_reset_active;
  g_reset_active = reset_active;

  if (reset_active && !previous_reset_active) {
    sid_bus_reset();
    g_last_write_ok = true;
    prepareStatusResponse();
  }

  if (!g_transfer_armed && HAL_SPI_GetState(&g_hspi2) == HAL_SPI_STATE_READY) {
    startTransfer();
  }
}

bool sid_bus_spi_reset_active(void) {
  return g_reset_active;
}

uint32_t sid_bus_spi_frame_count(void) {
  return g_frame_count;
}

uint32_t sid_bus_spi_captured_writes(void) {
  return g_captured_writes;
}

void HAL_SPI_TxRxCpltCallback(SPI_HandleTypeDef *hspi) {
  if (hspi == nullptr || hspi->Instance != SPI2) {
    return;
  }

  g_transfer_armed = false;
  processFrame(g_rx_frame[0], g_rx_frame[1]);
  startTransfer();
}

void HAL_SPI_ErrorCallback(SPI_HandleTypeDef *hspi) {
  if (hspi == nullptr || hspi->Instance != SPI2) {
    return;
  }

  g_transfer_armed = false;
  if ((hspi->ErrorCode & HAL_SPI_ERROR_OVR) != 0u) {
    __HAL_SPI_CLEAR_OVRFLAG(hspi);
  }
  prepareStatusResponse();
}

#if SID_PROJECT_AUDIO_OUTPUT_BACKEND != SID_PROJECT_AUDIO_OUTPUT_BACKEND_PT8211
void SPI2_IRQHandler(void) { HAL_SPI_IRQHandler(&g_hspi2); }
#endif

}  // extern "C"
