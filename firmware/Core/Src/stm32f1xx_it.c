#include "main.h"
#include "stm32f1xx_it.h"

extern void app_uart_rx_isr(uint8_t byte);

void NMI_Handler(void)      { while (1) {} }
void HardFault_Handler(void){ while (1) {} }
void MemManage_Handler(void){ while (1) {} }
void BusFault_Handler(void) { while (1) {} }
void UsageFault_Handler(void){ while (1) {} }
void DebugMon_Handler(void) {}

/* PendSV_Handler and SysTick_Handler are provided by FreeRTOS ARM_CM0 port.
 * With configENABLE_MPU=0, SVC is only used once by vStartFirstTask(); branch
 * directly to vRestoreContextOfFirstTask() so Wokwi's stacked SVC PC offset
 * never trips vPortSVCHandler_C's ucSVCNumber check (port.c:903). */
extern void vRestoreContextOfFirstTask(void);
void __attribute__((naked)) __wrap_vPortSVCHandler_C(void);
void __attribute__((naked)) __wrap_vPortSVCHandler_C(void)
{
  __asm volatile (
    " ldr r0, =vRestoreContextOfFirstTask \n"
    " bx r0 \n"
  );
}

void EXTI15_10_IRQHandler(void)
{
  HAL_GPIO_EXTI_IRQHandler(BTN_EVENT_Pin);
}

void USART1_IRQHandler(void)
{
  if ((USART1->SR & USART_SR_RXNE) != 0U)
  {
    uint8_t b = (uint8_t)(USART1->DR & 0xFFU);
    app_uart_rx_isr(b);
  }
  if ((USART1->SR & USART_SR_ORE) != 0U)
  {
    volatile uint32_t tmp = USART1->DR;
    (void)tmp;
  }
}
