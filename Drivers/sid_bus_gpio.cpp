#include "sid_bus_gpio.h"

#include <Arduino.h>

#include "sid_bus.h"
#include "sid_project_config.h"
#include "tesid_pinmap.h"

namespace {

static_assert((SID_PROJECT_SID_CAPTURE_QUEUE_CAPACITY != 0u) &&
                  ((SID_PROJECT_SID_CAPTURE_QUEUE_CAPACITY &
                    (SID_PROJECT_SID_CAPTURE_QUEUE_CAPACITY - 1u)) == 0u),
              "SID capture queue capacity must be a non-zero power of two");

constexpr uint16_t kCaptureQueueMask = SID_PROJECT_SID_CAPTURE_QUEUE_CAPACITY - 1u;
constexpr uint16_t kCaptureDrainBudget = SID_PROJECT_SID_CAPTURE_DRAIN_BUDGET;

struct CapturedSidWrite {
  uint8_t sid_index;
  uint8_t address;
  uint8_t data;
};

volatile bool g_reset_active = false;
volatile uint32_t g_bus_events = 0;
volatile uint32_t g_captured_writes = 0;
volatile uint32_t g_dropped_writes = 0;
volatile uint8_t g_last_sid = 0u;
volatile uint8_t g_last_address = 0u;
volatile uint8_t g_last_data = 0u;
volatile uint16_t g_capture_head = 0u;
volatile uint16_t g_capture_tail = 0u;
CapturedSidWrite g_capture_queue[SID_PROJECT_SID_CAPTURE_QUEUE_CAPACITY];

/*
 * Temporary hardware diagnostic: current socket captures show D7 stuck high
 * ($11 arrives as $91, $0F arrives as $8F). Clear this after D7 wiring/pin
 * behavior is fixed; real SID traffic needs bit 7.
 */
constexpr bool kMaskDataBit7ForDebug = false;

uint8_t decodeSidAddress(uint32_t idr) {
#if defined(TESID_BOARD_PRODUCTION_RBT6)
  return static_cast<uint8_t>(idr & 0x1Fu);
#else
  uint8_t address = 0u;

  address |= (idr & TESID_MASK_SID_A0) ? 0x01u : 0u;
  address |= (idr & TESID_MASK_SID_A1) ? 0x02u : 0u;
  address |= (idr & TESID_MASK_SID_A2) ? 0x04u : 0u;
  address |= (idr & TESID_MASK_SID_A3) ? 0x08u : 0u;
  address |= (idr & TESID_MASK_SID_A4) ? 0x10u : 0u;

  return address;
#endif
}

uint8_t decodeSidData(uint32_t idr) {
#if defined(TESID_BOARD_PRODUCTION_RBT6)
  uint8_t data = static_cast<uint8_t>(idr & 0xFFu);
#else
  uint8_t data = 0u;

  data |= (idr & TESID_MASK_SID_D0) ? 0x01u : 0u;
  data |= (idr & TESID_MASK_SID_D1) ? 0x02u : 0u;
  data |= (idr & TESID_MASK_SID_D2) ? 0x04u : 0u;
  data |= (idr & TESID_MASK_SID_D3) ? 0x08u : 0u;
  data |= (idr & TESID_MASK_SID_D4) ? 0x10u : 0u;
  data |= (idr & TESID_MASK_SID_D5) ? 0x20u : 0u;
  data |= (idr & TESID_MASK_SID_D6) ? 0x40u : 0u;
  data |= (idr & TESID_MASK_SID_D7) ? 0x80u : 0u;
#endif

  if (kMaskDataBit7ForDebug) {
    data &= 0x7Fu;
  }

  return data;
}

bool sidResetAsserted(uint32_t ctrl_idr) {
  return (ctrl_idr & TESID_MASK_SID_RES) == 0u;
}

void clearCaptureQueue(void) {
  const uint32_t primask = __get_PRIMASK();
  __disable_irq();
  g_capture_head = 0u;
  g_capture_tail = 0u;
  __DMB();
  if (primask == 0u) {
    __enable_irq();
  }
}

void enqueueCapturedWrite(uint8_t sid_index, uint8_t address, uint8_t data) {
  const uint16_t head = g_capture_head;
  const uint16_t next_head = static_cast<uint16_t>((head + 1u) & kCaptureQueueMask);

  if (next_head == g_capture_tail) {
    ++g_dropped_writes;
    return;
  }

  g_capture_queue[head].sid_index = sid_index;
  g_capture_queue[head].address = address;
  g_capture_queue[head].data = data;
  __DMB();
  g_capture_head = next_head;
}

uint16_t captureQueueUsed(void) {
  return static_cast<uint16_t>((g_capture_head - g_capture_tail) & kCaptureQueueMask);
}

void drainCapturedWrites(uint16_t max_writes) {
  uint16_t tail = g_capture_tail;
  uint16_t drained = 0u;

  while (tail != g_capture_head && drained < max_writes) {
    const CapturedSidWrite write = g_capture_queue[tail];
    tail = static_cast<uint16_t>((tail + 1u) & kCaptureQueueMask);
    g_capture_tail = tail;
    __DMB();
    ++drained;

    if (sid_bus_receive_write_instance(write.sid_index, write.address, write.data)) {
      ++g_captured_writes;
    }
  }
}

void configureInputPin(GPIO_TypeDef *port, uint16_t pin_mask) {
  GPIO_InitTypeDef gpio = {};
  gpio.Pin = pin_mask;
  gpio.Mode = GPIO_MODE_INPUT;
  gpio.Pull = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(port, &gpio);
}

void configureInterruptPin(GPIO_TypeDef *port, uint16_t pin_mask) {
  GPIO_InitTypeDef gpio = {};
  gpio.Pin = pin_mask;
  gpio.Mode = GPIO_MODE_IT_FALLING;
  gpio.Pull = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  HAL_GPIO_Init(port, &gpio);
}

void configureInputPins(void) {
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();

  configureInputPin(TESID_PORT_SID_DATA, TESID_MASK_SID_DATA_PINS);
  configureInputPin(TESID_PORT_SID_ADDR, TESID_MASK_SID_ADDR_PINS);
  configureInputPin(TESID_PORT_SID_CTRL, TESID_MASK_SID_CTRL_PINS);
  configureInterruptPin(TESID_PORT_SID_CS, TESID_MASK_SID_CS);
}

__attribute__((noinline))
void processSidWriteSnapshot(uint8_t sid_index,
                             uint32_t addr_idr,
                             uint32_t data_idr,
                             uint32_t ctrl_idr) {
  const uint8_t address = decodeSidAddress(addr_idr);
  const uint8_t data = decodeSidData(data_idr);

  /*
   * Socket-side capture uses the falling edge of SID /CS as the practical
   * write strobe. Snapshot the GPIO ports before doing any other work; the
   * TherapSID host clears the latched data bus shortly after /CS returns high.
   */
  ++g_bus_events;
  g_last_sid = sid_index;
  g_last_address = address;
  g_last_data = data;

  if (sidResetAsserted(ctrl_idr)) {
    return;
  }

  enqueueCapturedWrite(sid_index, address, data);
}

}  // namespace

extern "C" {

void sid_bus_gpio_init(void) {
  configureInputPins();
  g_bus_events = 0u;
  g_captured_writes = 0u;
  g_dropped_writes = 0u;
  g_last_sid = 0u;
  g_last_address = 0u;
  g_last_data = 0u;
  clearCaptureQueue();
  g_reset_active = sidResetAsserted(TESID_PORT_SID_CTRL->IDR);
  __HAL_GPIO_EXTI_CLEAR_IT(TESID_MASK_SID_CS);
  HAL_NVIC_SetPriority(EXTI9_5_IRQn, SID_PROJECT_IRQ_PRIO_BUS_CAPTURE, 0u);
  HAL_NVIC_EnableIRQ(EXTI9_5_IRQn);
}

void sid_bus_gpio_poll(void) {
  const bool reset_active = sidResetAsserted(TESID_PORT_SID_CTRL->IDR);
  const bool previous_reset_active = g_reset_active;
  g_reset_active = reset_active;

  if (reset_active && !previous_reset_active) {
    clearCaptureQueue();
    sid_bus_reset();
  }

  if (!reset_active) {
    drainCapturedWrites(kCaptureDrainBudget);
  }
}

bool sid_bus_gpio_reset_active(void) {
  return g_reset_active;
}

uint32_t sid_bus_gpio_event_count(void) {
  return g_bus_events;
}

uint32_t sid_bus_gpio_captured_writes(void) {
  return g_captured_writes;
}

uint32_t sid_bus_gpio_dropped_writes(void) {
  return g_dropped_writes;
}

uint16_t sid_bus_gpio_pending_writes(void) {
  return captureQueueUsed();
}

uint8_t sid_bus_gpio_last_sid(void) {
  return g_last_sid;
}

uint8_t sid_bus_gpio_last_address(void) {
  return g_last_address;
}

uint8_t sid_bus_gpio_last_data(void) {
  return g_last_data;
}

}  // extern "C"

#if !defined(HAL_EXTI_MODULE_DISABLED)
#error "TESID direct SID /CS capture requires HAL_EXTI_MODULE_DISABLED"
#endif

extern "C" void EXTI9_5_IRQHandler(void) {
  const uint32_t addr_idr = TESID_PORT_SID_ADDR->IDR;
  const uint32_t data_idr = TESID_PORT_SID_DATA->IDR;
  const uint32_t ctrl_idr = TESID_PORT_SID_CTRL->IDR;

  if ((EXTI->PR1 & TESID_MASK_SID_CS) == 0u) {
    return;
  }

  EXTI->PR1 = TESID_MASK_SID_CS;
  processSidWriteSnapshot(0u, addr_idr, data_idr, ctrl_idr);
}
