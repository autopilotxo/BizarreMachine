/* Native replacements for the AmigaOS calls made by the CD32 system layer ($0000-$06CC).
   Library bases are fake addresses; `jsr -LVO(a6)` lands in dispatch(), which calls os_call(). */
#include "ocsgfx.h"
#include "runtime.h"
#include "input.h"
#include "cdaudio.h"
#include "files.h"
#include "audio.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static u32 sys_ptr = SYS_POOL_START, chip_ptr = CHIP_POOL_START;

/* timer / VBlank servers registered through lowlevel.library */
static u32 timer_code, timer_data, timer_interval_us, timer_running, timer_handle_ok;
static u32 vbl_code, vbl_data;
static double timer_accum_us;

/* cd.device state */
static u32 cd_play_req;          /* IORequest of the CD_PLAYTRACK in progress (0 = none) */
static int cd_done;

/* dos file handles */
#define MAXFH 8
static struct { u8 *data; size_t size, pos; int used; } fh[MAXFH];

static void ret(u32 v) { cpu.d[0] = v; }

static void cstr(u32 a, char *out, size_t n) {
    size_t i = 0;
    while (i + 1 < n) { u8 c = rd8(a + (u32)i); if (!c) break; out[i++] = (char)c; }
    out[i] = 0;
}

static u32 sys_alloc(u32 size) {
    size = (size + 7) & ~7u;
    if (sys_ptr + size > SYS_POOL_END) { fprintf(stderr, "os: system pool exhausted\n"); return 0; }
    u32 p = sys_ptr; sys_ptr += size; memset(mem + p, 0, size); return p;
}

static void unknown(const char *lib, u32 lvo) {
    static int warned[4][256];
    int li = lib[0] == 'e' ? 0 : lib[0] == 'l' ? 1 : lib[0] == 'd' ? 2 : 3;
    if (lvo / 6 < 256 && !warned[li][lvo / 6]++) fprintf(stderr, "os: unimplemented %s LVO -%u\n", lib, lvo);
    ret(0);
}

static void cd_sendio(u32 io) {
    u16 cmd = rd16(io + 0x1C);
    wr8(io + 0x1F, 0);                                   /* io_Error */
    if (cmd == 37) {                                     /* CD_PLAYTRACK */
        u32 track = rd32(io + 0x2C);
        cdaudio_play_once((int)track);
        cd_play_req = io; cd_done = !cdaudio_current();
        if (g_trace) printf("cd.device: play track %u (frame %lu)\n", track, (unsigned long)g_frame);
    } else if (cmd == 9) {                               /* CD_MOTOR */
    } else if (g_trace) printf("cd.device: command %u\n", cmd);
}

static u32 checkio(u32 io) {
    if (io == cd_play_req && cd_play_req) {
        if (cdaudio_finished() || !audio_running()) cd_done = 1;
        return cd_done ? io : 0;
    }
    return io;                                           /* everything else completes at once */
}

static void exec_call(u32 lvo) {
    char name[64];
    switch (lvo) {
    case 552: case 408: {                                /* OpenLibrary / OldOpenLibrary */
        cstr(cpu.a[1], name, sizeof name);
        u32 b = !strcmp(name, "lowlevel.library") ? FAKE_LOWLEVEL : !strcmp(name, "dos.library") ? FAKE_DOS :
                !strcmp(name, "graphics.library") ? FAKE_GRAPHICS : !strcmp(name, "exec.library") ? FAKE_EXEC :
                !strcmp(name, "freeanim.library") ? 0x00F48000u : 0;
        if (!b) fprintf(stderr, "os: OpenLibrary(\"%s\") - not provided\n", name);
        ret(b); break; }
    case 414: ret(0); break;                             /* CloseLibrary */
    case 648: ret(0); break;                             /* CacheControl */
    case 216: ret(CHIP_POOL_END - chip_ptr); break;      /* AvailMem (largest chip block) */
    case 198: {                                          /* AllocMem */
        u32 size = (cpu.d[0] + 7) & ~7u;
        if (chip_ptr + size > CHIP_POOL_END) { ret(0); break; }
        u32 p = chip_ptr; chip_ptr += size;
        if (cpu.d[1] & 0x10000) memset(mem + p, 0, size);
        ret(p); break; }
    case 210: case 690: break;                           /* FreeMem / FreeVec */
    case 294: ret(FAKE_TASK); break;                     /* FindTask */
    case 300: ret(0); break;                             /* SetTaskPri: old priority */
    case 666: { u32 p = sys_alloc(0x22); wr8(p + 0x0F, 16); ret(p); break; }   /* CreateMsgPort, mp_SigBit 16 */
    case 654: { u32 p = sys_alloc(cpu.d[0] < 0x30 ? 0x30 : cpu.d[0]); wr32(p + 0x0E, cpu.a[0]); ret(p); break; } /* CreateIORequest */
    case 660: case 672: break;                           /* DeleteIORequest / DeleteMsgPort */
    case 444: {                                          /* OpenDevice(name a0, unit d0, io a1, flags d1) */
        cstr(cpu.a[0], name, sizeof name);
        u32 dev = !strcmp(name, "cd.device") ? FAKE_DEV_CD : !strcmp(name, "input.device") ? FAKE_DEV_INPUT : 0;
        if (!dev) { fprintf(stderr, "os: OpenDevice(\"%s\") - not provided\n", name); ret((u32)-1); break; }
        wr32(cpu.a[1] + 0x14, dev); wr8(cpu.a[1] + 0x1F, 0);
        ret(0); break; }
    case 450: break;                                     /* CloseDevice */
    case 462: case 456: {                                /* SendIO / DoIO */
        u32 io = cpu.a[1], dev = rd32(io + 0x14);
        if (dev == FAKE_DEV_CD) cd_sendio(io);
        else wr8(io + 0x1F, 0);                          /* input.device: add/remove handler - nothing to do */
        ret(0); break; }
    case 468: ret(checkio(cpu.a[1])); break;             /* CheckIO */
    case 474: ret(0); if (cpu.a[1] == cd_play_req) { cd_done = 1; } break;   /* WaitIO */
    case 480: if (cpu.a[1] == cd_play_req) { cdaudio_play(0); cd_done = 1; } ret(0); break;  /* AbortIO */
    case 120: case 126: case 132: case 138: break;       /* Disable/Enable/Forbid/Permit */
    default: unknown("exec", lvo);
    }
}

static void lowlevel_call(u32 lvo) {
    switch (lvo) {
    case 30: ret(input_read_port((int)(cpu.d[0] & 1))); break;   /* ReadJoyPort */
    case 132: ret(1); break;                                     /* SetJoyPortAttrsA */
    case 78: timer_code = cpu.a[0]; timer_data = cpu.a[1]; timer_handle_ok = 1; ret(0x00F21000u); break; /* AddTimerInt */
    case 96: timer_interval_us = cpu.d[0]; timer_running = 1; timer_accum_us = 0; break;          /* StartTimerInt */
    case 90: timer_running = 0; break;                           /* StopTimerInt */
    case 84: timer_code = 0; break;                              /* RemTimerInt */
    case 108: vbl_code = cpu.a[0]; vbl_data = cpu.a[1]; ret(0x00F22000u); break;  /* AddVBlankInt */
    case 114: vbl_code = 0; break;                               /* RemVBlankInt */
    case 36: ret(0); break;                                      /* GetLanguageSelection */
    default: unknown("lowlevel", lvo);
    }
}

static void dos_call(u32 lvo) {
    char name[128];
    switch (lvo) {
    case 30: {                                                   /* Open(name d1, mode d2) */
        cstr(cpu.d[1], name, sizeof name);
        int k; for (k = 0; k < MAXFH && fh[k].used; k++) ;
        if (k == MAXFH) { ret(0); break; }
        size_t n; u8 *p = ocsgfx_load(name, &n);
        if (!p) p = files_load(name, &n);
        if (g_trace || !p || getenv("CHAOS_LOADLOG")) printf("dos: Open(\"%s\") -> %s\n", name, p ? "ok" : "not found");
        if (!p) { ret(0); break; }
        fh[k].data = p; fh[k].size = n; fh[k].pos = 0; fh[k].used = 1;
        ret((u32)(k + 1) << 2); break; }
    case 42: {                                                   /* Read(fh d1, buf d2, len d3) */
        int k = (int)(cpu.d[1] >> 2) - 1;
        if (k < 0 || k >= MAXFH || !fh[k].used) { ret((u32)-1); break; }
        size_t len = cpu.d[3], left = fh[k].size - fh[k].pos;
        if (len > left) len = left;
        u32 dst = cpu.d[2] & 0xFFFFFF;
        if (dst + len > CHIP_SIZE) { fprintf(stderr, "dos: Read overflows chip RAM\n"); len = CHIP_SIZE - dst; }
        memcpy(mem + dst, fh[k].data + fh[k].pos, len);
        if (getenv("CHAOS_LOADLOG")) printf("load: fh%d -> %06X len %zu\n", k, dst, len);
        fh[k].pos += len;
        ret((u32)len); break; }
    case 36: {                                                   /* Close */
        int k = (int)(cpu.d[1] >> 2) - 1;
        if (k >= 0 && k < MAXFH && fh[k].used) { free(fh[k].data); fh[k].used = 0; }
        ret(1); break; }
    case 198: break;                                             /* Delay */
    default: unknown("dos", lvo);
    }
}

void os_call(u32 addr) {
    u32 base = (addr + 0xFFFF) & ~0xFFFFu, lvo = base - addr;
    if (g_trace > 1) printf("os call base %06X LVO -%u\n", base, lvo);
    switch (base) {
    case FAKE_EXEC: exec_call(lvo); break;
    case FAKE_LOWLEVEL: lowlevel_call(lvo); break;
    case FAKE_DOS: dos_call(lvo); break;
    case FAKE_GRAPHICS: if (lvo != 456 && lvo != 462 && lvo != 228) unknown("graphics", lvo); break; /* Own/DisownBlitter, WaitBlit */
    default: fprintf(stderr, "os: call into unknown library %06X LVO -%u\n", base, lvo); ret(0);
    }
    cpu.a[7] += 4;                                               /* rts */
}

void os_frame(void) {
    /* 50 Hz lowlevel timer (the game asks for 20000 us); VBlank server */
    if (timer_running && timer_code && timer_interval_us) {
        timer_accum_us += 1000000.0 / FRAME_HZ;   /* the CIA timer runs at 50 Hz whatever the display does */
        while (timer_accum_us >= timer_interval_us) { timer_accum_us -= timer_interval_us; call_irq_handler(timer_code, timer_data); }
    }
    /* refresh = 60: the game keeps its PAL speed, counting 50 VBlanks a second. Outside gameplay
       (intro, menus, loading) one VBlank in six is left out. In gameplay (VBlank handler $56BC)
       every VBlank swaps buffers and scrolls, as src/interp50.c paces the updates by VBlanks, but
       on one in six the handler's counters are put back: the fire-button delays ($59 of the two
       player records), the play clock ($832, $DF0-$DF3), the screen flash ($DEB), the VBlank count
       ($842) and the fade phase ($80F; its bit 0 is cleared during the call so no fade step runs). */
    if (g_ntsc) {
        static int n;
        int skip = ++n >= 6;
        if (skip) n = 0;
        if (skip && rd32(0x106F4) != 0x156BCu) return;
        if (skip && vbl_code && chipset_irq_enabled(5)) {
            const u32 a5 = 0x3BF4Au;
            static const u16 bytes[] = { 0x48E0 + 0x59, 0x4957 + 0x59, 0x832, 0xDEB, 0xDEE, 0xDF0, 0xDF1, 0xDF2, 0xDF3, 0x80F };
            u8 keep[10]; u32 c842 = rd32(a5 + 0x842);
            for (int i = 0; i < 10; i++) keep[i] = rd8(a5 + bytes[i]);
            wr8(a5 + 0x80F, keep[9] & 0xFE);
            call_irq_handler(vbl_code, vbl_data);
            for (int i = 0; i < 10; i++) wr8(a5 + bytes[i], keep[i]);
            wr32(a5 + 0x842, c842);
            return;
        }
    }
    if (vbl_code && chipset_irq_enabled(5)) call_irq_handler(vbl_code, vbl_data);
}

void os_init(void) {
    sys_ptr = SYS_POOL_START; chip_ptr = CHIP_POOL_START;
    timer_code = vbl_code = 0; timer_running = 0; cd_play_req = 0;
}
