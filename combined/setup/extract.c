#include "extract.h"
#include "rnc.h"
#include "lzhuf.h"
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <vorbis/vorbisenc.h>
#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#include <sys/stat.h>
#else
#include <sys/stat.h>
#endif
typedef uint8_t u8; typedef uint32_t u32;

/* ---- files ---- */
#ifdef _WIN32
static wchar_t *wide(const char *s, wchar_t *b, int n) { MultiByteToWideChar(CP_UTF8, 0, s, -1, b, n); b[n - 1] = 0; return b; }
FILE *x_open(const char *p, const char *mode) { wchar_t a[2048], m[8]; return _wfopen(wide(p, a, 2048), wide(mode, m, 8)); }
int x_mkdir(const char *p) { wchar_t a[2048]; return _wmkdir(wide(p, a, 2048)) && errno != EEXIST ? -1 : 0; }
int x_exists(const char *p) { wchar_t a[2048]; return GetFileAttributesW(wide(p, a, 2048)) != INVALID_FILE_ATTRIBUTES; }
#define seek64 _fseeki64
#define tell64 _ftelli64
#else
FILE *x_open(const char *p, const char *mode) { return fopen(p, mode); }
int x_mkdir(const char *p) { return mkdir(p, 0777) && errno != EEXIST ? -1 : 0; }
int x_exists(const char *p) { struct stat s; return stat(p, &s) == 0; }
#define seek64 fseeko
#define tell64 ftello
#endif
static int fail(char *err, size_t n, const char *fmt, ...) { va_list v; va_start(v, fmt); vsnprintf(err, n, fmt, v); va_end(v); return -1; }
#define FAIL(...) fail(j->err, sizeof j->err, __VA_ARGS__)
#define STOPPED(j) ((j)->stop && *(j)->stop)
static const char *leaf(const char *p) { const char *l = p; for (; *p; p++) if (*p == '/' || *p == '\\') l = p + 1; return l; }
static long long size_of(FILE *f) { seek64(f, 0, SEEK_END); long long n = tell64(f); seek64(f, 0, SEEK_SET); return n; }
static u8 *load(const char *path, size_t max, size_t *n) {
    FILE *f = x_open(path, "rb"); if (!f) return NULL;
    long long s = size_of(f); u8 *b = s >= 0 && s <= (long long)max ? malloc((size_t)s + 16) : NULL;
    if (b && fread(b, 1, (size_t)s, f) != (size_t)s) { free(b); b = NULL; }
    fclose(f);
    if (b) { memset(b + s, 0, 16); *n = (size_t)s; }
    return b;
}
static int save(const char *dir, const char *name, const u8 *b, size_t n, Job *j) {
    char p[2048]; snprintf(p, sizeof p, "%s%s%s", dir, *dir ? "/" : "", name);
    FILE *f = x_open(p, "wb"); if (!f) return FAIL("Can't write %s", p);
    size_t w = fwrite(b, 1, n, f); if (fclose(f) || w != n) return FAIL("Can't write %s (is the disk full?)", p);
    return 0;
}
int copy_file(const char *from, const char *to, Job *j) {
    size_t n; u8 *b = load(from, 64u << 20, &n); if (!b) return FAIL("Can't read %s", from);
    int r = save("", to, b, n, j); free(b); return r;
}
static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static u32 be16(const u8 *p) { return (u32)p[0] << 8 | p[1]; }
static u32 le32(const u8 *p) { return (u32)p[3] << 24 | (u32)p[2] << 16 | (u32)p[1] << 8 | p[0]; }

/* ---- RNC ProPack, both methods ---- */
typedef struct { const u8 *p, *e; u32 bb; int bc, bad; } R2;
static u32 byte2(R2 *r) { if (r->p >= r->e) { r->bad = 1; return 0; } return *r->p++; }
static u32 bits2(R2 *r, int n) { u32 v = 0; while (n--) { if (!r->bc) { r->bb = byte2(r); r->bc = 8; } v = v << 1 | (r->bb >> 7 & 1); r->bb = r->bb << 1 & 255; r->bc--; } return v; }
static u32 offset2(R2 *r) {
    u32 o = 0;
    if (bits2(r, 1)) {
        o = bits2(r, 1);
        if (bits2(r, 1)) { o = (o << 1 | bits2(r, 1)) | 4; if (!bits2(r, 1)) o = o << 1 | bits2(r, 1); }
        else if (!o) o = bits2(r, 1) + 2;
    }
    return (o << 8 | byte2(r)) + 1;
}
static int rnc2(const u8 *s, size_t psize, u8 *out, size_t usize) {
    R2 r = { s, s + psize, 0, 0, 0 }; size_t o = 0; bits2(&r, 2);
    while (o < usize && !r.bad) for (;;) {
        u32 cnt, off;
        if (r.bad) break;
        if (!bits2(&r, 1)) { if (o >= usize) return -1; out[o++] = (u8)byte2(&r); continue; }
        if (bits2(&r, 1)) {
            if (bits2(&r, 1)) {
                if (bits2(&r, 1)) { cnt = byte2(&r) + 8; if (cnt == 8) { bits2(&r, 1); break; } } else cnt = 3;
                off = offset2(&r);
            } else { cnt = 2; off = byte2(&r) + 1; }
        } else {
            cnt = bits2(&r, 1) + 4;
            if (bits2(&r, 1)) cnt = ((cnt - 1) << 1) + bits2(&r, 1);
            if (cnt == 9) { for (u32 n = (bits2(&r, 4) << 2) + 12; n--; ) { if (o >= usize) return -1; out[o++] = (u8)byte2(&r); } continue; }
            off = offset2(&r);
        }
        if (off > o || o + cnt > usize) return -1;
        while (cnt--) { out[o] = out[o - off]; o++; }
    }
    return r.bad ? -1 : 0;
}
static size_t packed_size(const u8 *p, size_t n) { return n >= 18 && !memcmp(p, "RNC", 3) && (p[3] == 1 || p[3] == 2) ? 18 + (size_t)be32(p + 8) : 0; }
/* unpacked data (malloc), NULL if damaged */
static u8 *unpack(const u8 *p, size_t n, size_t *un) {
    size_t ps = packed_size(p, n), us = be32(p + 4);
    if (!ps || ps > n || us > (16u << 20)) return NULL;
    u8 *o = malloc(us + 16); if (!o) return NULL;
    int bad = p[3] == 1 ? rnc_unpack(p, ps, o) != 0
            : rnc_crc16(p + 18, ps - 18) != be16(p + 14) || rnc2(p + 18, ps - 18, o, us) || rnc_crc16(o, us) != be16(p + 12);
    if (bad) { free(o); return NULL; }
    *un = us; return o;
}

/* ---- floppies: an IPF (SPS / CAPS) or ADF image -> 1760 sectors ---- */
#define SECTORS 1760
typedef struct { u8 data[SECTORS * 512], good[SECTORS]; } Floppy;
typedef struct { u8 *b; size_t n, cap; int prev; } Bits;            /* one byte per MFM bit */
static void bit(Bits *t, int v) { if (t->n < t->cap) t->b[t->n++] = (u8)v; }
static void mfm(Bits *t, int byte) { for (int i = 7; i >= 0; i--) { int v = byte >> i & 1; bit(t, !t->prev && !v); bit(t, v); t->prev = v; } }
static u32 word32(const u8 *b, size_t n, size_t at) { u32 v = 0; for (int i = 0; i < 32; i++) v = v << 1 | b[(at + (size_t)i) % n]; return v; }
#define ODD_EVEN(o, e) (((o) & 0x55555555u) << 1 | ((e) & 0x55555555u))
static void decode_track(const Bits *t, int track, Floppy *f) {     /* AmigaDOS sectors */
    if (t->n < 1000) return;
    u32 w = 0;
    for (size_t i = 0; i < t->n + 32; i++) {
        w = w << 1 | t->b[i % t->n];
        if (i < 31 || w != 0x44894489) continue;
        size_t p = i + 1; u32 raw[270], hc = 0, dc = 0;
        for (int k = 0; k < 270; k++) raw[k] = word32(t->b, t->n, p + 32 * (size_t)k);
        u32 info = ODD_EVEN(raw[0], raw[1]); int sec = info >> 8 & 255;
        if (info >> 24 != 0xFF || (int)(info >> 16 & 255) != track || sec > 10) continue;
        for (int k = 0; k < 10; k++) hc ^= raw[k];
        for (int k = 14; k < 270; k++) dc ^= raw[k];
        if ((hc & 0x55555555) != ODD_EVEN(raw[10], raw[11]) || (dc & 0x55555555) != ODD_EVEN(raw[12], raw[13])) continue;
        int s = track * 11 + sec;
        for (int k = 0; k < 128; k++) { u32 v = ODD_EVEN(raw[14 + k], raw[142 + k]); u8 *q = f->data + s * 512 + k * 4; q[0] = (u8)(v >> 24); q[1] = (u8)(v >> 16); q[2] = (u8)(v >> 8); q[3] = (u8)v; }
        f->good[s] = 1;
    }
}
static int ipf(const u8 *d, size_t n, Floppy *f) {
    typedef struct { u32 key, off, len; } Data; Data *data = calloc(400, sizeof *data); int nd = 0;
    Bits t = { malloc(1 << 19), 0, 1 << 19, 0 }; if (!data || !t.b) { free(data); free(t.b); return -1; }
    for (int pass = 0; pass < 2; pass++) for (size_t p = 0; p + 12 <= n; ) {
        u32 ln = be32(d + p + 4); if (ln < 12 || p + ln > n) break;
        if (!memcmp(d + p, "DATA", 4)) {
            if (p + 28 > n) break;
            u32 len = be32(d + p + 12); if (p + ln + len > n) break;
            if (!pass && nd < 400) { data[nd].key = be32(d + p + 24); data[nd].off = (u32)p + 28; data[nd++].len = len; }
            p += ln + len; continue;
        }
        if (pass && !memcmp(d + p, "IMGE", 4) && ln >= 80) {
            const u8 *q = d + p + 12; u32 cyl = be32(q), head = be32(q + 4), blocks = be32(q + 40), enc = be32(q + 44), key = be32(q + 52);
            const u8 *x = NULL; u32 xn = 0; for (int i = 0; i < nd; i++) if (data[i].key == key) { x = d + data[i].off; xn = data[i].len; }
            t.n = 0; t.prev = 0;
            for (u32 b = 0; x && b < blocks && 32 * (b + 1) <= xn; b++) {
                const u8 *h = x + 32 * b; u32 gap = be32(h + 4), fl = be32(h + 20), gv = be32(h + 24), o = be32(h + 28);
                int inbits = enc != 1 && (fl & 2);
                while (o < xn) {
                    int hd = x[o++], ty = hd & 31, sw = hd >> 5; u32 cnt = 0;
                    if (!hd) break;
                    while (sw-- && o < xn) cnt = cnt << 8 | x[o++];
                    u32 nb = inbits ? cnt : cnt * 8, by = (nb + 7) / 8;
                    if (ty != 5 && (by > xn || o + by > xn)) break;
                    if (ty == 1 || ty == 4) { for (u32 i = 0; i < nb; i++) { t.prev = x[o + (i >> 3)] >> (7 - (i & 7)) & 1; bit(&t, t.prev); } o += by; }
                    else if (ty == 2) { for (u32 i = 0; i < nb / 8; i++) mfm(&t, x[o + i]); o += by; }
                    else if (ty == 3) { size_t keep = t.n; for (u32 i = 0; i < (nb / 8 ? nb / 8 : 1); i++) mfm(&t, x[o + i]); t.n = keep; o += by; }
                    else if (ty == 5) for (u32 i = 0; i < nb * (inbits ? 1 : 2); i++) bit(&t, 0);
                }
                size_t end = t.n + gap; while (t.n < end && t.n < t.cap) mfm(&t, (int)(gv & 255));
                if (t.n > end) t.n = end;
            }
            if (cyl < 80 && head < 2) decode_track(&t, (int)(cyl * 2 + head), f);
        }
        p += ln;
    }
    free(t.b); free(data); return 0;
}
static Floppy *floppy(const char *path) {
    size_t n; u8 *b = load(path, 4u << 20, &n); if (!b) return NULL;
    Floppy *f = calloc(1, sizeof *f);
    if (f && n >= 12 && !memcmp(b, "CAPS", 4)) ipf(b, n, f);
    else if (f && n == sizeof f->data) { memcpy(f->data, b, n); memset(f->good, 1, sizeof f->good); }
    else { free(f); f = NULL; }
    free(b); return f;
}
#define CE1_DIR (22 * 512)                                          /* Chaos Engine 1: sector 22, see tools/extract_chaos.py in recomp */
#define CE2_DIR 0x3000                                              /* Chaos Engine 2: sector 24 */
static int disk_kind(const Floppy *f) {
    const u8 *d = f->data;
    if (!memcmp(d + CE1_DIR, "chaos1", 6)) return SRC_CE1_DISK1;
    if (!memcmp(d + CE1_DIR, "chaos2", 6)) return SRC_CE1_DISK2;
    if (!memcmp(d + CE2_DIR + 12, "SJC>", 4)) {
        u32 count = be16(d + CE2_DIR + 8), k = be16(d + CE2_DIR + 10) - '1'; static const u8 aga[3] = { 27, 111, 110 }, ocs[3] = { 84, 122, 121 };
        if (k < 3) { if (count == aga[k]) return SRC_AGA_DISK1 + (int)k; if (count == ocs[k]) return SRC_OCS_DISK1 + (int)k; }
    }
    return SRC_NONE;
}

/* the length of a program that is stored unpacked (the rest of its last sector isn't part of it) */
static size_t hunk_len(const u8 *b, size_t n) {
    if (n < 20 || be32(b) != 0x3F3) return n;
    u32 hunks = be32(b + 8), seen = 0; size_t o = 20 + 4 * (size_t)hunks;
    while (seen < hunks && o + 8 <= n) {
        u32 t = be32(b + o) & 0x3FFFFFFF; o += 4;
        if (t == 0x3E9 || t == 0x3EA) o += 4 + 4 * (size_t)be32(b + o);
        else if (t == 0x3EB) o += 4;
        else if (t == 0x3EC) for (;;) { if (o + 4 > n) return n; u32 c = be32(b + o); o += 4; if (!c) break; o += 4 + 4 * (size_t)c; }
        else if (t == 0x3F2) seen++;
        else return n;
    }
    return o <= n ? o : n;
}
static int range_good(const Floppy *f, size_t off, size_t n) { for (size_t s = off / 512; s * 512 < off + n; s++) if (s >= SECTORS || !f->good[s]) return 0; return 1; }

int extract_ce1_disks(const char *const paths[2], const char *out, Job *j) {
    char sub[2048]; if (x_mkdir(out)) return FAIL("Can't make the folder %s", out);
    for (int k = 0; k < 2; k++) {
        Floppy *f = floppy(paths[k]); if (!f) return FAIL("Can't read %s", paths[k]);
        if (disk_kind(f) != SRC_CE1_DISK1 + k) { free(f); return FAIL("%s isn't disk %d of The Chaos Engine", leaf(paths[k]), k + 1); }
        const u8 *e = f->data + CE1_DIR + 18, *nm = e; int count = 0, r = 0;
        while (be32(nm)) { nm += 4; count++; }
        nm += 4;
        for (int i = 0; i < count && !r; i++, e += 4) {
            int l = *nm; char name[64]; snprintf(name, sizeof name, "%.*s", l > 1 ? l - 1 : 0, (const char *)nm + 1); nm += 1 + l;
            size_t off = (size_t)be16(e) * 512, n = (size_t)be16(e + 2) * 512, un = 0;
            if (off + n > sizeof f->data || !range_good(f, off, n) || strpbrk(name, "/\\:")) { r = FAIL("%s has damaged sectors (%s)", leaf(paths[k]), name); break; }
            const u8 *p = f->data + off; u8 *u = packed_size(p, n) ? unpack(p, n, &un) : NULL;
            if (packed_size(p, n) && !u) { r = FAIL("%s is damaged (%s)", leaf(paths[k]), name); break; }
            r = save(out, name, u ? u : p, u ? un : hunk_len(p, n), j);
            if (!r && !strncmp(name, "sngarc", 6)) {                /* an archive: offsets, then packed members */
                const u8 *ar = u ? u : p; size_t an = u ? un : n;
                snprintf(sub, sizeof sub, "%s/%.*s", out, (int)strcspn(name, "."), name); x_mkdir(sub);
                u32 members = be32(ar) / 4;
                for (u32 m = 0; m < members && m < 100 && !r; m++) {
                    size_t o = be32(ar + 4 * m), end = m + 1 < members ? be32(ar + 4 * m + 4) : an, mn = 0; char mname[16]; snprintf(mname, sizeof mname, "%02u.bin", (unsigned)m);
                    if (o >= an || end > an || end < o) { r = FAIL("%s is damaged (%s)", leaf(paths[k]), name); break; }
                    u8 *mu = packed_size(ar + o, an - o) ? unpack(ar + o, an - o, &mn) : NULL;
                    r = save(sub, mname, mu ? mu : ar + o, mu ? mn : end - o, j); free(mu);
                }
            }
            free(u); j->done = (k + (double)(i + 1) / count) / 2;
            if (STOPPED(j)) r = FAIL("Stopped");
        }
        free(f); if (r) return r;
    }
    return 0;
}

int extract_ce2_disks(const char *const paths[3], const char *out, Job *j) {
    char packed[2048]; snprintf(packed, sizeof packed, "%s/packed", out);
    if (x_mkdir(out) || x_mkdir(packed)) return FAIL("Can't make the folder %s", out);
    int first = 0;
    for (int k = 0; k < 3; k++) {
        Floppy *f = floppy(paths[k]); if (!f) return FAIL("Can't read %s", paths[k]);
        int kind = disk_kind(f), r = 0; if (!k) first = kind;
        if ((first != SRC_AGA_DISK1 && first != SRC_OCS_DISK1) || kind != first + k) { free(f); return FAIL("%s isn't disk %d of this version of The Chaos Engine 2", leaf(paths[k]), k + 1); }
        const u8 *d = f->data + CE2_DIR; int count = (int)be16(d + 8);
        for (int i = 0; i < count && !r; i++) {
            const u8 *e = d + 16 + 32 * i; size_t off = CE2_DIR + (size_t)be32(e), n = be32(e + 4), un = 0; char name[25]; memcpy(name, e + 8, 24); name[24] = 0;
            for (char *c = name; *c; c++) if (*c >= 'A' && *c <= 'Z') *c += 32;
            if (off + n > sizeof f->data || !range_good(f, off, n) || strpbrk(name, "/\\:")) { r = FAIL("%s has damaged sectors (%s)", leaf(paths[k]), name); break; }
            const u8 *p = f->data + off; u8 *u = packed_size(p, n) ? unpack(p, n, &un) : NULL;
            if (packed_size(p, n) && !u) { r = FAIL("%s is damaged (%s)", leaf(paths[k]), name); break; }
            r = save(out, name, u ? u : p, u ? un : n, j);
            if (!r && u) r = save(packed, name, p, n, j);
            free(u); j->done = (k + (double)(i + 1) / count) / 3;
            if (STOPPED(j)) r = FAIL("Stopped");
        }
        free(f); if (r) return r;
    }
    return 0;
}

/* ---- the CD ---- */
static int same_ci(const char *a, const char *b) { for (; *a && *b; a++, b++) if ((*a | 32) != (*b | 32)) return 0; return !*a && !*b; }
static const char *ext(const char *p) { const char *l = leaf(p), *d = strrchr(l, '.'); return d ? d + 1 : ""; }
static int data_sector(FILE *f, const Track *t, u32 n, u8 *b) {
    long long at = t->start + (long long)n * t->sector;
    return at + t->sector <= t->end && !seek64(f, at + (t->sector == 2352 ? 16 : t->sector == 2336 ? 8 : 0), SEEK_SET) && fread(b, 1, 2048, f) == 2048 ? 0 : -1;
}
static int is_iso(FILE *f, const Track *t) { u8 b[2048]; return !data_sector(f, t, 16, b) && !memcmp(b + 1, "CD001", 5); }

int disc_open(const char *path, Disc *d, char *err, size_t errn) {
    d->n = 0;
    if (!same_ci(ext(path), "cue")) {                               /* one image: is there a cue sheet for it? */
        FILE *f = x_open(path, "rb"); if (!f) return fail(err, errn, "Can't read %s", path);
        Track *t = &d->t[0]; memset(t, 0, sizeof *t); t->number = 1; snprintf(t->file, sizeof t->file, "%s", path); t->end = size_of(f);
        static const int sizes[] = { 2352, 2048, 2336 }; int ok = 0;
        for (int i = 0; i < 3 && !ok; i++) { t->sector = sizes[i]; ok = is_iso(f, t); }
        fclose(f); if (!ok) return fail(err, errn, "%s isn't a CD image", leaf(path));
        d->n = 1; return 0;
    }
    FILE *f = x_open(path, "rb"); if (!f) return fail(err, errn, "Can't read %s", path);
    char l[2048], file[1024] = ""; Track *t = NULL; long long first[100];
    while (fgets(l, sizeof l, f)) {
        char *s = l; while (*s == ' ' || *s == '\t' || (unsigned char)*s == 0xEF || (unsigned char)*s == 0xBB || (unsigned char)*s == 0xBF) s++;
        int n, m, sec, fr, ix; char ty[32];
        if (!strncmp(s, "FILE", 4)) {
            char *a = strchr(s, '"'), *b = a ? strrchr(s, '"') : NULL;
            if (!a || b == a) { a = s + 4; while (*a == ' ') a++; b = a + strcspn(a, " \t\r\n"); } else a++;
            char one[900]; snprintf(one, sizeof one, "%.*s", (int)(b - a), a);
            snprintf(file, sizeof file, "%.*s%s", (int)(leaf(path) - path), path, leaf(one));
        } else if (sscanf(s, "TRACK %d %31s", &n, ty) == 2 && d->n < 99) {
            t = &d->t[d->n]; memset(t, 0, sizeof *t); first[d->n++] = -1; t->number = n; t->audio = !strcmp(ty, "AUDIO"); snprintf(t->file, sizeof t->file, "%s", file);
            t->sector = strstr(ty, "/2048") ? 2048 : strstr(ty, "/2336") ? 2336 : 2352; t->start = -1;
        } else if (t && sscanf(s, "INDEX %d %d:%d:%d", &ix, &m, &sec, &fr) == 4) {
            long long at = ((long long)(m * 60 + sec) * 75 + fr) * t->sector;
            if (first[d->n - 1] < 0) first[d->n - 1] = at;
            if (ix == 1) t->start = at;
        }
    }
    fclose(f);
    for (int i = d->n - 1; i >= 0; i--) {                           /* each ends where the next one in its file begins */
        t = &d->t[i];
        if (i + 1 < d->n && !strcmp(t->file, d->t[i + 1].file)) t->end = first[i + 1];
        else {
            FILE *g = x_open(t->file, "rb"); if (!g) return fail(err, errn, "%s belongs to the CD image, but isn't there", leaf(t->file));
            t->end = size_of(g); fclose(g);
        }
        if (t->start < 0) t->start = 0;
    }
    if (!d->n || d->t[0].audio) return fail(err, errn, "%s doesn't describe a game CD", leaf(path));
    f = x_open(d->t[0].file, "rb"); int ok = f && is_iso(f, &d->t[0]); if (f) fclose(f);
    return ok ? 0 : fail(err, errn, "%s isn't a CD image", leaf(d->t[0].file));
}
int disc_audio_tracks(const Disc *d) { int n = 0; for (int i = 0; i < d->n; i++) n += d->t[i].audio; return n; }

typedef struct { char name[64]; u32 at, n; int dir; } Entry;
static int read_root(FILE *f, const Track *t, Entry *e, int max) {
    u8 b[2048]; if (data_sector(f, t, 16, b)) return -1;
    u32 at = le32(b + 158), n = le32(b + 166); int c = 0;
    if (n > (1u << 20)) return -1;
    for (u32 s = 0; s * 2048 < n; s++) {
        if (data_sector(f, t, at + s, b)) return -1;
        for (u32 p = 0; p + 33 < 2048 && b[p] && c < max; p += b[p]) {
            int l = b[p + 32]; if (p + 33 + (u32)l > 2048) break;
            if (l == 1 && b[p + 33] < 2) continue;
            Entry *x = &e[c++]; snprintf(x->name, sizeof x->name, "%.*s", l, (const char *)b + p + 33); x->name[strcspn(x->name, ";")] = 0;
            x->at = le32(b + p + 2); x->n = le32(b + p + 10); x->dir = b[p + 25] & 2;
        }
    }
    return c;
}
static int is_game_cd(const Disc *d) {
    FILE *f = x_open(d->t[0].file, "rb"); if (!f) return 0;
    Entry *e = malloc(500 * sizeof *e); int n = e ? read_root(f, &d->t[0], e, 500) : 0, got = 0;
    for (int i = 0; i < n; i++) if (same_ci(e[i].name, "ACHAOS") && e[i].n == 92800) got++; else if (same_ci(e[i].name, "SNGARC.BIN")) got++;
    free(e); fclose(f); return got == 2;
}
int extract_cd(const char *path, const char *out, Job *j) {
    Disc *d = malloc(sizeof *d); Entry *e = malloc(500 * sizeof *e); int r = -1; FILE *f = NULL;
    if (!d || !e) FAIL("Out of memory");
    else if (disc_open(path, d, j->err, sizeof j->err)) { }
    else if (!is_game_cd(d)) FAIL("%s isn't the CD32 version of The Chaos Engine", leaf(path));
    else if (x_mkdir(out)) FAIL("Can't make the folder %s", out);
    else if (!(f = x_open(d->t[0].file, "rb"))) FAIL("Can't read %s", d->t[0].file);
    else {
        int n = read_root(f, &d->t[0], e, 500); r = 0;
        for (int i = 0; i < n && !r; i++) {
            if (e[i].dir || strpbrk(e[i].name, "/\\:") || e[i].n > (32u << 20)) continue;
            u8 *b = malloc(e[i].n + 4096);
            for (u32 s = 0; b && s * 2048 < e[i].n && !r; s++) if (data_sector(f, &d->t[0], e[i].at + s, b + s * 2048)) r = FAIL("%s is cut short (%s)", leaf(d->t[0].file), e[i].name);
            if (!b) r = FAIL("Out of memory");
            if (!r) r = save(out, e[i].name, b, e[i].n, j);
            free(b); j->done = (double)(i + 1) / n;
            if (STOPPED(j)) r = FAIL("Stopped");
        }
    }
    if (f) fclose(f);
    free(d); free(e); return r;
}
int extract_music_track(const Disc *d, int number, const char *file, Job *j) {
    const Track *t = NULL; for (int i = 0; i < d->n; i++) if (d->t[i].number == number && d->t[i].audio) t = &d->t[i];
    if (!t) return FAIL("The CD image has no track %d", number);
    char part[2048]; snprintf(part, sizeof part, "%s.part", file);  /* a file with the right name is a whole one */
    FILE *in = x_open(t->file, "rb"), *o = in ? x_open(part, "wb") : NULL;
    if (!o) { if (in) fclose(in); return FAIL("Can't %s", in ? "write the music files" : "read the CD image"); }
    vorbis_info vi; vorbis_comment vc; vorbis_dsp_state v; vorbis_block vb; ogg_stream_state os; ogg_page og; ogg_packet op, h1, h2; int r = 0;
    vorbis_info_init(&vi);
    if (vorbis_encode_init(&vi, 2, 44100, -1, 256000, -1)) { vorbis_info_clear(&vi); fclose(in); fclose(o); return FAIL("The music encoder didn't start"); }
    vorbis_comment_init(&vc); vorbis_comment_add_tag(&vc, "ENCODER", "ChaosEngine Setup");
    vorbis_analysis_init(&v, &vi); vorbis_block_init(&v, &vb); ogg_stream_init(&os, number);
    vorbis_analysis_headerout(&v, &vc, &op, &h1, &h2); ogg_stream_packetin(&os, &op); ogg_stream_packetin(&os, &h1); ogg_stream_packetin(&os, &h2);
    #define PAGE() (fwrite(og.header, 1, (size_t)og.header_len, o) != (size_t)og.header_len || fwrite(og.body, 1, (size_t)og.body_len, o) != (size_t)og.body_len)
    while (ogg_stream_flush(&os, &og)) r |= PAGE();
    seek64(in, t->start, SEEK_SET); long long left = t->end - t->start, all = left; static const int CHUNK = 4096; u8 b[4096 * 4];
    for (int end = 0; !end && !r; ) {
        size_t want = left < CHUNK * 4 ? (size_t)left : (size_t)CHUNK * 4, n = want ? fread(b, 1, want, in) / 4 : 0;
        if (want >= 4 && !n) { r = 2; break; }
        left -= (long long)n * 4;
        if (n) {
            float **pcm = vorbis_analysis_buffer(&v, (int)n);
            for (size_t i = 0; i < n; i++) { pcm[0][i] = (int16_t)(b[4 * i] | b[4 * i + 1] << 8) / 32768.f; pcm[1][i] = (int16_t)(b[4 * i + 2] | b[4 * i + 3] << 8) / 32768.f; }
        }
        vorbis_analysis_wrote(&v, (int)n);
        while (vorbis_analysis_blockout(&v, &vb) == 1) {
            vorbis_analysis(&vb, NULL); vorbis_bitrate_addblock(&vb);
            while (vorbis_bitrate_flushpacket(&v, &op)) { ogg_stream_packetin(&os, &op); while (ogg_stream_pageout(&os, &og)) r |= PAGE(); }
        }
        if (!n) { while (ogg_stream_flush(&os, &og)) r |= PAGE(); end = 1; }
        j->done = all ? 1 - (double)left / (double)all : 1;
        if (STOPPED(j)) r = 3;
    }
    ogg_stream_clear(&os); vorbis_block_clear(&vb); vorbis_dsp_clear(&v); vorbis_comment_clear(&vc); vorbis_info_clear(&vi);
    fclose(in); if (fclose(o)) r = r ? r : 1;
    if (r) return FAIL(r == 3 ? "Stopped" : r == 2 ? "The CD image is cut short" : "Can't write the music files (is the disk full?)");
#ifdef _WIN32
    wchar_t a[2048], c[2048]; if (!MoveFileExW(wide(part, a, 2048), wide(file, c, 2048), MOVEFILE_REPLACE_EXISTING)) return FAIL("Can't write %s", file);
#else
    if (rename(part, file)) return FAIL("Can't write %s", file);
#endif
    return 0;
}

/* ---- the DOS version ---- */
static u8 *dat_member(const u8 *dat, size_t n, const char *want, size_t *un) {
    size_t dir = n >= 4 ? le32(dat) : 0, p = 4; if (dir > n || dir < 4) return NULL;
    while (p < dir) {
        size_t len = dat[p]; if (p + 1 + len + 8 > dir) return NULL;
        char name[64]; snprintf(name, sizeof name, "%.*s", (int)(len < 63 ? len : 63), (const char *)dat + p + 1);
        size_t off = le32(dat + p + 1 + len), sz = le32(dat + p + 5 + len); p += 1 + len + 8;
        if (!same_ci(name, want)) continue;
        if (off > n || sz > n - off) return NULL;
        u8 *raw = NULL; long l = lzhuf_decode(dat + off, sz, &raw); if (l < 0) { free(raw); return NULL; }
        *un = (size_t)l; return raw;
    }
    return NULL;
}
int extract_dos(const char *path, const char *out, Job *j) {
    size_t n, un = 0; u8 *b = load(path, 16u << 20, &n), *g = b ? dat_member(b, n, "STATUS.GFX", &un) : NULL;
    int r = !g || un != 15488 ? FAIL("%s doesn't have the DOS version's status graphics", leaf(path)) : save("", out, g, un, j);
    free(b); free(g); return r;
}

/* ---- what is it? ---- */
int identify(const char *path, char *err, size_t errn) {
    if (errn) err[0] = 0;
    FILE *f = x_open(path, "rb"); if (!f) { fail(err, errn, "Can't read %s", path); return SRC_NONE; }
    u8 h[16] = { 0 }; size_t got = fread(h, 1, 16, f); long long n = size_of(f); fclose(f);
    if (same_ci(ext(path), "cue") || n > (4 << 20)) {
        Disc *d = malloc(sizeof *d); int k = SRC_NONE;
        if (d && !disc_open(path, d, err, errn)) { if (is_game_cd(d)) k = SRC_CD; else fail(err, errn, "%s isn't the CD32 version of The Chaos Engine", leaf(path)); }
        free(d); return k;
    }
    if (got >= 12 && (!memcmp(h, "CAPS", 4) || n == SECTORS * 512)) {
        Floppy *fl = floppy(path); int k = fl ? disk_kind(fl) : SRC_NONE; free(fl);
        if (!k) fail(err, errn, "%s isn't one of the disks this program knows", leaf(path));
        return k;
    }
    if (n > 500000 && n < 2000000 && got >= 4 && le32(h) < 20000) { size_t m, un = 0; u8 *b = load(path, 4u << 20, &m), *g = b ? dat_member(b, m, "STATUS.GFX", &un) : NULL; free(b); free(g); if (g && un == 15488) return SRC_DOS; }
    fail(err, errn, "%s isn't a file this program knows", leaf(path)); return SRC_NONE;
}
