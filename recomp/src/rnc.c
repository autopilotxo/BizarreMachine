/* RNC ProPack method 1 decoder. Bit-exact with the decruncher in the game's ACHAOS stub
   (little-endian 16-bit bitstream, three Huffman tables per chunk, literal runs re-align). */
#include "rnc.h"
#include <stdlib.h>
#include <string.h>

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

uint16_t rnc_crc16(const uint8_t *p, size_t n) {
    static uint16_t tab[256]; static int init;
    if (!init) {
        for (int i = 0; i < 256; i++) { uint16_t c = (uint16_t)i;
            for (int k = 0; k < 8; k++) c = (c & 1) ? (c >> 1) ^ 0xA001 : c >> 1;
            tab[i] = c; }
        init = 1;
    }
    uint16_t c = 0;
    while (n--) c = tab[(c ^ *p++) & 0xff] ^ (c >> 8);
    return c;
}

size_t rnc_unpacked_size(const uint8_t *s, size_t n) {
    if (n < 18 || s[0] != 'R' || s[1] != 'N' || s[2] != 'C') return 0;
    return be32(s + 4);
}
size_t rnc_packed_size(const uint8_t *s, size_t n) {
    if (!rnc_unpacked_size(s, n)) return 0;
    return 18 + be32(s + 8);
}

typedef struct { const uint8_t *p; uint32_t buf; int cnt; } bits_t;
typedef struct { uint16_t mask, code; uint8_t len, sym; } huff_t;
typedef struct { huff_t e[32]; int n; } table_t;

static int refill(bits_t *b, int n) {
    b->cnt += n;
    b->buf >>= b->cnt;
    b->buf = (b->buf & 0xffff) | ((uint32_t)(b->p[3] << 8 | b->p[2]) << 16);
    b->p += 2;
    n -= b->cnt;
    b->cnt = 16 - n;
    return n;
}
static uint32_t getbits(bits_t *b, int n) {
    uint32_t v = b->buf & ((1u << n) - 1);
    b->cnt -= n;
    if (b->cnt < 0) n = refill(b, n);
    b->buf >>= n;
    return v;
}
static void realign(bits_t *b) {
    uint32_t v = (uint32_t)b->p[2] << 16 | b->p[1] << 8 | b->p[0];
    b->buf = (b->buf & ((1u << b->cnt) - 1)) | (v << b->cnt);
}
static void read_table(bits_t *b, table_t *t) {
    int lens[32], n = (int)getbits(b, 5);
    for (int i = 0; i < n; i++) lens[i] = (int)getbits(b, 4);
    uint32_t code = 0, inc = 0x80000000u;
    t->n = 0;
    for (int bl = 1; bl <= 16; bl++, inc >>= 1)
        for (int sym = 0; sym < n; sym++) if (lens[sym] == bl) {
            uint32_t c = code >> (32 - bl), r = 0;
            for (int k = 0; k < bl; k++) r = (r << 1) | ((c >> k) & 1);
            huff_t *e = &t->e[t->n++];
            e->mask = (uint16_t)((1u << bl) - 1); e->code = (uint16_t)r; e->len = (uint8_t)bl; e->sym = (uint8_t)sym;
            code += inc;
        }
}
static int decode(bits_t *b, const table_t *t, uint32_t *out) {
    for (int i = 0; i < t->n; i++) {
        const huff_t *e = &t->e[i];
        if ((b->buf & e->mask) == e->code) {
            getbits(b, e->len);
            if (e->sym < 2) { *out = e->sym; return 0; }
            *out = getbits(b, e->sym - 1) | (1u << (e->sym - 1));
            return 0;
        }
    }
    return -1;
}

int rnc_unpack(const uint8_t *s, size_t n, uint8_t *dst) {
    size_t usize = rnc_unpacked_size(s, n);
    if (!usize) return -1;
    if (s[3] != 1) return -2;
    size_t psize = be32(s + 8);
    if (18 + psize > n) return -4;
    if (rnc_crc16(s + 18, psize) != (uint16_t)(s[14] << 8 | s[15])) return -3;
    uint8_t *in = calloc(1, psize + 16);           /* padded: the bit reader looks ahead */
    if (!in) return -4;
    memcpy(in, s + 18, psize);
    const uint8_t *inend = in + psize + 8;
    bits_t b = { in, (uint32_t)(in[1] << 8 | in[0]), 0 };
    getbits(&b, 2);
    size_t o = 0; int err = 0;
    while (o < usize && !err) {
        table_t raw, dist, len;
        read_table(&b, &raw); read_table(&b, &dist); read_table(&b, &len);
        uint32_t sub = getbits(&b, 16);
        for (uint32_t i = 0; i < sub && !err; i++) {
            uint32_t cnt, off;
            if (decode(&b, &raw, &cnt)) { err = 1; break; }
            if (cnt) {
                if (o + cnt > usize || b.p + cnt > inend) { err = 1; break; }
                memcpy(dst + o, b.p, cnt); o += cnt; b.p += cnt; realign(&b);
            }
            if (i + 1 < sub) {
                if (decode(&b, &dist, &off) || decode(&b, &len, &cnt)) { err = 1; break; }
                off += 1; cnt += 2;
                if (off > o || o + cnt > usize) { err = 1; break; }
                for (uint32_t k = 0; k < cnt; k++, o++) dst[o] = dst[o - off];
            }
        }
        if (b.p > inend) err = 1;
    }
    free(in);
    if (err) return -4;
    if (rnc_crc16(dst, usize) != (uint16_t)(s[12] << 8 | s[13])) return -5;
    return 0;
}

const char *rnc_error(int c) {
    switch (c) { case 0: return "ok"; case -1: return "not RNC data"; case -2: return "unsupported RNC method";
    case -3: return "packed CRC mismatch"; case -4: return "corrupt packed data"; case -5: return "unpacked CRC mismatch"; }
    return "unknown";
}
