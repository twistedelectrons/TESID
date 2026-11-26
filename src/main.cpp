#include <Arduino.h>

#include "audio_engine.h"
#include "audio_output.h"
#include "audio_input.h"
#include "sid_bus.h"
#include "sid_bus_gpio.h"
#include "sid_project_config.h"

namespace {

constexpr audio_engine_config_t kAudioEngineConfig = {
    SID_PROJECT_AUDIO_SAMPLE_RATE_HZ,
    SID_ENGINE_MODEL_MOS8580,
    SID_ENGINE_FILTER_MODE_RESID,
};

constexpr audio_output_config_t kAudioOutputConfig = {
    SID_PROJECT_AUDIO_SAMPLE_RATE_HZ,
    SID_PROJECT_AUDIO_BLOCK_FRAMES,
    static_cast<audio_output_backend_t>(SID_PROJECT_AUDIO_OUTPUT_BACKEND),
};

}  // namespace

void setup() {
  // Cycle timing includes interrupt overhead and can be inspected over SWD.
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->LAR = 0xC5ACCE55u; // Unlock Cortex-M7 trace registers.
  DWT->CYCCNT = 0;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
  audio_engine_init(&kAudioEngineConfig);
  sid_bus_init();
  sid_bus_gpio_init();
  // Keep failures visible in the debugger; do not silently boot without input.
  if (!audio_input_init(SID_PROJECT_AUDIO_SAMPLE_RATE_HZ)) {
    Error_Handler();
  }
  sid_engine_set_input_callback(audio_input_read);
  if (!audio_output_init(&kAudioOutputConfig)) {
    Error_Handler();
  }
}

void loop() {
  sid_bus_gpio_poll();
  audio_output_service();
}
