/* [audio] channels = 8: the music driver (Andi Smithers' Millennium driver, $15D04) plays sound
   effects on the same four voices as the music: a voice playing an effect ($A6 of its record set)
   skips its music notes until the effect ends, so effects cut music channels. Here effects get four
   records of their own (copies of the voice records, at FX_REC) and are played on Paula channels
   4-7, while the real records play only music:
   - starting an effect ($15F98) writes into the effect record of the voice;
   - each voice's update ($1605C) runs the effect part on the effect record with Paula writes
     redirected to channel + 4, then the music part on the real record, every frame;
   - the volume of one voice ($15E92 with a voice number) belongs to the effect playing on it; music
     keeps the volume set for all voices (its fades). */
#include "m68k.h"
#include "program.h"

#define VOICES  I(0x167A8) /* 4 voice records of $B0 bytes */
#define VREC    0xB0u
#define FX_REC  0x800u                /* below the chip RAM the game is given */

int g_paula8;
static u8 fx_vol[4] = { 64, 64, 64, 64 };
extern int g_paula_redirect;

static int call(u32 fn) {
    u32 sp = cpu.a[7];
    PUSH32(I(0x1605C));
    dispatch(fn);
    if (cpu.a[7] != sp) { if (cpu.a[7] > sp) return 1; call_check_fail(sp, I(0x1605C)); }
    return 0;
}
#define CALL(f) do { if (call(I(f))) { g_paula_redirect = 0; return 1; } } while (0)

/* effect start: a0 = the voice record -> its effect record, set up from the voice */
u32 sound8_fx_record(u32 voice) {
    u32 n = (voice - VOICES) / VREC, fx = FX_REC + n * VREC;
    for (u32 i = 0; i < VREC; i++) wr8(fx + i, rd8(voice + i));
    wr32(fx + 0x52, 0); wr8(fx + 0x5B, 0);     /* no music on the effect record */
    return fx;
}

/* $1605C for voice record a0 (a5 = the driver's variables); 1 if the stack was unwound */
int sound8_voice(void) {
    u32 voice = cpu.a[0], drv = cpu.a[5];
    u32 n = (voice - VOICES) / VREC, fx = FX_REC + n * VREC;
    if (rd32(fx + 0xA6) && rd8(drv + 0x27)) {    /* effect part ($16068-$1607C) */
        u32 vol = rd8(drv + 0x21);
        wr8(drv + 0x21, (u32)fx_vol[n]);
        g_paula_redirect = 1; cpu.a[0] = fx;
        CALL(0x16424); CALL(0x1644C); CALL(0x160E0); CALL(0x16466); CALL(0x16516); CALL(0x16630);
        g_paula_redirect = 0; cpu.a[0] = voice;
        wr8(drv + 0x21, vol);
    }
    if (rd8(drv + 0x26) && rd8(voice + 0x5B)) {  /* music part ($16082-$16098) */
        CALL(0x1609E); CALL(0x160C6); CALL(0x160E0); CALL(0x161DA); CALL(0x162F4);
    }
    return 0;
}

/* the driver stops all sound ($15E5E): the effect records and channels 4-7 as well */
void sound8_stop(void) {
    void paula_dmacon_fx(u16 v);
    for (u32 n = 0; n < 4; n++) wr32(FX_REC + n * VREC + 0xA6, 0);
    paula_dmacon_fx(0x000F);
}

/* $15E92: d0 = voice (negative: all), d1 = volume; 1 if handled here */
int sound8_volume(void) {
    u32 v = cpu.d[1] & 0xFFFF; if (v != 0x40) v &= 0x3F;
    if (cpu.d[0] & 0x80) { for (int i = 0; i < 4; i++) fx_vol[i] = (u8)v; return 0; }
    fx_vol[cpu.d[0] & 3] = (u8)v;
    return 1;
}
