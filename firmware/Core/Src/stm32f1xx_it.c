#include <stdio.h>
#include "main.h"
#include "stm32f1xx_it.h"
#include "perf.h"
#include "FreeRTOS.h"
#include "task.h"

extern void app_uart_rx_isr(uint8_t byte);
extern void bsp_btn_dispatch_from_isr(uint32_t press_cyc);

volatile uint32_t g_pendsv_pending = 0U;
volatile uint32_t g_sched_started  = 0U;
volatile uint32_t g_crit_depth     = 0U;
volatile uint32_t g_deferred_ticks = 0U;
volatile uint32_t g_deferred_btn   = 0U;
volatile uint32_t g_deferred_btn_c = 0U;
volatile uint32_t g_use_psp        = 0U;
volatile uint32_t g_systick_lr     = 0xFFFFFFF9UL;
volatile uint32_t g_dbg_yields     = 0U;
volatile uint32_t g_dbg_exti0      = 0U;
volatile uint32_t g_dbg_switches   = 0U;
volatile uint32_t g_dbg_def_ticks  = 0U;

void NMI_Handler(void)      { while (1) {} }
void HardFault_Handler(void)
{
  SysTick->CTRL = 0U;
  __disable_irq();
  uint32_t psp = __get_PSP();
  const volatile uint32_t *f = (const volatile uint32_t *)psp;
  printf("FATAL HardFault psp=0x%08lX pc=0x%08lX lr=0x%08lX cd=%lu dt=%lu\r\n",
         (unsigned long)psp, (unsigned long)f[6], (unsigned long)f[5],
         (unsigned long)g_crit_depth, (unsigned long)g_dbg_def_ticks);
  while (1) {}
}
void MemManage_Handler(void){ HardFault_Handler(); }
void BusFault_Handler(void) { HardFault_Handler(); }
void UsageFault_Handler(void){ HardFault_Handler(); }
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
    " .extern g_crit_depth       \n"
    " .extern g_use_psp          \n"
    " ldr   r0, =g_crit_depth    \n"
    " movs  r1, #0               \n"
    " str   r1, [r0]             \n"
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

/* Wokwi STM32F103 does not trigger PendSV on SCB->ICSR PENDSVSET, and its
 * EXTI->SWIER triggers EXTI0 synchronously before advancing PC past the store.
 * Dedicated trigger + stacked-PC fixup in EXTI0_IRQHandler gives sub-us yields
 * on both Wokwi and real STM32F103 silicon, with SysTick/EXTI15_10 tail-chain. */
void __attribute__((naked)) rtos_trigger_exti0(void);
void __attribute__((naked)) rtos_trigger_exti0(void)
{
  __asm volatile (
    " .syntax unified          \n"
    " .global rtos_swier_insn  \n"
    " .global rtos_swier_next  \n"
    " ldr  r0, =0x40010400     \n" /* EXTI base */
    " movs r1, #1              \n"
    "rtos_swier_insn:          \n"
    " str  r1, [r0, #16]       \n" /* EXTI->SWIER = EXTI_SWIER_SWIER0 */
    "rtos_swier_next:          \n"
    " bx   lr                  \n"
    " .ltorg                   \n"
  );
}

void rtos_request_yield_from_isr(void)
{
  g_pendsv_pending = 1U;
}

void __wrap_vPortYield(void);
void __wrap_vPortYield(void)
{
  g_dbg_yields++;
  g_pendsv_pending = 1U;
  /* Track critical nesting in software because Wokwi's MRS IPSR returns full xPSR (T=1). */
  if ((g_sched_started != 0U) && (g_crit_depth == 0U))
  {
    rtos_trigger_exti0();
    while (g_pendsv_pending != 0U)
    {
      __NOP();
    }
  }
}

extern void __real_vPortEnterCritical(void);
void __wrap_vPortEnterCritical(void);
void __wrap_vPortEnterCritical(void)
{
  g_crit_depth++;
  __DMB();
  __real_vPortEnterCritical();
}

extern void __real_vPortExitCritical(void);
void __wrap_vPortExitCritical(void);
void __wrap_vPortExitCritical(void)
{
  __real_vPortExitCritical();
  __DMB();
  if (g_crit_depth > 0U)
  {
    g_crit_depth--;
  }
  if ((g_sched_started != 0U) && (g_crit_depth == 0U) && (g_pendsv_pending != 0U))
  {
    rtos_trigger_exti0();
    while (g_pendsv_pending != 0U)
    {
      __NOP();
    }
  }
}

uint32_t rtos_systick_step(uint32_t exc_return);
uint32_t rtos_systick_step(uint32_t exc_return)
{
  /* Guard against Wokwi SysTick preempting while PRIMASK=1 (critical section):
   * defer tick processing until g_crit_depth == 0 so lists/queues are never
   * mutated mid-critical-section and context switches never run with g_crit_depth > 0. */
  if (g_crit_depth != 0U)
  {
    g_deferred_ticks++;
    g_dbg_def_ticks++;
    return 0U;
  }

  uint32_t prev = portSET_INTERRUPT_MASK_FROM_ISR();
  if (g_deferred_btn != 0U)
  {
    uint32_t cyc = g_deferred_btn_c;
    g_deferred_btn = 0U;
    bsp_btn_dispatch_from_isr(cyc);
  }
  uint32_t ticks = 1U + g_deferred_ticks;
  g_deferred_ticks = 0U;
  while (ticks > 0U)
  {
    if (xTaskIncrementTick() != pdFALSE)
    {
      g_pendsv_pending = 1U;
    }
    ticks--;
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
    " .syntax unified              \n"
    " .extern rtos_pendsv_switch   \n"
    " .extern g_pendsv_pending     \n"
    " .extern g_dbg_exti0          \n"
    " .extern rtos_swier_insn      \n"
    " .extern rtos_swier_next      \n"
    " ldr  r0, =g_dbg_exti0        \n"
    " ldr  r1, [r0]                \n"
    " adds r1, #1                  \n"
    " str  r1, [r0]                \n"
    " ldr  r0, =0x40010414         \n" /* EXTI->PR */
    " movs r1, #1                  \n"
    " str  r1, [r0]                \n"
    " ldr  r0, =0xE000E280         \n" /* NVIC->ICPR[0] */
    " movs r1, #64                 \n" /* 1 << EXTI0_IRQn (IRQ #6) */
    " str  r1, [r0]                \n"
    " mov  r1, lr                  \n"
    " ldr  r0, =0xFFFFFFF1         \n"
    " cmp  r1, r0                  \n"
    " beq  1f                      \n"
    " mrs  r0, psp                 \n"
    " ldr  r1, [r0, #24]           \n"
    " ldr  r2, =rtos_swier_insn    \n"
    " movs r3, #1                  \n"
    " bics r2, r3                  \n"
    " cmp  r1, r2                  \n"
    " bne  0f                      \n"
    " ldr  r2, =rtos_swier_next    \n"
    " bics r2, r3                  \n"
    " str  r2, [r0, #24]           \n"
    "0:                            \n"
    " cpsid i                      \n"
    " ldr  r0, =g_crit_depth       \n"
    " ldr  r1, [r0]                \n"
    " cmp  r1, #0                  \n"
    " bne  1f                      \n"
    " ldr  r0, =g_pendsv_pending   \n"
    " ldr  r1, [r0]                \n"
    " cmp  r1, #0                  \n"
    " beq  2f                      \n"
    " movs r1, #0                  \n"
    " str  r1, [r0]                \n"
    " ldr  r0, =rtos_pendsv_switch \n"
    " bx   r0                      \n"
    "2:                            \n"
    " cpsie i                      \n"
    "1:                            \n"
    " bx   lr                      \n"
    " .ltorg                       \n"
  );
}

uint32_t rtos_exti15_10_step(uint32_t exc_return);
uint32_t rtos_exti15_10_step(uint32_t exc_return)
{
  /* Same Wokwi PRIMASK guard as SysTick: never touch QP/FreeRTOS queues while g_crit_depth > 0 */
  if (g_crit_depth != 0U)
  {
    if (__HAL_GPIO_EXTI_GET_IT(BTN_EVENT_Pin) != 0U)
    {
      __HAL_GPIO_EXTI_CLEAR_IT(BTN_EVENT_Pin);
      if (g_deferred_btn == 0U)
      {
        g_deferred_btn_c = perf_now();
        g_deferred_btn   = 1U;
      }
    }
    return 0U;
  }

  HAL_GPIO_EXTI_IRQHandler(BTN_EVENT_Pin);
  uint32_t prev = portSET_INTERRUPT_MASK_FROM_ISR();
  uint32_t need_switch = 0U;
  if ((exc_return != 0xFFFFFFF1UL) && (g_pendsv_pending != 0U))
  {
    g_pendsv_pending = 0U;
    need_switch      = 1U;
  }
  portCLEAR_INTERRUPT_MASK_FROM_ISR(prev);
  return need_switch;
}

void __attribute__((naked)) EXTI15_10_IRQHandler(void)
{
  __asm volatile (
    " .syntax unified              \n"
    " .extern rtos_exti15_10_step  \n"
    " .extern rtos_pendsv_switch   \n"
    " mov  r0, lr                  \n"
    " push {r0, lr}                \n"
    " bl   rtos_exti15_10_step     \n"
    " pop  {r1, r2}                \n"
    " mov  lr, r2                  \n"
    " cmp  r0, #0                  \n"
    " bne  1f                      \n"
    " bx   lr                      \n"
    "1:                            \n"
    " ldr  r0, =rtos_pendsv_switch \n"
    " bx   r0                      \n"
    " .ltorg                       \n"
  );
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
