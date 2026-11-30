#include "stm32f1xx_hal.h"

/* TIM4 is dedicated as 1 kHz HAL Timebase Source so SysTick belongs exclusively to FreeRTOS (LR4 §4.10). */
TIM_HandleTypeDef htim4;

HAL_StatusTypeDef HAL_InitTick(uint32_t TickPriority)
{
  RCC_ClkInitTypeDef clkconfig;
  uint32_t           pFLatency;

  HAL_NVIC_SetPriority(TIM4_IRQn, TickPriority, 0U);
  HAL_NVIC_EnableIRQ(TIM4_IRQn);

  __HAL_RCC_TIM4_CLK_ENABLE();
  HAL_RCC_GetClockConfig(&clkconfig, &pFLatency);

  uint32_t tim_clk = HAL_RCC_GetPCLK1Freq();
  if (clkconfig.APB1CLKDivider != RCC_HCLK_DIV1)
  {
    tim_clk *= 2U;
  }

  /* Configure TIM4 for 1 MHz counter clock and 1 kHz update period */
  htim4.Instance               = TIM4;
  htim4.Init.Period            = (1000000U / 1000U) - 1U;
  htim4.Init.Prescaler         = (tim_clk / 1000000U) - 1U;
  htim4.Init.ClockDivision     = 0U;
  htim4.Init.CounterMode       = TIM_COUNTERMODE_UP;
  htim4.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;

  if (HAL_TIM_Base_Init(&htim4) == HAL_OK)
  {
    return HAL_TIM_Base_Start_IT(&htim4);
  }
  return HAL_ERROR;
}

void HAL_SuspendTick(void)
{
  __HAL_TIM_DISABLE_IT(&htim4, TIM_IT_UPDATE);
}

void HAL_ResumeTick(void)
{
  __HAL_TIM_ENABLE_IT(&htim4, TIM_IT_UPDATE);
}

void TIM4_IRQHandler(void)
{
  HAL_TIM_IRQHandler(&htim4);
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  if (htim->Instance == TIM4)
  {
    HAL_IncTick();
  }
}
