#include <Arduino.h>

#include "audio_engine.h"
#include "audio_output.h"
#include "sid_bus.h"
#include "sid_bus_gpio.h"
#include "sid_project_config.h"
#include "tesid_pinmap.h"

namespace {

#if TESID_HAS_USER_LED
constexpr uint8_t kUserLedPin = TESID_PIN_USER_LED;
constexpr bool kUserLedActiveLow = TESID_USER_LED_ACTIVE_LOW != 0;
#endif

#if TESID_HAS_USER_BUTTON
constexpr uint8_t kUserButtonPin = TESID_PIN_USER_BUTTON;
#endif

constexpr unsigned long kSpiLedPulseMs = 50;

#if TESID_ENABLE_USB_DIAGNOSTICS
constexpr unsigned long kDfuButtonHoldMs = 2000;
constexpr size_t kCommandBufferSize = 32;
constexpr size_t kNvicRegisterCount = 8;

constexpr uint32_t kBootloaderVectorCandidates[] = {
    0x1FF0A000U,
    0x1FF0A800U,
    0x1FFFA000U,
    0x00100000U,
};
#endif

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

#if TESID_ENABLE_USB_DIAGNOSTICS
using JumpFunction = void (*)();
#endif

void setUserLed(bool on) {
#if TESID_HAS_USER_LED
  const bool driveLow = (on == kUserLedActiveLow);
  digitalWrite(kUserLedPin, driveLow ? LOW : HIGH);
#else
  (void)on;
#endif
}

bool userButtonPressed() {
#if TESID_HAS_USER_BUTTON
  return digitalRead(kUserButtonPin) == LOW;
#else
  return false;
#endif
}

#if TESID_ENABLE_USB_DIAGNOSTICS
bool commandEquals(const char *command, const char *expected) {
  return strcmp(command, expected) == 0;
}

bool commandStartsWith(const char *command, const char *prefix) {
  return strncmp(command, prefix, strlen(prefix)) == 0;
}

const char *sidModelName(sid_engine_model_t model) {
  return model == SID_ENGINE_MODEL_MOS6581 ? "6581" : "8580";
}

bool parseSidModelToken(const char *token,
                        sid_engine_model_t *model,
                        sid_engine_filter_mode_t *filter_mode) {
  if (token == nullptr || model == nullptr || filter_mode == nullptr) {
    return false;
  }

  if (strcmp(token, "6581") == 0 || strcmp(token, "mos6581") == 0) {
    *model = SID_ENGINE_MODEL_MOS6581;
    *filter_mode = SID_ENGINE_FILTER_MODE_RESID;
    return true;
  }

  if (strcmp(token, "8580") == 0 || strcmp(token, "mos8580") == 0) {
    *model = SID_ENGINE_MODEL_MOS8580;
    *filter_mode = SID_ENGINE_FILTER_MODE_RESID;
    return true;
  }

  if (strcmp(token, "rr") == 0 || strcmp(token, "srr") == 0) {
    *model = SID_ENGINE_MODEL_MOS8580;
    *filter_mode = SID_ENGINE_FILTER_MODE_SRR;
    return true;
  }

  return false;
}

bool parseWaveformAltToken(const char *token, sid_engine_waveform_alternates_t *alternate) {
  if (token == nullptr || alternate == nullptr) {
    return false;
  }

  if (strcmp(token, "saw") == 0 || strcmp(token, "sine") == 0 || strcmp(token, "sin") == 0) {
    *alternate = SID_ENGINE_WAVEFORM_ALT_SAW_SINE;
    return true;
  }

  if (strcmp(token, "tri") == 0 || strcmp(token, "triangle") == 0 ||
      strcmp(token, "nes") == 0 || strcmp(token, "2a03") == 0) {
    *alternate = SID_ENGINE_WAVEFORM_ALT_TRIANGLE_NES;
    return true;
  }

  if (strcmp(token, "square") == 0 || strcmp(token, "sqr") == 0 ||
      strcmp(token, "pulse") == 0 || strcmp(token, "big") == 0 ||
      strcmp(token, "bs") == 0) {
    *alternate = SID_ENGINE_WAVEFORM_ALT_SQUARE_BIG;
    return true;
  }

  if (strcmp(token, "noise") == 0 || strcmp(token, "noi") == 0 ||
      strcmp(token, "nn") == 0 || strcmp(token, "nesnoise") == 0) {
    *alternate = SID_ENGINE_WAVEFORM_ALT_NOISE_NES;
    return true;
  }

  return false;
}

void printSidModel() {
  Serial.print("SID model ");
  if (audio_engine_filter_mode() == SID_ENGINE_FILTER_MODE_SRR) {
    Serial.println("rr");
  } else {
    Serial.println(audio_engine_sid_model_name());
  }
}

void printWaveformAlternates() {
  const uint8_t alternates = audio_engine_waveform_alternates();
  Serial.print("wavealt saw=");
  Serial.print((alternates & SID_ENGINE_WAVEFORM_ALT_SAW_SINE) ? "sine" : "sid");
  Serial.print(" tri=");
  Serial.print((alternates & SID_ENGINE_WAVEFORM_ALT_TRIANGLE_NES) ? "nes" : "sid");
  Serial.print(" square=");
  Serial.print((alternates & SID_ENGINE_WAVEFORM_ALT_SQUARE_BIG) ? "big" : "sid");
  Serial.print(" noise=");
  Serial.println((alternates & SID_ENGINE_WAVEFORM_ALT_NOISE_NES) ? "nes" : "sid");
}

void printBusStatus() {
  Serial.print("bus events=");
  Serial.print(sid_bus_gpio_event_count());
  Serial.print(" writes=");
  Serial.print(sid_bus_gpio_captured_writes());
  Serial.print(" drops=");
  Serial.print(sid_bus_gpio_dropped_writes());
  Serial.print(" pending=");
  Serial.print(sid_bus_gpio_pending_writes());
  Serial.print(" engine_pending=");
  Serial.print(audio_engine_pending_writes());
  Serial.print(" engine_drops=");
  Serial.print(audio_engine_dropped_writes());
  Serial.print(" reset=");
  Serial.print(sid_bus_gpio_reset_active() ? "low" : "high");
  Serial.print(" sid=");
  Serial.print(static_cast<unsigned>(sid_bus_gpio_last_sid() + 1u));
  Serial.print(" last=$");
  if (sid_bus_gpio_last_address() < 0x10u) {
    Serial.print('0');
  }
  Serial.print(sid_bus_gpio_last_address(), HEX);
  Serial.print(":$");
  if (sid_bus_gpio_last_data() < 0x10u) {
    Serial.print('0');
  }
  Serial.println(sid_bus_gpio_last_data(), HEX);
}

void printAudioStatus() {
  Serial.print("audio backend=");
  Serial.print(audio_output_backend_name());
  Serial.print(" core=");
  Serial.print(SystemCoreClock);
  Serial.print(" used=");
  Serial.print(audio_output_ring_used());
  Serial.print(" low=");
  Serial.print(audio_output_low_water_mark());
  Serial.print(" underruns=");
  Serial.print(audio_output_underrun_count());
  Serial.print(" i2s=");
  Serial.print(audio_output_i2s_transfer_count());
  Serial.print(" txstatus=");
  Serial.print(audio_output_i2s_last_status());
  Serial.print(" i2serr=0x");
  Serial.println(audio_output_i2s_error(), HEX);
}

void handleModelCommand(const char *command) {
  if (commandEquals(command, "model") || commandEquals(command, "model?") ||
      commandEquals(command, "sidmodel") || commandEquals(command, "sidmodel?")) {
    printSidModel();
    return;
  }

  const char *separator = strchr(command, ' ');
  if (separator == nullptr) {
    Serial.println("Usage: model 6581|8580|rr");
    return;
  }

  while (*separator == ' ') {
    ++separator;
  }

  sid_engine_model_t model = SID_ENGINE_MODEL_MOS8580;
  sid_engine_filter_mode_t filter_mode = SID_ENGINE_FILTER_MODE_RESID;
  if (!parseSidModelToken(separator, &model, &filter_mode)) {
    Serial.println("Usage: model 6581|8580|rr");
    return;
  }

  if (!audio_engine_set_model(model)) {
    Serial.println("Model change failed");
    return;
  }

  if (!audio_engine_set_filter_mode(filter_mode)) {
    Serial.println("Filter mode change failed");
    return;
  }

  Serial.print("SID model set ");
  if (filter_mode == SID_ENGINE_FILTER_MODE_SRR) {
    Serial.println("rr");
  } else {
    Serial.println(sidModelName(model));
  }
}

void handleWaveformAltCommand(const char *command) {
  if (commandEquals(command, "wavealt") || commandEquals(command, "wavealt?") ||
      commandEquals(command, "alt") || commandEquals(command, "alt?")) {
    printWaveformAlternates();
    return;
  }

  const char *separator = strchr(command, ' ');
  if (separator == nullptr) {
    Serial.println("Usage: wavealt saw|tri|square|noise on|off|toggle");
    return;
  }

  while (*separator == ' ') {
    ++separator;
  }

  const char *verb = strchr(separator, ' ');
  if (verb == nullptr) {
    Serial.println("Usage: wavealt saw|tri|square|noise on|off|toggle");
    return;
  }

  char target[10] = {};
  const size_t target_len = static_cast<size_t>(verb - separator);
  if (target_len == 0u || target_len >= sizeof(target)) {
    Serial.println("Usage: wavealt saw|tri|square|noise on|off|toggle");
    return;
  }
  memcpy(target, separator, target_len);

  while (*verb == ' ') {
    ++verb;
  }

  sid_engine_waveform_alternates_t alternate = 0u;
  if (!parseWaveformAltToken(target, &alternate)) {
    Serial.println("Usage: wavealt saw|tri|square|noise on|off|toggle");
    return;
  }

  uint8_t alternates = audio_engine_waveform_alternates();
  if (strcmp(verb, "on") == 0 || strcmp(verb, "1") == 0) {
    alternates |= alternate;
  } else if (strcmp(verb, "off") == 0 || strcmp(verb, "0") == 0 ||
             strcmp(verb, "sid") == 0) {
    alternates &= ~alternate;
  } else if (strcmp(verb, "toggle") == 0 || strcmp(verb, "tog") == 0) {
    alternates ^= alternate;
  } else {
    Serial.println("Usage: wavealt saw|tri|square|noise on|off|toggle");
    return;
  }

  if (!audio_engine_set_waveform_alternates(alternates)) {
    Serial.println("Waveform alternate change failed");
    return;
  }

  printWaveformAlternates();
}

bool validBootStack(uint32_t address) {
  switch (address & 0xFF000000U) {
    case 0x20000000U:
    case 0x24000000U:
    case 0x30000000U:
    case 0x38000000U:
      return true;
    default:
      return false;
  }
}

bool validBootEntry(uint32_t address) {
  if ((address & 1U) == 0U) {
    return false;
  }

  address &= ~1UL;
  return (address >= 0x00100000U && address < 0x00200000U) ||
         (address >= 0x1FF00000U && address < 0x20000000U);
}

uint32_t detectBootloaderVectorBase() {
  for (const uint32_t candidate : kBootloaderVectorCandidates) {
    const auto initialStack = *reinterpret_cast<volatile const uint32_t *>(candidate);
    const auto resetHandler = *reinterpret_cast<volatile const uint32_t *>(candidate + 4U);
    if (validBootStack(initialStack) && validBootEntry(resetHandler)) {
      return candidate;
    }
  }

  return 0U;
}

[[noreturn]] void enterSystemDfu() {
  const uint32_t bootloaderBase = detectBootloaderVectorBase();
  if (bootloaderBase == 0U) {
    while (true) {
      setUserLed(true);
      delay(100);
      setUserLed(false);
      delay(100);
    }
  }

  const uint32_t initialStack = *reinterpret_cast<volatile const uint32_t *>(bootloaderBase);
  const uint32_t resetHandler = *reinterpret_cast<volatile const uint32_t *>(bootloaderBase + 4U);

  Serial.flush();
  Serial.end();
  delay(30);

  __disable_irq();

  SysTick->CTRL = 0;
  SysTick->LOAD = 0;
  SysTick->VAL = 0;

  HAL_RCC_DeInit();
  HAL_DeInit();

  for (size_t i = 0; i < kNvicRegisterCount; ++i) {
    NVIC->ICER[i] = 0xFFFFFFFFUL;
    NVIC->ICPR[i] = 0xFFFFFFFFUL;
  }

#if (__ICACHE_PRESENT == 1U)
  SCB_DisableICache();
#endif

#if (__DCACHE_PRESENT == 1U)
  SCB_DisableDCache();
#endif

  __DSB();
  __ISB();

  SCB->VTOR = bootloaderBase;
  __set_MSP(initialStack);
  __DSB();
  __ISB();
  __enable_irq();

  const auto jump = reinterpret_cast<JumpFunction>(resetHandler);
  jump();

  while (true) {
  }
}

void pollUsbCommands() {
  static char commandBuffer[kCommandBufferSize] = {};
  static size_t commandLength = 0;

  while (Serial.available() > 0) {
    const char ch = static_cast<char>(Serial.read());
    if (ch == '\r' || ch == '\n') {
      if (commandLength == 0) {
        continue;
      }

      commandBuffer[commandLength] = '\0';
      commandLength = 0;

      if (commandEquals(commandBuffer, "dfu") ||
          commandEquals(commandBuffer, "bootloader") ||
          commandEquals(commandBuffer, "reboot-dfu")) {
        Serial.println("Entering DFU");
        Serial.flush();
        delay(30);
        enterSystemDfu();
      } else if (commandStartsWith(commandBuffer, "model") ||
                 commandStartsWith(commandBuffer, "sidmodel")) {
        handleModelCommand(commandBuffer);
      } else if (commandStartsWith(commandBuffer, "wavealt") ||
                 commandStartsWith(commandBuffer, "alt")) {
        handleWaveformAltCommand(commandBuffer);
      } else if (commandEquals(commandBuffer, "audio") ||
                 commandEquals(commandBuffer, "audio?")) {
        printAudioStatus();
      } else if (commandEquals(commandBuffer, "bus") ||
                 commandEquals(commandBuffer, "bus?")) {
        printBusStatus();
      }
      continue;
    }

    if (commandLength + 1 < kCommandBufferSize) {
      commandBuffer[commandLength++] = ch;
    }
  }
}

void pollUserButtonForDfu() {
  static unsigned long pressedAtMs = 0;

  if (!userButtonPressed()) {
    pressedAtMs = 0;
    return;
  }

  if (pressedAtMs == 0) {
    pressedAtMs = millis();
    return;
  }

  if (millis() - pressedAtMs >= kDfuButtonHoldMs) {
    enterSystemDfu();
  }
}
#endif

void updateSpiActivityLed() {
  static uint32_t lastFrameCount = 0;
  static unsigned long ledActiveUntilMs = 0;

  const uint32_t frameCount = sid_bus_gpio_event_count();
  if (frameCount != lastFrameCount) {
    lastFrameCount = frameCount;
    ledActiveUntilMs = millis() + kSpiLedPulseMs;
  }

  setUserLed((long)(ledActiveUntilMs - millis()) > 0);
}

}  // namespace

void setup() {
#if TESID_HAS_USER_LED
  pinMode(kUserLedPin, OUTPUT);
  setUserLed(false);
#endif

#if TESID_HAS_USER_BUTTON
  pinMode(kUserButtonPin, INPUT_PULLUP);
#endif

  audio_engine_init(&kAudioEngineConfig);
  sid_bus_init();
  sid_bus_gpio_init();
  audio_output_init(&kAudioOutputConfig);
#if TESID_ENABLE_USB_DIAGNOSTICS
  Serial.begin(115200);
#endif
}

void loop() {
  sid_bus_gpio_poll();
  updateSpiActivityLed();
  audio_output_service();
#if TESID_ENABLE_USB_DIAGNOSTICS
  pollUsbCommands();
  pollUserButtonForDfu();
#endif
}
