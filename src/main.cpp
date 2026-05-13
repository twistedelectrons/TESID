#include <Arduino.h>

#include "audio_engine.h"
#include "audio_output.h"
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
  audio_engine_init(&kAudioEngineConfig);
  sid_bus_init();
  sid_bus_gpio_init();
  audio_output_init(&kAudioOutputConfig);
}

void loop() {
  sid_bus_gpio_poll();
  audio_output_service();
}
