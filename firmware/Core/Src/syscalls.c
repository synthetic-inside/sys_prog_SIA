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
  if (HAL_UART_Transmit(&huart1, (uint8_t *)ptr, (uint16_t)len, HAL_MAX_DELAY) != HAL_OK)
  {
    errno = EIO;
    return -1;
  }
  return len;
}
