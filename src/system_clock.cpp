#include <Arduino.h>

extern "C" void SystemClock_Config(void) {
  RCC_OscInitTypeDef oscillators = {};
  RCC_PeriphCLKInitTypeDef peripheralClocks = {};

  oscillators.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  oscillators.HSIState = RCC_HSI_ON;
  oscillators.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  oscillators.PLL.PLLState = RCC_PLL_NONE;
  if (HAL_RCC_OscConfig(&oscillators) != HAL_OK) {
    Error_Handler();
  }

  peripheralClocks.PeriphClockSelection = RCC_PERIPHCLK_CKPER | RCC_PERIPHCLK_SPI123;
  peripheralClocks.CkperClockSelection = RCC_CLKPSOURCE_HSI;
  peripheralClocks.Spi123ClockSelection = RCC_SPI123CLKSOURCE_CLKP;
  if (HAL_RCCEx_PeriphCLKConfig(&peripheralClocks) != HAL_OK) {
    Error_Handler();
  }
}
