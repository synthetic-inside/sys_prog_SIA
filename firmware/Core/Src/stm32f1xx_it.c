#include "main.h"
#include "stm32f1xx_it.h"

extern void app_uart_rx_isr(uint8_t byte);

static void fault_puts(const char *s)
{
  SysTick->CTRL = 0U;
  while (*s != '\0')
  {
    while ((USART1->SR & USART_SR_TXE) == 0U) {}
    USART1->DR = (uint8_t)(*s++);
  }
  for (;;) {}
}

void NMI_Handler(void)      { fault_puts("\r\nFAULT NMI\r\n"); }
void HardFault_Handler(void){ fault_puts("\r\nFAULT HARD\r\n"); }
void MemManage_Handler(void){ fault_puts("\r\nFAULT MEM\r\n"); }
void BusFault_Handler(void) { fault_puts("\r\nFAULT BUS\r\n"); }
void UsageFault_Handler(void){ fault_puts("\r\nFAULT USAGE\r\n"); }
void DebugMon_Handler(void) {}

/* PendSV_Handler and SysTick_Handler are provided by FreeRTOS ARM_CM0 port.
 * Start the first task directly in privileged Thread mode using PSP via
 * --wrap=vStartFirstTask, avoiding Wokwi's deferred SVC dispatch quirk. */
void __attribute__((naked)) __wrap_vStartFirstTask(void);
void __attribute__((naked)) __wrap_vStartFirstTask(void)
{
  __asm volatile (
    " .syntax unified          \n"
    " .extern pxCurrentTCB     \n"
    " ldr   r2, =pxCurrentTCB  \n"
    " ldr   r1, [r2]           \n"
    " ldr   r0, [r1]           \n"
    " adds  r0, #4             \n"
    " ldmia r0!, {r4-r7}       \n"
    " ldmia r0!, {r2-r3}       \n"
    " mov   r8, r2             \n"
    " mov   r9, r3             \n"
    " ldmia r0!, {r2-r3}       \n"
    " mov   r10, r2            \n"
    " mov   r11, r3            \n"
    " mov   r1, r0             \n"
    " adds  r1, #32            \n"
    " msr   psp, r1            \n"
    " movs  r1, #2             \n"
    " msr   CONTROL, r1        \n"
    " isb                      \n"
    " ldr   r1, [r0, #20]      \n"
    " mov   lr, r1             \n"
    " ldr   r1, [r0, #24]      \n"
    " orrs  r1, r1, #1         \n"
    " ldr   r0, [r0, #0]       \n"
    " cpsie i                  \n"
    " bx    r1                 \n"
    " .ltorg                   \n"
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
