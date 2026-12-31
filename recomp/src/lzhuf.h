#ifndef LZHUF_H
#define LZHUF_H
#include <stddef.h>
/* Unpacks one LZHUF-compressed file. Returns the unpacked size and a malloc'd buffer
   in *out (caller frees), or -1. */
long lzhuf_decode(const unsigned char *src, size_t n, unsigned char **out);
#endif
