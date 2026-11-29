#ifndef MAIN_H
#define MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f1xx_hal.h"

/* Board / Peripheral Pin Definitions (STM32F103C8T6 Blue Pill) */
#define ADC_LIGHT_Pin         GPIO_PIN_0
#define ADC_LIGHT_GPIO_Port   GPIOA

#define SERVO_PWM_Pin         GPIO_PIN_1
#define SERVO_PWM_GPIO_Port   GPIOA

#define SD_CS_Pin             GPIO_PIN_4
#define SD_CS_GPIO_Port       GPIOA

#define PROBE2_Pin            GPIO_PIN_8
#define PROBE2_GPIO_Port      GPIOA

#define LED_HEARTBEAT_Pin     GPIO_PIN_13
#define LED_HEARTBEAT_GPIO_Port GPIOC

#define LED_ARM_Pin           GPIO_PIN_1
#define LED_ARM_GPIO_Port     GPIOB

#define LED_ALARM_Pin         GPIO_PIN_10
#define LED_ALARM_GPIO_Port   GPIOB

#define PROBE3_Pin            GPIO_PIN_11
#define PROBE3_GPIO_Port      GPIOB

#define BTN_EVENT_Pin         GPIO_PIN_12
#define BTN_EVENT_GPIO_Port   GPIOB

#define PROBE0_Pin            GPIO_PIN_14
#define PROBE0_GPIO_Port      GPIOB

#define PROBE1_Pin            GPIO_PIN_15
#define PROBE1_GPIO_Port      GPIOB

extern UART_HandleTypeDef huart1;
extern I2C_HandleTypeDef  hi2c1;
extern SPI_HandleTypeDef  hspi1;
extern ADC_HandleTypeDef  hadc1;
extern TIM_HandleTypeDef  htim2;

void Error_Handler(void);

#ifdef __cplusplus
}
#endif

#endif /* MAIN_H */
