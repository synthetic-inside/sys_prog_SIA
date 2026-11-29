#ifndef STM32F1XX_HAL_CONF_H
#define STM32F1XX_HAL_CONF_H

#ifdef __cplusplus
extern "C" {
#endif

/* ########################## Module Selection ############################## */
/* Only modules required by the Incident Recorder platform are enabled.       */
#define HAL_MODULE_ENABLED
#define HAL_ADC_MODULE_ENABLED      /* ADC1_IN0 (PA0): ambient light / pot    */
#define HAL_CORTEX_MODULE_ENABLED   /* NVIC, SysTick                          */
#define HAL_CRC_MODULE_ENABLED      /* Hardware CRC-32 for journal integrity  */
#define HAL_DMA_MODULE_ENABLED      /* DMA1 controller support                */
#define HAL_EXTI_MODULE_ENABLED     /* EXTI12 (PB12): user event button       */
#define HAL_FLASH_MODULE_ENABLED    /* Flash latency for 72 MHz SYSCLK        */
#define HAL_GPIO_MODULE_ENABLED     /* GPIO / AFIO pin control                */
#define HAL_I2C_MODULE_ENABLED      /* I2C1 (PB6/PB7): MPU-6050 + SSD1306     */
#define HAL_PWR_MODULE_ENABLED      /* Power domain control                   */
#define HAL_RCC_MODULE_ENABLED      /* Clock tree (8 MHz HSE -> 72 MHz PLL)   */
#define HAL_SPI_MODULE_ENABLED      /* SPI1 (PA4..PA7): MicroSD card          */
#define HAL_TIM_MODULE_ENABLED      /* TIM2_CH2 (PA1): SG90 servo PWM         */
#define HAL_UART_MODULE_ENABLED     /* USART1 (PA9/PA10): CLI / telemetry     */

/* ########################## Oscillator Values ############################# */
#if !defined (HSE_VALUE)
  #define HSE_VALUE              8000000U
#endif

#if !defined (HSE_STARTUP_TIMEOUT)
  #define HSE_STARTUP_TIMEOUT    100U
#endif

#if !defined (HSI_VALUE)
  #define HSI_VALUE              8000000U
#endif

#if !defined (LSI_VALUE)
  #define LSI_VALUE              40000U
#endif

#if !defined (LSE_VALUE)
  #define LSE_VALUE              32768U
#endif

#if !defined (LSE_STARTUP_TIMEOUT)
  #define LSE_STARTUP_TIMEOUT    5000U
#endif

/* ########################### System Configuration ######################### */
#define VDD_VALUE                3300U
#define TICK_INT_PRIORITY        0x0FU
#define USE_RTOS                 0U
#define PREFETCH_ENABLE          1U

#define USE_HAL_ADC_REGISTER_CALLBACKS    0U
#define USE_HAL_I2C_REGISTER_CALLBACKS    0U
#define USE_HAL_SPI_REGISTER_CALLBACKS    0U
#define USE_HAL_TIM_REGISTER_CALLBACKS    0U
#define USE_HAL_UART_REGISTER_CALLBACKS   0U

#define USE_SPI_CRC              0U

/* ########################## Module Headers ################################ */
#ifdef HAL_RCC_MODULE_ENABLED
  #include "stm32f1xx_hal_rcc.h"
#endif

#ifdef HAL_GPIO_MODULE_ENABLED
  #include "stm32f1xx_hal_gpio.h"
#endif

#ifdef HAL_EXTI_MODULE_ENABLED
  #include "stm32f1xx_hal_exti.h"
#endif

#ifdef HAL_DMA_MODULE_ENABLED
  #include "stm32f1xx_hal_dma.h"
#endif

#ifdef HAL_CORTEX_MODULE_ENABLED
  #include "stm32f1xx_hal_cortex.h"
#endif

#ifdef HAL_ADC_MODULE_ENABLED
  #include "stm32f1xx_hal_adc.h"
#endif

#ifdef HAL_CRC_MODULE_ENABLED
  #include "stm32f1xx_hal_crc.h"
#endif

#ifdef HAL_FLASH_MODULE_ENABLED
  #include "stm32f1xx_hal_flash.h"
#endif

#ifdef HAL_I2C_MODULE_ENABLED
  #include "stm32f1xx_hal_i2c.h"
#endif

#ifdef HAL_PWR_MODULE_ENABLED
  #include "stm32f1xx_hal_pwr.h"
#endif

#ifdef HAL_SPI_MODULE_ENABLED
  #include "stm32f1xx_hal_spi.h"
#endif

#ifdef HAL_TIM_MODULE_ENABLED
  #include "stm32f1xx_hal_tim.h"
#endif

#ifdef HAL_UART_MODULE_ENABLED
  #include "stm32f1xx_hal_uart.h"
#endif

#ifdef USE_FULL_ASSERT
  #define assert_param(expr) ((expr) ? (void)0U : assert_failed((uint8_t *)__FILE__, __LINE__))
  void assert_failed(uint8_t *file, uint32_t line);
#else
  #define assert_param(expr) ((void)0U)
#endif

#ifdef __cplusplus
}
#endif

#endif /* STM32F1XX_HAL_CONF_H */
