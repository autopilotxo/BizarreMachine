#ifndef RNC_H
#define RNC_H
#include <stddef.h>
#include <stdint.h>
/* Rob Northen ProPack. Returns unpacked size from the header, or 0 if src is not RNC. */
size_t rnc_unpacked_size(const uint8_t *src, size_t srclen);
size_t rnc_packed_size(const uint8_t *src, size_t srclen); /* header + data */
/* Unpack into dst (must hold rnc_unpacked_size bytes). Returns 0 on success, <0 on error:
   -1 not RNC, -2 unsupported method, -3 packed CRC, -4 bad data, -5 unpacked CRC. */
int rnc_unpack(const uint8_t *src, size_t srclen, uint8_t *dst);
uint16_t rnc_crc16(const uint8_t *p, size_t n);
const char *rnc_error(int code);
#endif
