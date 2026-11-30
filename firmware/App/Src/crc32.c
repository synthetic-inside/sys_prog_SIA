#include "crc32.h"

uint32_t crc32_calc(const void *data, size_t len)
{
  const uint8_t *bytes = (const uint8_t *)data;
  uint32_t crc = 0xFFFFFFFFU;

  for (size_t i = 0U; i < len; i++)
  {
    crc ^= (uint32_t)bytes[i];
    for (uint8_t bit = 0U; bit < 8U; bit++)
    {
      if ((crc & 1U) != 0U)
      {
        crc = (crc >> 1) ^ 0xEDB88320U;
      }
      else
      {
        crc >>= 1;
      }
    }
  }
  return ~crc;
}
