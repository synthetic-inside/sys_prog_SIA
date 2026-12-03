#include "main.h"
#include "stm32f1xx_it.h"
#include "FreeRTOS.h"
#include "task.h"

extern void app_uart_rx_isr(uint8_t byte);

volatile uint32_t g_pendsv_pending = 0U;
volatile uint32_t g_sched_started  = 0U;
volatile uint32_t g_use_psp        = 0U;
volatile uint32_t g_systick_lr     = 0xFFFFFFF9UL;
volatile uint32_t g_exti0_hits     = 0U;

static void dbg_putc(char c)
{
  while ((USART1->SR & USART_SR_TXE) == 0U) {}
  USART1->DR = (uint8_t)c;
}

static void dbg_puts(const char *s)
{
  while (*s != '\0') { dbg_putc(*s++); }
}

static void dbg_hex(uint32_t v)
{
  static const char hex[16] = "0123456789ABCDEF";
  for (int i = 28; i >= 0; i -= 4) { dbg_putc(hex[(v >> i) & 0xFU]); }
}

static void fault_puts(const char *s)
{
  SysTick->CTRL = 0U;
  dbg_puts(s);
  for (;;) {}
}

void NMI_Handler(void)      { fault_puts("\r\nFAULT NMI\r\n"); }
void HardFault_Handler(void){ fault_puts("\r\nFAULT HARD\r\n"); }
void MemManage_Handler(void){ fault_puts("\r\nFAULT MEM\r\n"); }
void BusFault_Handler(void) { fault_puts("\r\nFAULT BUS\r\n"); }
void UsageFault_Handler(void){ fault_puts("\r\nFAULT USAGE\r\n"); }
void DebugMon_Handler(void) {}

/* Start the first task directly in privileged Thread mode via
 * --wrap=vStartFirstTask. Auto-detects whether CONTROL.SPSEL (PSP) is
 * implemented (real STM32F103) or ignored (Wokwi single-SP Cortex-M3). */
void __attribute__((naked)) __wrap_vStartFirstTask(void);
void __attribute__((naked)) __wrap_vStartFirstTask(void)
{
  __asm volatile (
    " .syntax unified            \n"
    " .extern pxCurrentTCB       \n"
    " .extern g_sched_started    \n"
    " .extern g_use_psp          \n"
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
    " movs  r2, #2               \n"
    " msr   CONTROL, r2          \n"
    " isb                        \n"
    " mrs   r2, CONTROL          \n"
    " movs  r3, #2               \n"
    " tst   r2, r3               \n"
    " bne   1f                   \n"
    " mov   sp, r1               \n"
    " movs  r2, #0               \n"
    " b     2f                   \n"
    "1:                          \n"
    " movs  r2, #1               \n"
    "2:                          \n"
    " ldr   r3, =g_use_psp       \n"
    " str   r2, [r3]             \n"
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

/* Dual-mode context switch (PSP on real Cortex-M3, single-SP MSP on Wokwi). */
void __attribute__((naked)) rtos_pendsv_switch(void);
void __attribute__((naked)) rtos_pendsv_switch(void)
{
  __asm volatile (
    " .syntax unified            \n"
    " .extern pxCurrentTCB       \n"
    " .extern vTaskSwitchContext \n"
    " .extern g_use_psp          \n"
    " .extern g_systick_lr       \n"
    " cpsid i                    \n"
    " ldr   r0, =g_systick_lr    \n"
    " mov   r1, lr               \n"
    " str   r1, [r0]             \n"
    " ldr   r2, =g_use_psp       \n"
    " ldr   r2, [r2]             \n"
    " cmp   r2, #0               \n"
    " bne   1f                   \n"
    /* --- MSP / single-SP path (Wokwi STM32F103) --- */
    " mov   r0, sp               \n"
    " subs  r0, r0, #36          \n"
    " mov   sp, r0               \n"
    " ldr   r2, =pxCurrentTCB    \n"
    " ldr   r1, [r2]             \n"
    " str   r0, [r1]             \n"
    " mov   r3, lr               \n"
    " stmia r0!, {r3-r7}         \n"
    " mov   r4, r8               \n"
    " mov   r5, r9               \n"
    " mov   r6, r10              \n"
    " mov   r7, r11              \n"
    " stmia r0!, {r4-r7}         \n"
    " bl    vTaskSwitchContext   \n"
    " ldr   r2, =pxCurrentTCB    \n"
    " ldr   r1, [r2]             \n"
    " ldr   r0, [r1]             \n"
    " adds  r0, r0, #20          \n"
    " ldmia r0!, {r4-r7}         \n"
    " mov   r8, r4               \n"
    " mov   r9, r5               \n"
    " mov   r10, r6              \n"
    " mov   r11, r7              \n"
    " mov   sp, r0               \n"
    " subs  r0, r0, #36          \n"
    " ldmia r0!, {r3-r7}         \n"
    " ldr   r0, =g_systick_lr    \n"
    " ldr   r3, [r0]             \n"
    " cpsie i                    \n"
    " bx    r3                   \n"
    /* --- PSP path (real Cortex-M3 hardware) --- */
    "1:                          \n"
    " mrs   r0, psp              \n"
    " ldr   r2, =pxCurrentTCB    \n"
    " ldr   r1, [r2]             \n"
    " subs  r0, r0, #36          \n"
    " str   r0, [r1]             \n"
    " mov   r3, lr               \n"
    " stmia r0!, {r3-r7}         \n"
    " mov   r4, r8               \n"
    " mov   r5, r9               \n"
    " mov   r6, r10              \n"
    " mov   r7, r11              \n"
    " stmia r0!, {r4-r7}         \n"
    " bl    vTaskSwitchContext   \n"
    " ldr   r2, =pxCurrentTCB    \n"
    " ldr   r1, [r2]             \n"
    " ldr   r0, [r1]             \n"
    " adds  r0, r0, #20          \n"
    " ldmia r0!, {r4-r7}         \n"
    " mov   r8, r4               \n"
    " mov   r9, r5               \n"
    " mov   r10, r6              \n"
    " mov   r11, r7              \n"
    " msr   psp, r0              \n"
    " subs  r0, r0, #36          \n"
    " ldmia r0!, {r3-r7}         \n"
    " ldr   r0, =g_systick_lr    \n"
    " ldr   r3, [r0]             \n"
    " cpsie i                    \n"
    " bx    r3                   \n"
    " .ltorg                     \n"
  );
}

/* Wokwi STM32F103 does not trigger PendSV on SCB->ICSR PENDSVSET.
 * Bridge yields through EXTI0 (immediate if software-triggerable) with
 * guaranteed fallback inside SysTick_Handler -> rtos_pendsv_switch tail-chain. */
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
  static uint32_t s_tk = 0U;
  uint32_t prev = portSET_INTERRUPT_MASK_FROM_ISR();
  s_tk++;
  if ((s_tk == 1U) || (s_tk >= 10U && s_tk <= 18U))
  {
    uint32_t psp = __get_PSP();
    const volatile uint32_t *f = (const volatile uint32_t *)psp;
    dbg_puts("\r\nTK ");
    dbg_hex(s_tk);
    dbg_puts(" psp=");
    dbg_hex(psp);
    dbg_puts(" pc=");
    dbg_hex(f[6]);
    dbg_puts(" lr=");
    dbg_hex(f[5]);
    dbg_puts(" psr=");
    dbg_hex(f[7]);
    dbg_puts(" p=");
    dbg_hex(g_pendsv_pending);
    dbg_puts(" e0=");
    dbg_hex(g_exti0_hits);
    dbg_puts("\r\n");
  }
  if (xTaskIncrementTick() != pdFALSE)
  {
    g_pendsv_pending = 1U;
  }
  uint32_t need_switch = 0U;
  if ((exc_return != 0xFFFFFFF1UL) && (g_pendsv_pending != 0U))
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
    " .syntax unified            \n"
    " .extern rtos_systick_step  \n"
    " .extern rtos_pendsv_switch \n"
    " mov  r0, lr                \n"
    " push {r0, lr}              \n"
    " bl   rtos_systick_step     \n"
    " pop  {r1, r2}              \n"
    " mov  lr, r2                \n"
    " cmp  r0, #0                \n"
    " bne  1f                    \n"
    " bx   lr                    \n"
    "1:                          \n"
    " ldr  r0, =rtos_pendsv_switch \n"
    " bx   r0                    \n"
    " .ltorg                     \n"
  );
}

void __attribute__((naked)) EXTI0_IRQHandler(void);
void __attribute__((naked)) EXTI0_IRQHandler(void)
{
  __asm volatile (
    " .syntax unified            \n"
    " .extern rtos_pendsv_switch \n"
    " .extern g_pendsv_pending   \n"
    " .extern g_exti0_hits       \n"
    " ldr  r0, =g_exti0_hits     \n"
    " ldr  r1, [r0]              \n"
    " adds r1, #1                \n"
    " str  r1, [r0]              \n"
    " ldr  r0, =0x40010414       \n" /* EXTI->PR */
    " movs r1, #1                \n"
    " str  r1, [r0]              \n"
    " ldr  r0, =0xE000E280       \n" /* NVIC->ICPR[0] */
    " movs r1, #64               \n" /* 1 << EXTI0_IRQn (IRQ #6) */
    " str  r1, [r0]              \n"
    " mov  r1, lr                \n"
    " ldr  r0, =0xFFFFFFF1       \n"
    " cmp  r1, r0                \n"
    " beq  1f                    \n"
    " cpsid i                    \n"
    " ldr  r0, =g_pendsv_pending \n"
    " ldr  r1, [r0]              \n"
    " cmp  r1, #0                \n"
    " beq  2f                    \n"
    " movs r1, #0                \n"
    " str  r1, [r0]              \n"
    " cpsie i                    \n"
    " ldr  r0, =rtos_pendsv_switch \n"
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
