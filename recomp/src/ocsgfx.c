/* graphics = ocs: the OCS/ECS floppy graphics and palettes instead of the CD32 ones.

   Files: the floppy's sprite and level-graphics files (extracted to chaos_ocs/) replace the
   CD32 ones when the game loads them. CD32 sprite files of types 4 and 8 hold 4-bit chunky
   pixels which the game turns planar after loading (routine $2A3E); the floppy files are
   planar (per line: left 16 pixels as 4 plane words, then the right 16), so those are
   converted back to chunky here. Other types are stored the same way on both versions.

   Palette: on the floppy version sprites and background share one 16-colour palette per
   world. The CD32 version gives every sprite type its own 16-colour set (bitplanes 4-7 pick
   the set), so during gameplay every set is drawn with the floppy palette instead. The world
   (and how far the screen is faded) is found by matching the background colours against
   the CD32 world palettes ($22FDC ...). Worlds whose floppy palette is not known yet use the
   CD32 background palette for the sprites. See docs/ocs-graphics.md. */
#include "ocsgfx.h"
#include "files.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

int g_ocs_graphics;
int g_ocs_intro;            /* graphics = ocs and the floppy files are there: play the floppy intro */
static char dir[1024];

/* sprite files and their type in the game's table at $17F7E (4 = 32x32, 8 = 32x48 chunky) */
static const struct { const char *name; int type; } sprites[] = {
    {"brigand.bin",4},{"mercenry.bin",4},{"gentlman.bin",4},{"navvie.bin",4},{"thug.bin",4},{"preacher.bin",4},
    {"rockman.bin",4},{"beetle.bin",3},{"compost.bin",4},{"frogger.bin",4},{"lizman.bin",4},{"thumper.bin",3},
    {"blob.bin",5},{"guard.bin",4},{"beast.bin",4},{"dhturret.bin",4},{"dustdevl.bin",4},{"sewer.bin",4},
    {"steamjet.bin",3},{"kangaroo.bin",4},{"fire_man.bin",3},{"hand.bin",4},{"stonewat.bin",4},{"cocoon.bin",4},
    {"spider.bin",3},{"lobber.bin",4},{"misslink.bin",4},{"slug.bin",3},{"mace.bin",4},{"emplacmt.bin",8},
    {"emplgun.bin",3},{"robot.bin",4},{"revdome.bin",3},{"gyro_big.bin",4},{"rat.bin",3},{"halftrak.bin",4},
    {"mechanic.bin",3},{"engyball.bin",4},{"thebaron.bin",4},{"barongun.bin",3},
    {"lev1bak.bin",0},{"lev2bak.bin",0},{"lev3bak.bin",0},{"lev4bak.bin",0},{"lev5bak.bin",0},{"lev6bak.bin",0},
};

/* CD32 world palettes (24-bit, in the program) and the floppy palettes for them (12-bit).
   Read from screenshots of the floppy version; the last three tables (the final levels)
   still use the CD32 background palette for sprites. */
#define NWORLD 8
static const unsigned cd32_world_tab[NWORLD] = { 0x22FDC, 0x232DE, 0x235E0, 0x238E2, 0x23BE4, 0x23EE6, 0x241E8, 0x244EA };
static int ocs_pal[NWORLD][16];
static int have_pal[NWORLD];
static unsigned char base[NWORLD][16][3];
static int have_base;

int ocsgfx_init(const char *ocs_dir) {
    snprintf(dir, sizeof dir, "%s", ocs_dir);
    /* read from screenshots of the floppy version (tiles and sprite frames matched pixel for
       pixel); the world of each CD32 table comes from the maps (header byte -> $B24) */
    static const int pals[5][16] = {
        { 0x000,0xDFD,0xDD5,0xE90,0x9BD,0x964,0x750,0x540,0x665,0x678,0x554,0x321,0x88A,0x586,0x364,0x243 },  /* world 1 ($22FDC) */
        { 0x000,0xDFD,0xDD5,0xE90,0x9BC,0xA70,0x850,0x540,0x765,0x878,0x654,0x321,0x998,0x686,0x465,0x243 },  /* world 2 ($232DE) */
        { 0x000,0xFFF,0xDD5,0xE90,0x9BD,0x965,0x753,0x543,0x666,0x679,0x555,0x322,0x88A,0x586,0x366,0x044 },  /* world 3 ($235E0) */
        { 0x000,0xFFF,0xDD5,0xE96,0xAAB,0x866,0x655,0x444,0x566,0x678,0x455,0x322,0x88A,0x586,0x465,0x433 },  /* world 4 ($238E2) */
        { 0x000,0xFFF,0xDD5,0xE96,0xAAB,0x866,0x655,0x444,0x566,0x678,0x455,0x322,0x88A,0x586,0x465,0x433 },  /* ($23BE4, same colours) */
    };
    for (int w = 0; w < 5; w++) { memcpy(ocs_pal[w], pals[w], sizeof pals[w]); have_pal[w] = 1; }
    char p[1200]; if (files_resolve_in(dir, "brigand.bin", p, sizeof p) != 0) return -1;
    g_ocs_graphics = 1;
    g_ocs_intro = files_resolve_in(dir, "title.mod", p, sizeof p) == 0 && files_resolve_in(dir, "sngarc2.bin", p, sizeof p) == 0;
    return 0;
}

const char *ocsgfx_dir(void) { return dir; }

void ocsgfx_set_world_palette(int world, const int *pal16) {
    if (world < 0 || world >= NWORLD) return;
    memcpy(ocs_pal[world], pal16, sizeof ocs_pal[world]); have_pal[world] = 1;
}

void ocsgfx_read_bases(const unsigned char *image, unsigned image_len) {
    for (int w = 0; w < NWORLD; w++) {
        unsigned a = cd32_world_tab[w] + 2;
        if (a + 48 > image_len) return;
        memcpy(base[w], image + a, 48);
    }
    have_base = 1;
}

static int type_of(const char *lname) {
    for (size_t i = 0; i < sizeof sprites / sizeof sprites[0]; i++) if (!strcmp(sprites[i].name, lname)) return sprites[i].type;
    return -1;
}

unsigned char *ocsgfx_load(const char *name, size_t *n) {
    if (!g_ocs_graphics) return NULL;
    const char *b = strrchr(name, ':'); b = b ? b + 1 : name;
    const char *s = strrchr(b, '/'); b = s ? s + 1 : b;
    char lname[64]; size_t i;
    for (i = 0; b[i] && i < sizeof lname - 1; i++) lname[i] = (char)tolower((unsigned char)b[i]);
    lname[i] = 0;
    int type = type_of(lname);
    /* floppy intro (g_ocs_intro): its archive of pictures and its ProTracker tune */
    if (type < 0 && g_ocs_intro && (!strcmp(lname, "sngarc2.bin") || !strcmp(lname, "title.mod"))) type = 0;
    /* the shop and dead-character screens (src/ocsmenu.c handles their icons and palette) */
    if (type < 0 && (!strcmp(lname, "am_equip.bin") || !strcmp(lname, "am_dead.bin"))) type = 0;
    if (type < 0) return NULL;
    char path[1200]; if (files_resolve_in(dir, lname, path, sizeof path) != 0) return NULL;
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *d = len > 0 ? malloc((size_t)len) : NULL;
    if (!d || fread(d, 1, (size_t)len, f) != (size_t)len) { fclose(f); free(d); return NULL; }
    fclose(f);
    if (type == 4 || type == 8) {                         /* planar floppy frames -> CD32 chunky */
        long lines = len / 16;
        unsigned char *o = malloc((size_t)len);
        for (long y = 0; y < lines; y++) {
            const unsigned char *l = d + y * 16;
            for (int x = 0; x < 32; x++) {
                int h = x >> 4, bit = 7 - (x & 7), byte = (x >> 3) & 1, pix = 0;
                for (int p = 0; p < 4; p++) pix |= ((l[h * 8 + p * 2 + byte] >> bit) & 1) << p;
                if (x & 1) o[y * 16 + x / 2] |= (unsigned char)pix; else o[y * 16 + x / 2] = (unsigned char)(pix << 4);
            }
        }
        memcpy(o + lines * 16, d + lines * 16, (size_t)(len - lines * 16));
        free(d); d = o;
    }
    *n = (size_t)len;
    return d;
}

/* palette: current ARGB colours (256). Rewrites it for the playfield of an in-game frame. */
void ocsgfx_palette(unsigned *palette) {
    if (!g_ocs_graphics || !have_base) return;
    /* which world, and how far faded: least squares of colours 1..15 against each table */
    int bw = -1; double berr = 1e30, bscale = 1;
    for (int w = 0; w < NWORLD; w++) {
        double num = 0, den = 0;
        for (int i = 1; i < 16; i++) for (int c = 0; c < 3; c++) {
            double cur = (palette[i] >> (16 - 8 * c)) & 255, ref = base[w][i][c];
            num += cur * ref; den += ref * ref;
        }
        double s = den > 0 ? num / den : 0, err = 0;
        for (int i = 1; i < 16; i++) for (int c = 0; c < 3; c++) {
            double cur = (palette[i] >> (16 - 8 * c)) & 255, d = cur - s * base[w][i][c];
            err += d * d;
        }
        if (err < berr) { berr = err; bw = w; bscale = s; }
    }
    if (bw < 0) return;
    bscale = bscale > 1 ? 1 : bscale < 0 ? 0 : bscale;
    unsigned set[16];
    if (have_pal[bw] && berr < 15 * 3 * 40.0 * 40.0) {
        for (int i = 0; i < 16; i++) {
            int c = ocs_pal[bw][i];
            unsigned r = (unsigned)(((c >> 8) & 15) * 17 * bscale + .5), g = (unsigned)(((c >> 4) & 15) * 17 * bscale + .5),
                     bl = (unsigned)((c & 15) * 17 * bscale + .5);
            set[i] = 0xFF000000u | r << 16 | g << 8 | bl;
        }
    } else {
        for (int i = 0; i < 16; i++) set[i] = palette[i];      /* sprites share the background palette */
    }
    /* Each CD32 sprite set's colour 0 is sometimes the ground colour (items lying on the ground
       are drawn opaque with it); map it to the floppy colour of the nearest background colour. */
    unsigned out[256];
    for (int k = 0; k < 16; k++) {
        out[k * 16] = set[0];
        if (k) {
            unsigned c = palette[k * 16]; int bj = 0; long bd = 1L << 30;
            for (int j = 0; j < 16; j++) {
                long dr = (long)((c >> 16) & 255) - ((palette[j] >> 16) & 255), dg = (long)((c >> 8) & 255) - ((palette[j] >> 8) & 255),
                     db = (long)(c & 255) - (palette[j] & 255), d = dr * dr + dg * dg + db * db;
                if (d < bd) { bd = d; bj = j; }
            }
            out[k * 16] = set[bj];
        }
        for (int i = 1; i < 16; i++) out[k * 16 + i] = set[i];
    }
    memcpy(palette, out, sizeof out);
}
