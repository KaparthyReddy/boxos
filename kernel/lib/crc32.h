#ifndef BOXOS_LIB_CRC32_H
#define BOXOS_LIB_CRC32_H

#include <stddef.h>
#include <stdint.h>

uint32_t crc32(const void *data, size_t len);

#endif
