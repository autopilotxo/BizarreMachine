/* Small ProTracker (4-channel MOD) player, used for title.mod from the OCS/ECS floppy
   version when music = amiga. Mixed like the emulated Paula (no interpolation,
   channels 0/3 left, 1/2 right, PAL clock), at 50 Hz ticks or the module's BPM. */
#include "modplay.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PAULA_PAL 3546895.0

typedef struct { const signed char *data; int len, loop_start, loop_len, finetune, volume; } Sample;
typedef struct {
    const Sample *smp; double pos, step; int period, vol, playing;
    int note_period, porta_target, porta_speed, vib_speed, vib_depth, vib_pos, vib_wave;
    int trem_speed, trem_depth, trem_pos, trem_wave, last_offset, loop_row, loop_count;
    int fx, param, delay_note, cut_tick, retrig, out_period, out_vol, finetune;
    int pending_note, pending_inst;
} Chan;

struct ModPlayer {
    unsigned char *file; size_t size;
    Sample smp[32]; int song_len, restart, npat;
    const unsigned char *orders, *pats;
    int rate, speed, bpm, tick, row, order, next_row, next_order, jump, pat_delay;
    double tick_left;
    Chan ch[4];
};

static const short base_periods[36] = {
    856,808,762,720,678,640,604,570,538,508,480,453, 428,404,381,360,339,320,302,285,269,254,240,226,
    214,202,190,180,170,160,151,143,135,127,120,113 };
static const unsigned char sine[32] = { 0,24,49,74,97,120,141,161,180,197,212,224,235,244,250,253,
    255,253,250,244,235,224,212,197,180,161,141,120,97,74,49,24 };

static int note_index(int period) {
    int best = 0, bd = 1 << 30;
    for (int i = 0; i < 36; i++) { int d = abs(base_periods[i] - period); if (d < bd) { bd = d; best = i; } }
    return best;
}
static int tuned(int idx, int finetune) {               /* finetune -8..7, 1/8 semitone steps */
    idx = idx < 0 ? 0 : idx > 35 ? 35 : idx;
    return (int)lrint(base_periods[idx] * pow(2.0, -finetune / 96.0));
}
static int arp_period(int period, int finetune, int semis) {
    int idx = note_index(period) + semis; if (idx > 35) idx = 35;
    return tuned(idx, finetune);
}

ModPlayer *mod_load(const char *path, int rate) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n < 1084) { fclose(f); return NULL; }
    unsigned char *b = malloc((size_t)n);
    if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(b); return NULL; }
    fclose(f);
    const char *tag = (const char *)b + 1080;
    if (memcmp(tag, "M.K.", 4) && memcmp(tag, "M!K!", 4) && memcmp(tag, "FLT4", 4) && memcmp(tag, "4CHN", 4)) {
        fprintf(stderr, "modplay: %s is not a 4-channel module\n", path); free(b); return NULL;
    }
    ModPlayer *m = calloc(1, sizeof *m);
    m->file = b; m->size = (size_t)n; m->rate = rate;
    m->song_len = b[950]; m->restart = b[951] < 128 ? b[951] : 0; m->orders = b + 952;
    if (m->song_len < 1 || m->song_len > 128) m->song_len = 1;
    int maxp = 0; for (int i = 0; i < 128; i++) if (m->orders[i] > maxp) maxp = m->orders[i];
    m->npat = maxp + 1; m->pats = b + 1084;
    size_t off = 1084 + (size_t)m->npat * 1024;
    for (int i = 1; i <= 31; i++) {
        const unsigned char *h = b + 20 + (i - 1) * 30;
        Sample *s = &m->smp[i];
        s->len = (h[22] << 8 | h[23]) * 2;
        s->finetune = (h[24] & 15) >= 8 ? (h[24] & 15) - 16 : (h[24] & 15);
        s->volume = h[25] > 64 ? 64 : h[25];
        s->loop_start = (h[26] << 8 | h[27]) * 2; s->loop_len = (h[28] << 8 | h[29]) * 2;
        if (off + (size_t)s->len > m->size) s->len = off < m->size ? (int)(m->size - off) : 0;
        s->data = (const signed char *)b + off; off += (size_t)s->len;
        if (s->loop_start + s->loop_len > s->len) s->loop_len = s->len - s->loop_start;
        if (s->loop_len < 0) s->loop_len = 0;
    }
    m->speed = 6; m->bpm = 125; m->tick = 0; m->row = 0; m->order = 0; m->next_row = -1;
    return m;
}

void mod_restart(ModPlayer *m) {
    if (!m) return;
    memset(m->ch, 0, sizeof m->ch);
    m->speed = 6; m->bpm = 125; m->tick = 0; m->row = 0; m->order = 0; m->next_row = -1;
    m->jump = 0; m->pat_delay = 0; m->tick_left = 0;
}

void mod_free(ModPlayer *m) { if (m) { free(m->file); free(m); } }

static void set_step(ModPlayer *m, Chan *c, int period) {
    c->out_period = period;
    c->step = period > 0 ? PAULA_PAL / period / m->rate : 0;
}

static void trigger(ModPlayer *m, Chan *c, int period, int inst) {
    (void)m;
    if (inst) { c->smp = &m->smp[inst]; c->vol = c->smp->volume; c->finetune = c->smp->finetune; }
    if (period && c->smp) {
        c->note_period = tuned(note_index(period), c->finetune);
        if (c->fx != 3 && c->fx != 5) {
            c->period = c->note_period; c->pos = 0; c->playing = 1;
            if (c->vib_wave < 4) c->vib_pos = 0;
            if (c->trem_wave < 4) c->trem_pos = 0;
        }
    }
}

static int wave(int type, int pos) {
    pos &= 63;
    switch (type & 3) {
    case 1: return pos < 32 ? 255 - pos * 8 : -(255 - (pos - 32) * 8);   /* ramp */
    case 2: return pos < 32 ? 255 : -255;                               /* square */
    default: return pos < 32 ? sine[pos] : -sine[pos - 32];
    }
}

static void process_row(ModPlayer *m) {
    const unsigned char *pat = m->pats + (size_t)m->orders[m->order] * 1024 + (size_t)m->row * 16;
    m->jump = 0; m->next_row = -1;
    for (int i = 0; i < 4; i++) {
        Chan *c = &m->ch[i]; const unsigned char *n = pat + i * 4;
        int inst = (n[0] & 0xF0) | (n[2] >> 4), period = (n[0] & 15) << 8 | n[1];
        int fx = n[2] & 15, p = n[3];
        c->fx = fx; c->param = p; c->delay_note = 0; c->cut_tick = -1;
        if (inst > 31) inst = 0;
        if (fx == 0xE && (p >> 4) == 0xD && (p & 15)) {          /* note delay */
            c->delay_note = p & 15; c->pending_note = period; c->pending_inst = inst;
        } else {
            if (fx == 0xE && (p >> 4) == 5) c->finetune = (p & 15) >= 8 ? (p & 15) - 16 : (p & 15);
            if (period && (fx == 3 || fx == 5)) c->porta_target = tuned(note_index(period), inst ? m->smp[inst].finetune : c->finetune);
            trigger(m, c, period, inst);
        }
        switch (fx) {
        case 3: if (p) c->porta_speed = p; break;
        case 4: if (p >> 4) c->vib_speed = p >> 4; if (p & 15) c->vib_depth = p & 15; break;
        case 7: if (p >> 4) c->trem_speed = p >> 4; if (p & 15) c->trem_depth = p & 15; break;
        case 9: if (p) c->last_offset = p << 8;
                if (period && c->smp) { c->pos = c->last_offset; if (c->pos >= c->smp->len) c->playing = 0; } break;
        case 0xB: m->next_order = p; m->jump = 1; if (m->next_row < 0) m->next_row = 0; break;
        case 0xC: c->vol = p > 64 ? 64 : p; break;
        case 0xD: if (!m->jump) m->next_order = m->order + 1; m->jump = 1;
                  m->next_row = (p >> 4) * 10 + (p & 15); if (m->next_row > 63) m->next_row = 0; break;
        case 0xE:
            switch (p >> 4) {
            case 1: c->period -= p & 15; if (c->period < 113) c->period = 113; break;
            case 2: c->period += p & 15; if (c->period > 856) c->period = 856; break;
            case 4: c->vib_wave = p & 15; break;
            case 6: if (!(p & 15)) c->loop_row = m->row;
                    else { if (!c->loop_count) c->loop_count = p & 15; else c->loop_count--;
                           if (c->loop_count) { m->next_row = c->loop_row; m->next_order = m->order; m->jump = 1; } }
                    break;
            case 7: c->trem_wave = p & 15; break;
            case 9: c->retrig = p & 15; break;
            case 0xA: c->vol += p & 15; if (c->vol > 64) c->vol = 64; break;
            case 0xB: c->vol -= p & 15; if (c->vol < 0) c->vol = 0; break;
            case 0xC: c->cut_tick = p & 15; break;
            case 0xE: m->pat_delay = p & 15; break;
            }
            break;
        case 0xF: if (p) { if (p < 32) m->speed = p; else m->bpm = p; } break;
        }
        c->out_vol = c->vol; set_step(m, c, c->period);
    }
}

static void vol_slide(Chan *c) {
    int up = c->param >> 4, dn = c->param & 15;
    if (up) c->vol += up; else c->vol -= dn;
    c->vol = c->vol < 0 ? 0 : c->vol > 64 ? 64 : c->vol;
}
static void tone_porta(Chan *c) {
    if (!c->porta_target) return;
    if (c->period < c->porta_target) { c->period += c->porta_speed; if (c->period > c->porta_target) c->period = c->porta_target; }
    else if (c->period > c->porta_target) { c->period -= c->porta_speed; if (c->period < c->porta_target) c->period = c->porta_target; }
}

static void process_tick(ModPlayer *m) {
    for (int i = 0; i < 4; i++) {
        Chan *c = &m->ch[i]; int p = c->param, per = c->period;
        c->out_vol = c->vol;
        if (c->delay_note && m->tick == c->delay_note) trigger(m, c, c->pending_note, c->pending_inst), per = c->period, c->out_vol = c->vol;
        if (c->cut_tick >= 0 && m->tick == c->cut_tick) c->vol = c->out_vol = 0;
        switch (c->fx) {
        case 0: if (p) { int t = m->tick % 3; per = t == 0 ? c->period : arp_period(c->period, c->finetune, t == 1 ? p >> 4 : p & 15); } break;
        case 1: c->period -= p; if (c->period < 113) c->period = 113; per = c->period; break;
        case 2: c->period += p; if (c->period > 856) c->period = 856; per = c->period; break;
        case 3: tone_porta(c); per = c->period; break;
        case 5: tone_porta(c); vol_slide(c); per = c->period; c->out_vol = c->vol; break;
        case 4: case 6:
            per = c->period + wave(c->vib_wave, c->vib_pos) * c->vib_depth / 128;
            c->vib_pos += c->vib_speed;
            if (c->fx == 6) { vol_slide(c); c->out_vol = c->vol; }
            break;
        case 7: { int v = c->vol + wave(c->trem_wave, c->trem_pos) * c->trem_depth / 64;
                  c->trem_pos += c->trem_speed; c->out_vol = v < 0 ? 0 : v > 64 ? 64 : v; } break;
        case 0xA: vol_slide(c); c->out_vol = c->vol; break;
        case 0xE: if ((p >> 4) == 9 && c->retrig && m->tick % c->retrig == 0) c->pos = 0; break;
        }
        set_step(m, c, per);
    }
}

static void advance_row(ModPlayer *m) {
    if (m->pat_delay) { m->pat_delay--; return; }
    if (m->jump) {
        m->order = m->next_order; m->row = m->next_row < 0 ? 0 : m->next_row;
    } else if (++m->row >= 64) { m->row = 0; m->order++; }
    if (m->order >= m->song_len) m->order = m->restart < m->song_len ? m->restart : 0;   /* loop the song */
}

static void tick(ModPlayer *m) {
    if (m->tick == 0) process_row(m); else process_tick(m);
    if (++m->tick >= m->speed) { m->tick = 0; advance_row(m); }
}

void mod_mix(ModPlayer *m, float *out, int frames) {
    if (!m) return;
    for (int f = 0; f < frames; f++) {
        if (m->tick_left <= 0) { tick(m); m->tick_left += m->rate * 2.5 / m->bpm; }
        m->tick_left -= 1;
        float l = 0, r = 0;
        for (int i = 0; i < 4; i++) {
            Chan *c = &m->ch[i]; const Sample *s = c->smp;
            if (!c->playing || !s || !s->len || c->step <= 0) continue;
            int ip = (int)c->pos;
            if (ip >= s->len) {
                if (s->loop_len > 2) { c->pos = s->loop_start + fmod(c->pos - s->loop_start, s->loop_len); ip = (int)c->pos; }
                else { c->playing = 0; continue; }
            }
            float v = s->data[ip] / 128.0f * (c->out_vol / 64.0f) * 0.5f;
            if (i == 0 || i == 3) l += v; else r += v;
            c->pos += c->step;
            if (s->loop_len > 2 && c->pos >= s->loop_start + s->loop_len)
                c->pos = s->loop_start + fmod(c->pos - s->loop_start, s->loop_len);
        }
        out[2 * f] += l; out[2 * f + 1] += r;
    }
}
