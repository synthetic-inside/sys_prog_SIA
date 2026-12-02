#include "stm32f1xx_hal.h"
#include "FreeRTOS.h"
#include "task.h"

/* HAL timebase compatible with FreeRTOS + Wokwi STM32F103:
 * - SysTick belongs exclusively to FreeRTOS (port.c).
 * - Before vTaskStartScheduler(), HAL_GetTick() reads DWT->CYCCNT (zero TIM4 IRQ lockup).
 * - After vTaskStartScheduler(), HAL_GetTick() delegates to xTaskGetTickCount() (1 kHz). */
HAL_StatusTypeDef HAL_InitTick(uint32_t TickPriority)
{
  (void)TickPriority;
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CTRL        |= DWT_CTRL_CYCCNTENA_Msk;
  return HAL_OK;
}

uint32_t HAL_GetTick(void)
{
  if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED)
  {
    return (uint32_t)xTaskGetTickCount();
  }
  uint32_t khz = SystemCoreClock / 1000U;
  if (khz == 0U)
  {
    khz = 8000U;
  }
  return DWT->CYCCNT / khz;
}

void HAL_SuspendTick(void)
{
}

void HAL_ResumeTick(void)
{
}
