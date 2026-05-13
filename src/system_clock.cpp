#include <Arduino.h>

#include "sid_project_config.h"

extern "C" void SystemClock_Config(void) {
  RCC_OscInitTypeDef oscillators = {};
  RCC_PeriphCLKInitTypeDef peripheralClocks = {};

  oscillators.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  oscillators.HSIState = RCC_HSI_ON;
  oscillators.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
#if TESID_ENABLE_USB_DIAGNOSTICS
  oscillators.OscillatorType |= RCC_OSCILLATORTYPE_HSI48;
  oscillators.HSI48State = RCC_HSI48_ON;
#endif
  oscillators.PLL.PLLState = RCC_PLL_NONE;
  if (HAL_RCC_OscConfig(&oscillators) != HAL_OK) {
    Error_Handler();
  }

  peripheralClocks.PeriphClockSelection = RCC_PERIPHCLK_CKPER | RCC_PERIPHCLK_SPI123;
#if TESID_ENABLE_USB_DIAGNOSTICS
  peripheralClocks.PeriphClockSelection |= RCC_PERIPHCLK_USB;
  peripheralClocks.UsbClockSelection = RCC_USBCLKSOURCE_HSI48;
#endif
  peripheralClocks.CkperClockSelection = RCC_CLKPSOURCE_HSI;
  peripheralClocks.Spi123ClockSelection = RCC_SPI123CLKSOURCE_CLKP;
  if (HAL_RCCEx_PeriphCLKConfig(&peripheralClocks) != HAL_OK) {
    Error_Handler();
  }

#if TESID_ENABLE_USB_DIAGNOSTICS && defined(CRS) && defined(RCC_CRS_SYNC_SOURCE_USB1)
  RCC_CRSInitTypeDef clockRecovery = {};

  __HAL_RCC_CRS_CLK_ENABLE();
  clockRecovery.Prescaler = RCC_CRS_SYNC_DIV1;
  clockRecovery.Source = RCC_CRS_SYNC_SOURCE_USB1;
  clockRecovery.ReloadValue = RCC_CRS_RELOADVALUE_DEFAULT;
  clockRecovery.ErrorLimitValue = RCC_CRS_ERRORLIMIT_DEFAULT;
  clockRecovery.Polarity = RCC_CRS_SYNC_POLARITY_RISING;
  clockRecovery.HSI48CalibrationValue = RCC_CRS_HSI48CALIBRATION_DEFAULT;
  HAL_RCCEx_CRSConfig(&clockRecovery);
#endif

#if TESID_ENABLE_USB_DIAGNOSTICS
  HAL_PWREx_EnableUSBVoltageDetector();
#endif
}
