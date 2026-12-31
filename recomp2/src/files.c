#include "files.h"
#include "rnc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#ifdef _WIN32
#include <io.h>
#include <stdint.h>
#define access _access
#define F_OK 0
#else
#include <dirent.h>
#include <unistd.h>
#endif

static char g_data[1024], g_dirs[2][1024];           /* the folder in use; A1200, A500 */

static int is_abs(const char *p) {
#ifdef _WIN32
    return (p[0] && p[1] == ':') || p[0] == '\\' || p[0] == '/';
#else
    return p[0] == '/';
#endif
}

static void join(char *out, size_t n, const char *a, const char *b) {
    size_t la = strlen(a);
    int sep = la && (a[la - 1] == '/' || a[la - 1] == '\\');
    snprintf(out, n, "%s%s%s", a, sep || !la ? "" : "/", b);
}

int files_resolve_in(const char *dir, const char *name, char *out, size_t outlen) {
    const char *colon = strchr(name, ':');          /* strip Amiga volume, e.g. "cd0:" */
    if (colon) name = colon + 1;
    join(out, outlen, dir, name);
    if (access(out, F_OK) == 0) return 0;
#ifndef _WIN32
    DIR *d = opendir(dir);                            /* case-insensitive match */
    if (!d) return -1;
    struct dirent *e; int found = -1;
    while ((e = readdir(d))) {
        const char *x = e->d_name, *y = name;
        while (*x && *y && tolower((unsigned char)*x) == tolower((unsigned char)*y)) x++, y++;
        if (!*x && !*y) { join(out, outlen, dir, e->d_name); found = 0; break; }
    }
    closedir(d);
    return found;
#else
    return -1;
#endif
}

int files_resolve(const char *name, char *out, size_t outlen) { return files_resolve_in(g_data, name, out, outlen); }

/* calls fn(path) for every immediate subfolder of dir until fn returns 1 */
static int for_each_subdir(const char *dir, int (*fn)(const char *, void *), void *ud) {
    char path[1024];
#ifdef _WIN32
    char pat[1024]; struct _finddata_t fd; intptr_t h;
    snprintf(pat, sizeof pat, "%s/*", dir);
    if ((h = _findfirst(pat, &fd)) == -1) return 0;
    do {
        if ((fd.attrib & _A_SUBDIR) && fd.name[0] != '.') {
            join(path, sizeof path, dir, fd.name);
            if (fn(path, ud)) { _findclose(h); return 1; }
        }
    } while (_findnext(h, &fd) == 0);
    _findclose(h);
#else
    DIR *d = opendir(dir); struct dirent *e;
    if (!d) return 0;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        join(path, sizeof path, dir, e->d_name);
        DIR *sub = opendir(path);
        if (!sub) continue;
        closedir(sub);
        if (fn(path, ud)) { closedir(d); return 1; }
    }
    closedir(d);
#endif
    return 0;
}

static int has_file(const char *dir, void *name) {
    char tmp[1024];
    if (files_resolve_in(dir, (const char *)name, tmp, sizeof tmp) == 0) { snprintf(g_data, sizeof g_data, "%.1000s", dir); return 1; }
    return 0;
}

int files_find_dir(const char *start, const char *file, char *out, size_t n) {
    char tmp[1024], cand[1100];
    const char *ups[] = { "", "..", "../.." };
    for (int u = 0; u < 3; u++) {
        join(cand, sizeof cand, start, ups[u]);
        if (files_resolve_in(cand, file, tmp, sizeof tmp) == 0) { snprintf(out, n, "%s", cand); return 0; }
    }
    return -1;
}

static int find_a1200(const char *setting, const char *base) {
    char cand[8][1024]; int n = 0, i;
    char tmp[1024];
    if (setting && *setting) {                        /* explicit folder from chaos2.ini */
        if (is_abs(setting)) snprintf(cand[n++], 1024, "%s", setting);
        else { if (base) join(cand[n++], 1024, base, setting); snprintf(cand[n++], 1024, "%s", setting); }
    }
    /* auto: next to the executable, then up to three folders above it (recomp/build -> game folder) */
    if (base) {
        const char *ups[] = { "", "..", "../..", "../../.." };
        for (int u = 0; u < 4; u++) join(cand[n++], 1024, base, ups[u]);
    }
    snprintf(cand[n++], 1024, ".");
    for (i = 0; i < n; i++) {
        snprintf(g_data, sizeof g_data, "%.1000s", cand[i]);
        if (files_resolve("seven.bin", tmp, sizeof tmp) == 0) return 0;
    }
    /* also accept the game files one folder further down (e.g. "chaos2_aga" next to the program) */
    for (i = 0; i < n; i++) {                         /* (chaos2_ocs has a seven.bin too) */
        char d[1100]; join(d, sizeof d, cand[i], "chaos2_aga");
        if (has_file(d, (void *)"seven.bin")) return 0;
    }
    for (i = 0; i < n; i++)
        if (for_each_subdir(cand[i], has_file, (void *)"seven.bin")) return 0;
    snprintf(g_data, sizeof g_data, "%.1000s", cand[0]);
    return -1;
}

int files_init(const char *setting, const char *base) {
    char d[1100], tmp[1200];
    int r = find_a1200(setting, base);
    snprintf(g_dirs[0], sizeof g_dirs[0], "%s", g_data);
    /* chaos2_ocs: beside chaos2_aga, or in it, or beside the program or up to three folders above it */
    const char *from[2] = { r ? NULL : g_data, base ? base : "." }, *const ups[] = { "..", "", "../..", "../../.." };
    for (int f = 0; f < 2 && !g_dirs[1][0]; f++) for (int u = 0; from[f] && u < 4; u++) {
        join(tmp, sizeof tmp, from[f], ups[u]); join(d, sizeof d, tmp, "chaos2_ocs");
        if (files_resolve_in(d, "seven.bin", tmp, sizeof tmp) == 0) { snprintf(g_dirs[1], sizeof g_dirs[1], "%.1000s", d); break; }
    }
    return r;
}
#ifdef COMBINED
int files_have_a500(void) { return g_dirs[1][0] != 0 && shell_has(HAS_CE2_A500); }      /* only what setup put in the program's folder */
#else
int files_have_a500(void) { return g_dirs[1][0] != 0; }
#endif
void files_use_a500(int on) { snprintf(g_data, sizeof g_data, "%s", g_dirs[on && g_dirs[1][0]]); }

const char *files_data_dir(void) { return g_data; }

uint8_t *files_load(const char *name, size_t *size) {
    char path[1024];
    if (files_resolve(name, path, sizeof path)) return NULL;
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc(n > 0 ? (size_t)n : 1);
    if (buf && fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); buf = NULL; }
    fclose(f);
    if (buf && size) *size = (size_t)n;
    return buf;
}

uint8_t *files_load_unpacked(const char *name, size_t *size) {
    size_t n; uint8_t *raw = files_load(name, &n);
    if (!raw) return NULL;
    size_t u = rnc_unpacked_size(raw, n);
    if (!u) { if (size) *size = n; return raw; }
    uint8_t *out = malloc(u);
    if (!out || rnc_unpack(raw, n, out)) { free(out); free(raw); return NULL; }
    free(raw);
    if (size) *size = u;
    return out;
}
