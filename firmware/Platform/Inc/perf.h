#ifndef PERF_H
#define PERF_H

#include <limits.h>
#include <stdint.h>
#include "stm32f1xx.h"

/* Fast 1-cycle GPIO probe macros (PB14=PROBE0, PB15=PROBE1, PA8=PROBE2, PB11=PROBE3) */
#define PROBE0_ON()  (GPIOB->BSRR = (1UL << 14))
#define PROBE0_OFF() (GPIOB->BSRR = (1UL << (14 + 16)))
#define PROBE1_ON()  (GPIOB->BSRR = (1UL << 15))
#define PROBE1_OFF() (GPIOB->BSRR = (1UL << (15 + 16)))
#define PROBE2_ON()  (GPIOA->BSRR = (1UL << 8))
#define PROBE2_OFF() (GPIOA->BSRR = (1UL << (8 + 16)))
#define PROBE3_ON()  (GPIOB->BSRR = (1UL << 11))
#define PROBE3_OFF() (GPIOB->BSRR = (1UL << (11 + 16)))

typedef struct {
  const char *name;
  uint32_t    count;
  uint32_t    min;
  uint32_t    max;
  uint64_t    sum;
} perf_stat_t;

typedef struct {
  uint32_t period_us;
  uint32_t t_prev;
  uint32_t count;
  int32_t  jitter_min_us;
  int32_t  jitter_max_us;
  uint32_t missed;
} perf_jitter_t;

void     perf_init(void);
uint32_t perf_now(void);
uint64_t perf_now_us64(void);
uint32_t perf_cycles_to_us(uint32_t cyc);

void perf_stat_reset(perf_stat_t *s);
void perf_add(perf_stat_t *s, uint32_t cyc);
void perf_print_stat(const perf_stat_t *s);

void perf_jitter_reset(perf_jitter_t *j, uint32_t period_us);
void perf_jitter_sample(perf_jitter_t *j, uint32_t now_cyc);

void     stack_paint(void);
uint32_t stack_used_bytes(void);
uint32_t stack_reserved_bytes(void);
void     heap_report(void);

#endif /* PERF_H */
