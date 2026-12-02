#include "main.h"
#include "stm32f1xx_it.h"
#include "FreeRTOS.h"
#include "task.h"

extern void app_uart_rx_isr(uint8_t byte);

volatile uint32_t g_pendsv_pending = 0U;
volatile uint32_t g_sched_started  = 0U;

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

/* Start the first task directly in privileged Thread mode using PSP via
 * --wrap=vStartFirstTask, avoiding Wokwi's deferred SVC dispatch quirk. */
void __attribute__((naked)) __wrap_vStartFirstTask(void);
void __attribute__((naked)) __wrap_vStartFirstTask(void)
{
  __asm volatile (
    " .syntax unified            \n"
    " .extern pxCurrentTCB       \n"
    " .extern g_sched_started    \n"
    " ldr   r0, =g_sched_started \n"
    " movs  r1, #1               \n"
    " str   r1, [r0]             \n"
    " ldr   r2, =pxCurrentTCB    \n"
    " ldr   r1, [r2]             \n"
    " ldr   r0, [r1]             \n"
    " adds  r0, #4               \n"
    " ldmia r0!, {r4-r7}         \n"
    " ldmia r0!, {r2-r3}         \n"
    " mov   r8, r2               \n"
    " mov   r9, r3               \n"
    " ldmia r0!, {r2-r3}         \n"
    " mov   r10, r2              \n"
    " mov   r11, r3              \n"
    " mov   r1, r0               \n"
    " adds  r1, #32              \n"
    " msr   psp, r1              \n"
    " movs  r1, #2               \n"
    " msr   CONTROL, r1          \n"
    " isb                        \n"
    " ldr   r1, [r0, #20]        \n"
    " mov   lr, r1               \n"
    " ldr   r1, [r0, #24]        \n"
    " orrs  r1, r1, #1           \n"
    " ldr   r0, [r0, #0]         \n"
    " cpsie i                    \n"
    " bx    r1                   \n"
    " .ltorg                     \n"
  );
}

/* Wokwi STM32F103 does not trigger PendSV on SCB->ICSR PENDSVSET.
 * Bridge yields through EXTI0 (immediate if software-triggerable) with
 * guaranteed fallback inside SysTick_Handler -> PendSV_Handler tail-chain. */
void rtos_request_yield_from_isr(void)
{
  g_pendsv_pending = 1U;
  EXTI->SWIER      = EXTI_SWIER_SWIER0;
  NVIC->ISPR[0]    = (1UL << EXTI0_IRQn);
}

void __wrap_vPortYield(void);
void __wrap_vPortYield(void)
{
  g_pendsv_pending = 1U;
  EXTI->SWIER      = EXTI_SWIER_SWIER0;
  NVIC->ISPR[0]    = (1UL << EXTI0_IRQn);
  __DSB();
  __ISB();
  if ((g_sched_started != 0U) && (__get_PRIMASK() == 0U) && (__get_IPSR() == 0U))
  {
    while (g_pendsv_pending != 0U)
    {
      __NOP();
    }
  }
}

extern void __real_vPortExitCritical(void);
void __wrap_vPortExitCritical(void);
void __wrap_vPortExitCritical(void)
{
  __real_vPortExitCritical();
  if ((g_sched_started != 0U) && (g_pendsv_pending != 0U) &&
      (__get_PRIMASK() == 0U) && (__get_IPSR() == 0U))
  {
    EXTI->SWIER   = EXTI_SWIER_SWIER0;
    NVIC->ISPR[0] = (1UL << EXTI0_IRQn);
    __DSB();
    __ISB();
    while (g_pendsv_pending != 0U)
    {
      __NOP();
    }
  }
}

uint32_t rtos_systick_step(uint32_t exc_return);
uint32_t rtos_systick_step(uint32_t exc_return)
{
  uint32_t prev = portSET_INTERRUPT_MASK_FROM_ISR();
  if (xTaskIncrementTick() != pdFALSE)
  {
    g_pendsv_pending = 1U;
  }
  uint32_t need_switch = 0U;
  if (((exc_return & 4U) != 0U) && (g_pendsv_pending != 0U))
  {
    g_pendsv_pending = 0U;
    need_switch      = 1U;
  }
  portCLEAR_INTERRUPT_MASK_FROM_ISR(prev);
  return need_switch;
}

void __attribute__((naked)) SysTick_Handler(void);
void __attribute__((naked)) SysTick_Handler(void)
{
  __asm volatile (
    " .syntax unified           \n"
    " .extern rtos_systick_step \n"
    " .extern PendSV_Handler    \n"
    " mov  r0, lr               \n"
    " push {r0, lr}             \n"
    " bl   rtos_systick_step    \n"
    " pop  {r1, r2}             \n"
    " mov  lr, r2               \n"
    " cmp  r0, #0               \n"
    " bne  1f                   \n"
    " bx   lr                   \n"
    "1:                         \n"
    " ldr  r0, =PendSV_Handler  \n"
    " bx   r0                   \n"
    " .ltorg                    \n"
  );
}

void __attribute__((naked)) EXTI0_IRQHandler(void);
void __attribute__((naked)) EXTI0_IRQHandler(void)
{
  __asm volatile (
    " .syntax unified            \n"
    " .extern PendSV_Handler     \n"
    " .extern g_pendsv_pending   \n"
    " ldr  r0, =0x40010414       \n" /* EXTI->PR */
    " movs r1, #1                \n"
    " str  r1, [r0]              \n"
    " ldr  r0, =0xE000E280       \n" /* NVIC->ICPR[0] */
    " movs r1, #64               \n" /* 1 << EXTI0_IRQn (IRQ #6) */
    " str  r1, [r0]              \n"
    " mov  r1, lr                \n"
    " movs r0, #4                \n"
    " tst  r1, r0                \n"
    " beq  1f                    \n"
    " cpsid i                    \n"
    " ldr  r0, =g_pendsv_pending \n"
    " ldr  r1, [r0]              \n"
    " cmp  r1, #0                \n"
    " beq  2f                    \n"
    " movs r1, #0                \n"
    " str  r1, [r0]              \n"
    " cpsie i                    \n"
    " ldr  r0, =PendSV_Handler   \n"
    " bx   r0                    \n"
    "2:                          \n"
    " cpsie i                    \n"
    "1:                          \n"
    " bx   lr                    \n"
    " .ltorg                     \n"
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
