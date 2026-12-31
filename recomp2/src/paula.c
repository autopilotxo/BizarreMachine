/* Paula: four 8-bit DMA sound channels, mixed into the SDL audio stream (PAL clock).
   With [audio] channels = 8 there are four more (4-7) for sound effects: while the driver
   plays an effect (g_paula_redirect, src/sound8.c) its writes to AUDx and to the audio bits of
   DMACON go to channel x + 4, so effects no longer take channels away from the music. */
#include "runtime.h"
#include "audio.h"
#include "config.h"
#include <SDL.h>
#include <string.h>
#include <stdio.h>

#define PAULA_CLOCK (g_ntsc ? 3579545.0 : 3546895.0)
typedef struct {
    u32 lc, len;              /* registers as written (latched on start/restart) */
    u16 per, vol;
    u32 cur, left;            /* current DMA pointer and words left */
    double phase;             /* fractional position within the current sample */
    s8 s0, s1;                /* current pair of samples */
    int on;
} Chan;
static Chan ch[8];
int g_paula_redirect;          /* effect being played: AUDx writes go to channel x + 4 */
static u16 vdma;               /* DMA enable bits of channels 4-7 (bits 0-3) */
static SDL_SpinLock lock;
static u16 pending;           /* AUDxINT raised when a channel restarts its buffer */
static u16 dma;
static float peak;
float paula_take_peak(void) { float p = peak; peak = 0; return p; }

static void start(Chan *c) { c->cur = c->lc; c->left = c->len ? c->len : 65536; c->phase = 0; c->s0 = c->s1 = 0; }

void paula_write(int n, int reg, u16 v) {
    SDL_AtomicLock(&lock);
    if (n < 0) { if (reg == 0x9C) pending &= ~(v & 0x780); SDL_AtomicUnlock(&lock); return; }
    Chan *c = &ch[n & 7];
    switch (reg) {
    case 0x0: c->lc = (c->lc & 0xFFFF) | (u32)v << 16; break;
    case 0x2: c->lc = (c->lc & 0xFFFF0000u) | (v & 0xFFFE); break;
    case 0x4: c->len = v; break;
    case 0x6: c->per = v; break;
    case 0x8: c->vol = v & 0x7F; break;
    }
    SDL_AtomicUnlock(&lock);
}

void paula_dmacon(u16 d) {
    SDL_AtomicLock(&lock);
    for (int i = 0; i < 4; i++) {
        int on = (d & 0x200) && (d & (1 << i));
        if (on && !ch[i].on) start(&ch[i]);
        ch[i].on = on;
    }
    for (int i = 4; i < 8; i++) {                     /* effect channels follow the master enable */
        int on = (d & 0x200) && (vdma & (1 << (i - 4)));
        if (on && !ch[i].on) start(&ch[i]);
        ch[i].on = on;
    }
    dma = d;
    SDL_AtomicUnlock(&lock);
}

/* DMACON write made for an effect: its audio bits switch channels 4-7 */
void paula_dmacon_fx(u16 v) {
    if (v & 0x8000) vdma |= v & 15; else vdma &= ~(v & 15);
    paula_dmacon(dma);
}

u16 paula_pending_irq(void) { return pending; }

extern float g_paula_gain[2];           /* channels 0-3 (music) and 4-7 (effects), set by audio.c */
void paula_mix(float *out, int frames) {
    double rate = audio_rate();
    SDL_AtomicLock(&lock);
    for (int i = 0; i < 8; i++) {
        Chan *c = &ch[i];
        if (!c->on || c->per < 64) continue;
        double step = PAULA_CLOCK / c->per / rate;
        float vol = (c->vol > 64 ? 64 : c->vol) / 64.0f / 128.0f * 0.5f * g_paula_gain[i >> 2];
        int right = (i & 3) == 1 || (i & 3) == 2;                    /* 0/3 left, 1/2 right (4-7 likewise) */
        float far_ = 0.5f - g_config.stereo / 200.0f, near_ = 1.0f - far_;
        float *o = out + right, *q = out + !right;
        for (int f = 0; f < frames; f++) {
            c->phase += step;
            while (c->phase >= 1.0) {
                c->phase -= 1.0;
                /* fetch next byte */
                u32 a = c->cur & (CHIP_SIZE - 1);
                c->s0 = c->s1;
                c->s1 = (s8)mem[a];
                c->cur++;
                if (!(c->cur & 1)) {                                 /* one word consumed */
                    if (--c->left == 0) { c->cur = c->lc; c->left = c->len ? c->len : 65536; if (i < 4) pending |= (u16)(0x80 << i); }
                }
            }
            float smp = (float)(c->s0 + (c->s1 - c->s0) * c->phase) * vol;
            o[f * 2] += smp * near_; q[f * 2] += smp * far_;
            if (smp > peak) peak = smp;
        }
    }
    SDL_AtomicUnlock(&lock);
}

void paula_init(void) { memset(ch, 0, sizeof ch); pending = 0; vdma = 0; dma = 0; g_paula_redirect = 0; audio_set_paula_source(paula_mix); }

/* debug (CHAOS_PAULALOG): which channels are playing, and their volumes */
void paula_log(unsigned long frame) {
    printf("paula f%lu:", frame);
    for (int i = 0; i < 8; i++) printf(" %d%s:%02d", i, ch[i].on ? "+" : "-", ch[i].vol);
    printf("\n");
}
