#ifndef CRC32_H
#define CRC32_H

#include <stddef.h>
#include <stdint.h>

uint32_t crc32_calc(const void *data, size_t len);

#endif /* CRC32_H */
