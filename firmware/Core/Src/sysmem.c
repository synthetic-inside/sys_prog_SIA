#include <errno.h>
#include <stddef.h>
#include <stdint.h>

static uint8_t *s_heap_end = NULL;

void *_sbrk(ptrdiff_t incr)
{
  extern uint8_t  _end;
  extern uint8_t  _estack;
  extern uint32_t _Min_Stack_Size;

  const uint32_t stack_limit = (uint32_t)&_estack - (uint32_t)&_Min_Stack_Size;
  const uint8_t *max_heap    = (const uint8_t *)stack_limit;

  if (s_heap_end == NULL)
  {
    s_heap_end = &_end;
  }

  if (s_heap_end + incr > max_heap)
  {
    errno = ENOMEM;
    return (void *)-1;
  }

  uint8_t *prev_heap_end = s_heap_end;
  s_heap_end += incr;
  return (void *)prev_heap_end;
}
