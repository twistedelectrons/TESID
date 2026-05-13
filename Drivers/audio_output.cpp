#include "audio_output.h"

#include <Arduino.h>
#include <HardwareTimer.h>

#include "audio_engine.h"
#include "sid_project_config.h"
#include "tesid_pinmap.h"

namespace {

static_assert((SID_PROJECT_AUDIO_RING_FRAMES != 0u) &&
                  ((SID_PROJECT_AUDIO_RING_FRAMES & (SID_PROJECT_AUDIO_RING_FRAMES - 1u)) == 0u),
              "SID_PROJECT_AUDIO_RING_FRAMES must be a power of two");

constexpr uint16_t kRingMask = SID_PROJECT_AUDIO_RING_FRAMES - 1u;
constexpr uint16_t kDacMidscale = 1u << (SID_PROJECT_AUDIO_DAC_BITS - 1u);
constexpr uint16_t kDacMax = (1u << SID_PROJECT_AUDIO_DAC_BITS) - 1u;
constexpr size_t kPt8211Channels = 2u;
constexpr size_t kPt8211TxWords = SID_PROJECT_AUDIO_BLOCK_FRAMES * kPt8211Channels;
constexpr int16_t kPt8211TestToneAmplitude = 12000;

struct AudioOutputState {
  audio_output_config_t config;
  DAC_HandleTypeDef dac;
  I2S_HandleTypeDef i2s;
  volatile uint16_t read_index;
  volatile uint16_t write_index;
  volatile uint16_t low_water_mark;
  volatile uint32_t underrun_count;
  volatile uint32_t i2s_transfer_count;
  volatile uint32_t i2s_last_status;
  bool running;
  bool dac_ready;
  bool i2s_ready;
  uint32_t test_tone_phase;
  uint16_t sample_ring[SID_PROJECT_AUDIO_RING_FRAMES * SID_PROJECT_AUDIO_CHANNELS];
  uint16_t pt8211_tx[kPt8211TxWords];
  int16_t render_block[SID_PROJECT_AUDIO_BLOCK_FRAMES * SID_PROJECT_AUDIO_CHANNELS];
};

AudioOutputState g_audio_output = {
    {SID_PROJECT_AUDIO_SAMPLE_RATE_HZ,
     SID_PROJECT_AUDIO_BLOCK_FRAMES,
     static_cast<audio_output_backend_t>(SID_PROJECT_AUDIO_OUTPUT_BACKEND)},
    {},
    {},
    0u,
    0u,
    kRingMask,
    0u,
    0u,
    HAL_OK,
    false,
    false,
    false,
    0u,
    {0u},
    {0u},
    {0},
};

HardwareTimer g_sample_timer(TIM6);

uint16_t pcm16ToDac12(int16_t sample) {
  const uint32_t shifted = static_cast<uint32_t>(static_cast<int32_t>(sample) + 32768);
  const uint32_t scaled = shifted >> (16u - SID_PROJECT_AUDIO_DAC_BITS);
  return static_cast<uint16_t>(scaled & kDacMax);
}

uint16_t pcm16ToPt8211(int16_t sample) {
  return static_cast<uint16_t>(sample);
}

uint16_t nextPt8211TestToneSample(void) {
  constexpr uint32_t phase_wrap = SID_PROJECT_AUDIO_SAMPLE_RATE_HZ;
  constexpr uint32_t half_wrap = phase_wrap / 2u;
  constexpr uint32_t increment = SID_PROJECT_PT8211_TEST_TONE_HZ;
  const int16_t sample =
      g_audio_output.test_tone_phase < half_wrap ? kPt8211TestToneAmplitude
                                                 : -kPt8211TestToneAmplitude;

  g_audio_output.test_tone_phase += increment;
  while (g_audio_output.test_tone_phase >= phase_wrap) {
    g_audio_output.test_tone_phase -= phase_wrap;
  }

  return pcm16ToPt8211(sample);
}

uint16_t ringUsed(void) {
  return static_cast<uint16_t>((g_audio_output.write_index - g_audio_output.read_index) & kRingMask);
}

uint16_t ringFree(void) {
  return static_cast<uint16_t>(kRingMask - ringUsed());
}

void noteRingLevel(uint16_t used) {
  if (used < g_audio_output.low_water_mark) {
    g_audio_output.low_water_mark = used;
  }
}

void configureDacPin(void) {
  __HAL_RCC_GPIOA_CLK_ENABLE();

  GPIO_InitTypeDef gpio = {};
  gpio.Pin = TESID_MASK_AUDIO_DAC1;
  gpio.Mode = GPIO_MODE_ANALOG;
  gpio.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(TESID_PORT_AUDIO_DAC1, &gpio);
}

bool initDac1Backend(void) {
  __HAL_RCC_DAC12_CLK_ENABLE();
  configureDacPin();

  g_audio_output.dac.Instance = DAC1;
  if (HAL_DAC_Init(&g_audio_output.dac) != HAL_OK) {
    return false;
  }

  DAC_ChannelConfTypeDef channel = {};
  channel.DAC_SampleAndHold = DAC_SAMPLEANDHOLD_DISABLE;
  channel.DAC_Trigger = DAC_TRIGGER_NONE;
  channel.DAC_OutputBuffer = DAC_OUTPUTBUFFER_ENABLE;
  channel.DAC_ConnectOnChipPeripheral = DAC_CHIPCONNECT_EXTERNAL;
  channel.DAC_UserTrimming = DAC_TRIMMING_FACTORY;
  channel.DAC_TrimmingValue = 0u;

  if (HAL_DAC_ConfigChannel(&g_audio_output.dac, &channel, DAC_CHANNEL_1) != HAL_OK) {
    return false;
  }

  if (HAL_DAC_Start(&g_audio_output.dac, DAC_CHANNEL_1) != HAL_OK) {
    return false;
  }

  g_audio_output.dac.Instance->DHR12R1 = kDacMidscale;
  g_audio_output.dac_ready = true;
  return true;
}

uint16_t silenceSample(void) {
  return g_audio_output.config.backend == AUDIO_OUTPUT_BACKEND_PT8211 ? 0u : kDacMidscale;
}

uint16_t popAudioSampleFromRing(void) {
  uint16_t sample = silenceSample();
  const uint16_t read_index = g_audio_output.read_index;
  const uint16_t used =
      static_cast<uint16_t>((g_audio_output.write_index - read_index) & kRingMask);

  noteRingLevel(used);

  if (used != 0u) {
#if SID_PROJECT_AUDIO_CHANNELS == 1u
    sample = g_audio_output.sample_ring[read_index];
#else
    const size_t ring_offset = static_cast<size_t>(read_index) * SID_PROJECT_AUDIO_CHANNELS;
    sample = g_audio_output.sample_ring[ring_offset];
#endif
    g_audio_output.read_index = static_cast<uint16_t>((read_index + 1u) & kRingMask);
  } else {
    ++g_audio_output.underrun_count;
  }

  return sample;
}

void configurePt8211Pins(void) {
  __HAL_RCC_GPIOB_CLK_ENABLE();

  GPIO_InitTypeDef gpio = {};
  gpio.Pin = TESID_MASK_PT8211_DIN | TESID_MASK_PT8211_BCK | TESID_MASK_PT8211_WS;
  gpio.Mode = GPIO_MODE_AF_PP;
  gpio.Pull = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  gpio.Alternate = GPIO_AF5_SPI2;
  HAL_GPIO_Init(TESID_PORT_PT8211, &gpio);
}

void fillPt8211TxBlockFromRing(void) {
  for (size_t i = 0; i < g_audio_output.config.block_frames; ++i) {
#if SID_PROJECT_PT8211_TEST_TONE
    const uint16_t sample = nextPt8211TestToneSample();
#else
    const uint16_t sample = popAudioSampleFromRing();
#endif
    const size_t offset = i * kPt8211Channels;
    g_audio_output.pt8211_tx[offset] = sample;
    g_audio_output.pt8211_tx[offset + 1u] = sample;
  }
}

bool startPt8211Transfer(void) {
  fillPt8211TxBlockFromRing();
  const uint16_t words = static_cast<uint16_t>(g_audio_output.config.block_frames * kPt8211Channels);
  const HAL_StatusTypeDef status =
      HAL_I2S_Transmit_IT(&g_audio_output.i2s, g_audio_output.pt8211_tx, words);
  g_audio_output.i2s_last_status = status;
  if (status == HAL_OK) {
    return true;
  }

  ++g_audio_output.underrun_count;
  return false;
}

bool initPt8211Backend(void) {
  __HAL_RCC_SPI2_CLK_ENABLE();
  configurePt8211Pins();

  g_audio_output.i2s.Instance = SPI2;
  g_audio_output.i2s.Init.Mode = I2S_MODE_MASTER_TX;
  g_audio_output.i2s.Init.Standard = I2S_STANDARD_LSB;
  g_audio_output.i2s.Init.DataFormat = I2S_DATAFORMAT_16B;
  g_audio_output.i2s.Init.MCLKOutput = I2S_MCLKOUTPUT_DISABLE;
  g_audio_output.i2s.Init.AudioFreq = g_audio_output.config.sample_rate_hz;
  g_audio_output.i2s.Init.CPOL = I2S_CPOL_LOW;
  g_audio_output.i2s.Init.FirstBit = I2S_FIRSTBIT_MSB;
  g_audio_output.i2s.Init.WSInversion = I2S_WS_INVERSION_DISABLE;
  g_audio_output.i2s.Init.Data24BitAlignment = I2S_DATA_24BIT_ALIGNMENT_RIGHT;
  g_audio_output.i2s.Init.MasterKeepIOState = I2S_MASTER_KEEP_IO_STATE_DISABLE;

  if (HAL_I2S_Init(&g_audio_output.i2s) != HAL_OK) {
    return false;
  }

  HAL_NVIC_SetPriority(SPI2_IRQn, SID_PROJECT_IRQ_PRIO_AUDIO_TIMER, 0u);
  HAL_NVIC_EnableIRQ(SPI2_IRQn);
  g_audio_output.i2s_ready = true;
  return startPt8211Transfer();
}

void onSampleTick(void) {
  const uint16_t sample = popAudioSampleFromRing();

  if (g_audio_output.dac_ready) {
    g_audio_output.dac.Instance->DHR12R1 = sample;
  }
}

void startSampleTimer(void) {
  g_sample_timer.pause();
  g_sample_timer.setInterruptPriority(SID_PROJECT_IRQ_PRIO_AUDIO_TIMER, 0u);
  g_sample_timer.setOverflow(g_audio_output.config.sample_rate_hz, HERTZ_FORMAT);
  g_sample_timer.attachInterrupt(onSampleTick);
  g_sample_timer.resume();
  g_audio_output.running = true;
}

void fillSilenceRing(void) {
  const uint16_t sample = silenceSample();
  for (size_t i = 0; i < SID_PROJECT_AUDIO_RING_FRAMES * SID_PROJECT_AUDIO_CHANNELS; ++i) {
    g_audio_output.sample_ring[i] = sample;
  }
  g_audio_output.read_index = 0u;
  g_audio_output.write_index = 0u;
  g_audio_output.low_water_mark = kRingMask;
  g_audio_output.underrun_count = 0u;
}

void writeRenderBlockToRing(size_t frames) {
  uint16_t write_index = g_audio_output.write_index;
  if (SID_PROJECT_AUDIO_CHANNELS == 1u) {
    for (size_t i = 0; i < frames; ++i) {
      g_audio_output.sample_ring[write_index] =
          g_audio_output.config.backend == AUDIO_OUTPUT_BACKEND_PT8211 ?
              pcm16ToPt8211(g_audio_output.render_block[i]) :
              pcm16ToDac12(g_audio_output.render_block[i]);
      write_index = static_cast<uint16_t>((write_index + 1u) & kRingMask);
    }
    g_audio_output.write_index = write_index;
    return;
  }

  for (size_t i = 0; i < frames; ++i) {
    const size_t ring_offset = static_cast<size_t>(write_index) * SID_PROJECT_AUDIO_CHANNELS;
    const size_t render_offset = i * SID_PROJECT_AUDIO_CHANNELS;
    for (size_t channel = 0; channel < SID_PROJECT_AUDIO_CHANNELS; ++channel) {
      g_audio_output.sample_ring[ring_offset + channel] =
          g_audio_output.config.backend == AUDIO_OUTPUT_BACKEND_PT8211 ?
              pcm16ToPt8211(g_audio_output.render_block[render_offset + channel]) :
              pcm16ToDac12(g_audio_output.render_block[render_offset + channel]);
    }
    write_index = static_cast<uint16_t>((write_index + 1u) & kRingMask);
  }
  g_audio_output.write_index = write_index;
}

void refillRing(void) {
  while (ringFree() >= g_audio_output.config.block_frames) {
    const size_t frames = g_audio_output.config.block_frames;
    audio_engine_render(g_audio_output.render_block, frames);
    writeRenderBlockToRing(frames);
  }
}

}  // namespace

extern "C" {

bool audio_output_init(const audio_output_config_t *config) {
  if (config != nullptr) {
    g_audio_output.config = *config;
  }

  if (g_audio_output.config.sample_rate_hz == 0u) {
    g_audio_output.config.sample_rate_hz = SID_PROJECT_AUDIO_SAMPLE_RATE_HZ;
  }

  if (g_audio_output.config.block_frames == 0u ||
      g_audio_output.config.block_frames > SID_PROJECT_AUDIO_BLOCK_FRAMES) {
    g_audio_output.config.block_frames = SID_PROJECT_AUDIO_BLOCK_FRAMES;
  }

  g_audio_output.dac_ready = false;
  g_audio_output.i2s_ready = false;
  g_audio_output.i2s_transfer_count = 0u;
  g_audio_output.i2s_last_status = HAL_OK;
  g_audio_output.test_tone_phase = 0u;
  fillSilenceRing();

  if (g_audio_output.config.backend == AUDIO_OUTPUT_BACKEND_DAC1) {
    if (!initDac1Backend()) {
      return false;
    }
    refillRing();
    startSampleTimer();
  } else {
    refillRing();
    g_audio_output.running = true;
    if (!initPt8211Backend()) {
      g_audio_output.running = false;
      return false;
    }
  }

  return true;
}

void audio_output_service(void) {
  if (!g_audio_output.running) {
    return;
  }

  refillRing();
}

void audio_output_stop(void) {
  if (!g_audio_output.running) {
    return;
  }

  g_sample_timer.pause();
  g_sample_timer.detachInterrupt();
  g_audio_output.running = false;

  if (g_audio_output.dac_ready) {
    g_audio_output.dac.Instance->DHR12R1 = kDacMidscale;
    HAL_DAC_Stop(&g_audio_output.dac, DAC_CHANNEL_1);
    g_audio_output.dac_ready = false;
  }

  if (g_audio_output.i2s_ready) {
    HAL_I2S_DeInit(&g_audio_output.i2s);
    HAL_NVIC_DisableIRQ(SPI2_IRQn);
    g_audio_output.i2s_ready = false;
  }
}

audio_output_backend_t audio_output_backend(void) {
  return g_audio_output.config.backend;
}

const char *audio_output_backend_name(void) {
  switch (g_audio_output.config.backend) {
    case AUDIO_OUTPUT_BACKEND_DAC1:
      return "DAC1";
    case AUDIO_OUTPUT_BACKEND_PT8211:
      return "PT8211";
    default:
      return "unknown";
  }
}

uint32_t audio_output_underrun_count(void) {
  return g_audio_output.underrun_count;
}

uint32_t audio_output_i2s_transfer_count(void) {
  return g_audio_output.i2s_transfer_count;
}

uint32_t audio_output_i2s_last_status(void) {
  return g_audio_output.i2s_last_status;
}

uint32_t audio_output_i2s_error(void) {
  return HAL_I2S_GetError(&g_audio_output.i2s);
}

uint16_t audio_output_ring_used(void) {
  return ringUsed();
}

uint16_t audio_output_low_water_mark(void) {
  return g_audio_output.low_water_mark;
}

}  // extern "C"

extern "C" void SPI2_IRQHandler(void) {
  if (g_audio_output.i2s_ready) {
    HAL_I2S_IRQHandler(&g_audio_output.i2s);
  }
}

extern "C" void HAL_I2S_TxCpltCallback(I2S_HandleTypeDef *hi2s) {
  if (hi2s == &g_audio_output.i2s && g_audio_output.running) {
    ++g_audio_output.i2s_transfer_count;
    startPt8211Transfer();
  }
}

extern "C" void HAL_I2S_ErrorCallback(I2S_HandleTypeDef *hi2s) {
  if (hi2s == &g_audio_output.i2s) {
    ++g_audio_output.underrun_count;
    if (g_audio_output.running) {
      startPt8211Transfer();
    }
  }
}
