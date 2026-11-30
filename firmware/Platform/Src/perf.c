#include <malloc.h>
#include <stdio.h>
#include "perf.h"

#define STACK_PATTERN 0xDEADBEEFU

extern uint32_t _estack;
extern uint32_t _Min_Stack_Size;

static uint32_t s_last_cyc = 0U;
static uint64_t s_total_cyc = 0ULL;

void perf_init(void)
{
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CYCCNT = 0U;
  DWT->CTRL  |= DWT_CTRL_CYCCNTENA_Msk;
  s_last_cyc  = 0U;
  s_total_cyc = 0ULL;
}

uint32_t perf_now(void)
{
  return DWT->CYCCNT;
}

uint64_t perf_now_us64(void)
{
  uint32_t now = DWT->CYCCNT;
  uint32_t delta = now - s_last_cyc; /* Unsigned wrap-safe across 59.65 s @ 72 MHz */
  s_last_cyc = now;
  s_total_cyc += (uint64_t)delta;
  return s_total_cyc / (uint64_t)(SystemCoreClock / 1000000U);
}

uint32_t perf_cycles_to_us(uint32_t cyc)
{
  return cyc / (SystemCoreClock / 1000000U);
}

void perf_stat_reset(perf_stat_t *s)
{
  if (s != NULL)
  {
    s->count = 0U;
    s->min   = 0U;
    s->max   = 0U;
    s->sum   = 0ULL;
  }
}

void perf_add(perf_stat_t *s, uint32_t cyc)
{
  if (s == NULL)
  {
    return;
  }
  if (s->count == 0U || cyc < s->min)
  {
    s->min = cyc;
  }
  if (cyc > s->max)
  {
    s->max = cyc;
  }
  s->sum += (uint64_t)cyc;
  s->count++;
}

void perf_print_stat(const perf_stat_t *s)
{
  if (s == NULL)
  {
    return;
  }
  uint32_t min_us = (s->count > 0U) ? perf_cycles_to_us(s->min) : 0U;
  uint32_t avg_us = (s->count > 0U) ? perf_cycles_to_us((uint32_t)(s->sum / s->count)) : 0U;
  uint32_t max_us = (s->count > 0U) ? perf_cycles_to_us(s->max) : 0U;
  printf("STAT name=%s n=%lu min_us=%lu avg_us=%lu max_us=%lu\r\n",
         s->name, (unsigned long)s->count,
         (unsigned long)min_us, (unsigned long)avg_us, (unsigned long)max_us);
}

void perf_jitter_reset(perf_jitter_t *j, uint32_t period_us)
{
  if (j == NULL)
  {
    return;
  }
  j->period_us     = period_us;
  j->t_prev        = 0U;
  j->count         = 0U;
  j->jitter_min_us = INT32_MAX;
  j->jitter_max_us = INT32_MIN;
  j->missed        = 0U;
}

void perf_jitter_sample(perf_jitter_t *j, uint32_t now_cyc)
{
  if (j == NULL)
  {
    return;
  }
  if (j->t_prev != 0U)
  {
    int32_t dt_us  = (int32_t)perf_cycles_to_us(now_cyc - j->t_prev);
    int32_t jitter = dt_us - (int32_t)j->period_us;
    if (jitter < j->jitter_min_us)
    {
      j->jitter_min_us = jitter;
    }
    if (jitter > j->jitter_max_us)
    {
      j->jitter_max_us = jitter;
    }
    if (dt_us > (int32_t)(2U * j->period_us))
    {
      j->missed++;
    }
    j->count++;
  }
  j->t_prev = now_cyc;
}

static uint32_t *stack_bottom(void)
{
  return (uint32_t *)((uint32_t)&_estack - (uint32_t)&_Min_Stack_Size);
}

void stack_paint(void)
{
  uint32_t *p  = stack_bottom();
  uint32_t *sp = (uint32_t *)__get_MSP();
  while (p < (sp - 16))
  {
    *p++ = STACK_PATTERN;
  }
}

uint32_t stack_used_bytes(void)
{
  uint32_t *p = stack_bottom();
  while (p < &_estack && *p == STACK_PATTERN)
  {
    p++;
  }
  return (uint32_t)&_estack - (uint32_t)p;
}

uint32_t stack_reserved_bytes(void)
{
  return (uint32_t)&_Min_Stack_Size;
}

void heap_report(void)
{
  struct mallinfo mi = mallinfo();
  printf("HEAP arena=%u used=%u free=%u\r\n",
         (unsigned int)mi.arena,
         (unsigned int)mi.uordblks,
         (unsigned int)mi.fordblks);
}
