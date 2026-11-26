#include "audio_input.h"
#include "audio_gain.h"
#include <Arduino.h>
#include <HardwareTimer.h>
#include "sid_project_config.h"
#include "tesid_pinmap.h"

namespace {
constexpr uint32_t kHalfFrames = 64;
constexpr uint32_t kQueueFrames = 1024;
constexpr uint32_t kQueueMask = kQueueFrames - 1;
// DMA1 cannot access DTCM. Each half occupies whole Cortex-M7 cache lines.
__attribute__((section(".dma_buffer"), aligned(32))) uint16_t dma_samples[2 * kHalfFrames];
ADC_HandleTypeDef adc = {};
DMA_HandleTypeDef dma = {};
HardwareTimer sample_timer(TIM3);
uint16_t queue[kQueueFrames];
volatile uint32_t write_index = 0, read_index = 0;
volatile uint32_t samples = 0, overruns = 0, underruns = 0, error = 0;
volatile uint32_t input_clipped_samples = 0, input_peak_abs = 0, adc_rail_samples = 0;
int32_t dc_q16 = 0;
bool dc_ready = false;
volatile bool running = false;

void receiveHalf(uint32_t offset) {
  if (SCB->CCR & SCB_CCR_DC_Msk) {
    SCB_InvalidateDCache_by_Addr(reinterpret_cast<uint32_t *>(dma_samples + offset),
                               kHalfFrames * sizeof(uint16_t));
  }
  uint32_t head = write_index;
  for (uint32_t i = 0; i < kHalfFrames; ++i) {
    uint32_t next = (head + 1) & kQueueMask;
    if (next == read_index) {
      ++overruns;
    } else {
      queue[head] = dma_samples[offset + i];
      head = next;
    }
  }
  __DMB();
  write_index = head;
  samples += kHalfFrames;
}

bool fail(uint32_t stage) {
  error = stage;
  sample_timer.pause();
  HAL_NVIC_DisableIRQ(DMA1_Stream0_IRQn);
  HAL_NVIC_DisableIRQ(ADC_IRQn);
  HAL_ADC_Stop_DMA(&adc);
  HAL_ADC_DeInit(&adc);
  HAL_DMA_DeInit(&dma);
  running = false;
  return false;
}
}

extern "C" bool audio_input_init(uint32_t sample_rate_hz) {
  if (running || sample_rate_hz != SID_PROJECT_AUDIO_SAMPLE_RATE_HZ) return false;
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_ADC12_CLK_ENABLE();
  __HAL_RCC_DMA1_CLK_ENABLE();
  __HAL_RCC_AHBSRAM1_CLK_ENABLE();
  GPIO_InitTypeDef gpio = {};
  gpio.Pin = TESID_MASK_AUDIO_ADC;
  gpio.Mode = GPIO_MODE_ANALOG;
  gpio.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(TESID_PORT_AUDIO_ADC, &gpio);

  dma.Instance = DMA1_Stream0;
  dma.Init.Request = DMA_REQUEST_ADC1;
  dma.Init.Direction = DMA_PERIPH_TO_MEMORY;
  dma.Init.PeriphInc = DMA_PINC_DISABLE;
  dma.Init.MemInc = DMA_MINC_ENABLE;
  dma.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
  dma.Init.MemDataAlignment = DMA_MDATAALIGN_HALFWORD;
  dma.Init.Mode = DMA_CIRCULAR;
  dma.Init.Priority = DMA_PRIORITY_HIGH;
  dma.Init.FIFOMode = DMA_FIFOMODE_DISABLE;
  adc.Instance = ADC1;
  __HAL_LINKDMA(&adc, DMA_Handle, dma);
  if (HAL_DMA_Init(&dma) != HAL_OK) return fail(1);

  // H7B0 has a fixed internal /2: 64 MHz HCLK / 1 / 2 = 32 MHz ADC.
  // Acquisition is ~12 us for R2's bias network, below one audio frame.
  adc.Init.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV1;
  adc.Init.Resolution = ADC_RESOLUTION_12B;
  adc.Init.ScanConvMode = ADC_SCAN_DISABLE;
  adc.Init.EOCSelection = ADC_EOC_SINGLE_CONV;
  adc.Init.ContinuousConvMode = DISABLE;
  adc.Init.NbrOfConversion = 1;
  adc.Init.ExternalTrigConv = ADC_EXTERNALTRIG_T3_TRGO;
  adc.Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_RISING;
  adc.Init.ConversionDataManagement = ADC_CONVERSIONDATA_DMA_CIRCULAR;
  adc.Init.Overrun = ADC_OVR_DATA_OVERWRITTEN;
  if (HAL_ADC_Init(&adc) != HAL_OK) return fail(2);
  if (HAL_ADCEx_Calibration_Start(&adc, ADC_CALIB_OFFSET_LINEARITY, ADC_SINGLE_ENDED) != HAL_OK)
    return fail(3);
  ADC_ChannelConfTypeDef channel = {};
  channel.Channel = TESID_AUDIO_ADC_CHANNEL;
  channel.Rank = ADC_REGULAR_RANK_1;
  channel.SamplingTime = ADC_SAMPLETIME_387CYCLES_5;
  channel.SingleDiff = ADC_SINGLE_ENDED;
  channel.OffsetNumber = ADC_OFFSET_NONE;
  if (HAL_ADC_ConfigChannel(&adc, &channel) != HAL_OK) return fail(4);

  write_index = read_index = samples = overruns = underruns = error = 0;
  input_clipped_samples = input_peak_abs = adc_rail_samples = 0;
  dc_ready = false;
  sample_timer.pause();
  sample_timer.setOverflow(sample_rate_hz, HERTZ_FORMAT);
  sample_timer.refresh();
  MODIFY_REG(TIM3->CR2, TIM_CR2_MMS, TIM_TRGO_UPDATE);
  // NOLOAD DMA memory needs no initial values; remove any stale cache lines.
  if (SCB->CCR & SCB_CCR_DC_Msk) {
    SCB_CleanInvalidateDCache_by_Addr(reinterpret_cast<uint32_t *>(dma_samples), sizeof(dma_samples));
  }
  HAL_NVIC_SetPriority(DMA1_Stream0_IRQn, SID_PROJECT_IRQ_PRIO_AUDIO_TIMER, 0);
  HAL_NVIC_EnableIRQ(DMA1_Stream0_IRQn);
  HAL_NVIC_SetPriority(ADC_IRQn, SID_PROJECT_IRQ_PRIO_AUDIO_TIMER, 0);
  HAL_NVIC_EnableIRQ(ADC_IRQn);
  if (HAL_ADC_Start_DMA(&adc, reinterpret_cast<uint32_t *>(dma_samples), 2 * kHalfFrames) != HAL_OK)
    return fail(5);
  running = true;
  // HardwareTimer::resume only starts a timer with channels or a callback.
  // TRGO needs neither: start the base directly, without a 48 kHz CPU interrupt.
  if (HAL_TIM_Base_Start(sample_timer.getHandle()) != HAL_OK) return fail(6);
  return true;
}

extern "C" bool audio_input_set_sample_clock(uint32_t source_hz, uint32_t clocks_per_frame) {
  if (!running || source_hz == 0 || clocks_per_frame == 0) return false;
  const uint64_t ticks = static_cast<uint64_t>(sample_timer.getTimerClkFreq()) * clocks_per_frame;
  if (ticks % source_hz != 0 || ticks / source_hz > 65536 || ticks / source_hz == 0) return false;
  sample_timer.pause();
  sample_timer.setPrescaleFactor(1);
  sample_timer.setOverflow(static_cast<uint32_t>(ticks / source_hz), TICK_FORMAT);
  sample_timer.refresh();
  // HardwareTimer::resume only starts a timer with channels or a callback.
  // TRGO needs neither: start the base directly, without a 48 kHz CPU interrupt.
  if (HAL_TIM_Base_Start(sample_timer.getHandle()) != HAL_OK) return fail(6);
  return true;
}

extern "C" int16_t audio_input_read(void) {
  uint32_t tail = read_index;
  if (!running || tail == write_index) {
    ++underruns;
    return 0;
  }
  __DMB();
  int32_t raw = queue[tail];
  __DMB();
  read_index = (tail + 1) & kQueueMask;
  if (!dc_ready) {
    dc_q16 = raw * 65536;
    dc_ready = true;
  }
  // Track DC slowly (~3.7 Hz corner at 48 kHz), preserving the audio band.
  dc_q16 += (raw * 65536 - dc_q16) / 2048;
  const auto result = audio_adc12_gain_apply(raw - dc_q16 / 65536,
                                            SID_PROJECT_AUDIO_INPUT_GAIN_Q8);
  if (raw == 0 || raw == 4095) ++adc_rail_samples;
  if (result.clipped) ++input_clipped_samples;
  const uint32_t magnitude = result.sample < 0 ? -static_cast<int32_t>(result.sample)
                                             : result.sample;
  if (magnitude > input_peak_abs) input_peak_abs = magnitude;
  return result.sample;
}
extern "C" uint32_t audio_input_sample_count(void) { return samples; }
extern "C" uint32_t audio_input_overrun_count(void) { return overruns; }
extern "C" uint32_t audio_input_underrun_count(void) { return underruns; }
extern "C" uint32_t audio_input_error(void) { return error; }
extern "C" uint32_t audio_input_clipped_count(void) { return input_clipped_samples; }
extern "C" uint32_t audio_input_peak_abs(void) { return input_peak_abs; }
extern "C" uint32_t audio_input_adc_rail_count(void) { return adc_rail_samples; }
extern "C" void ADC_IRQHandler(void) { HAL_ADC_IRQHandler(&adc); }
extern "C" void DMA1_Stream0_IRQHandler(void) { HAL_DMA_IRQHandler(&dma); }
extern "C" void HAL_ADC_ConvHalfCpltCallback(ADC_HandleTypeDef *h) {
  if (h == &adc) receiveHalf(0);
}
extern "C" void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *h) {
  if (h == &adc) receiveHalf(kHalfFrames);
}
extern "C" void HAL_ADC_ErrorCallback(ADC_HandleTypeDef *h) {
  if (h == &adc) { error = HAL_ADC_GetError(h) | 0x80000000u; running = false; }
}
