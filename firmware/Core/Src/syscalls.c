#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>
#include "main.h"

int _write(int file, char *ptr, int len)
{
  if (file != STDOUT_FILENO && file != STDERR_FILENO)
  {
    errno = EBADF;
    return -1;
  }
  if (len <= 0)
  {
    return 0;
  }
  for (int i = 0; i < len; i++)
  {
    while ((USART1->SR & USART_SR_TXE) == 0U) {}
    USART1->DR = (uint8_t)ptr[i];
  }
  return len;
}
