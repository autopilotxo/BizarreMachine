/* [audio] channels = 8: the music driver (Andi Smithers' Millennium driver, $2ADB8) plays sound
   effects on the same four voices as the music: a voice playing an effect ($A6 of its record set)
   skips its music notes until the effect ends, so effects cut music channels. Here effects get four
   records of their own (copies of the voice records, at FX_REC) and are played on Paula channels
   4-7, while the real records play only music:
   - starting an effect (loc_02B04C) writes into the effect record of the voice;
   - each voice's update (sub_02B110) runs the effect part on the effect record with Paula writes
     redirected to channel + 4, then the music part on the real record, every frame. */
#include "m68k.h"
#include "funcs.h"

#define VOICES  0x3B85Cu            /* dat_02B85C: 4 voice records of $B0 bytes */
#define VREC    0xB0u
#define FX_REC  0x302000u           /* spare RAM */

int g_paula8;
extern int g_paula_redirect;

static int call(void (*f)(u32)) {
    u32 sp = cpu.a[7];
    PUSH32(0x0003B110u);
    f(cpu.a[7]);
    if (cpu.a[7] != sp) { if (cpu.a[7] > sp) return 1; call_check_fail(sp, 0x0003B110u); }
    return 0;
}
#define CALL(f) do { if (call(f)) { g_paula_redirect = 0; return 1; } } while (0)

/* effect start: a0 = the voice record -> its effect record, set up from the voice */
u32 sound8_fx_record(u32 voice) {
    u32 n = (voice - VOICES) / VREC, fx = FX_REC + n * VREC;
    for (u32 i = 0; i < VREC; i++) wr8(fx + i, rd8(voice + i));
    wr32(fx + 0x52, 0); wr8(fx + 0x5B, 0);     /* no music on the effect record */
    return fx;
}

/* sub_02B110 for voice record a0 (a5 = the driver's variables); 1 if the stack was unwound */
int sound8_voice(void) {
    u32 voice = cpu.a[0], drv = cpu.a[5];
    u32 n = (voice - VOICES) / VREC, fx = FX_REC + n * VREC;
    if (rd32(fx + 0xA6) && rd8(drv + 0x27)) {    /* effect part ($02B11C..$02B130) */
        g_paula_redirect = 1; cpu.a[0] = fx;
        CALL(f_02B4D8); CALL(f_02B500); CALL(f_02B194); CALL(f_02B51A); CALL(f_02B5CA); CALL(f_02B6E4);
        g_paula_redirect = 0; cpu.a[0] = voice;
    }
    if (rd8(drv + 0x26) && rd8(voice + 0x5B)) {  /* music part ($02B136..$02B14C) */
        CALL(f_02B152); CALL(f_02B17A); CALL(f_02B194); CALL(f_02B28E); CALL(f_02B3A8);
    }
    return 0;
}

/* the driver stops all sound (loc_02AF12): the effect records and channels 4-7 as well */
void sound8_stop(void) {
    void paula_dmacon_fx(u16 v);
    for (u32 n = 0; n < 4; n++) wr32(FX_REC + n * VREC + 0xA6, 0);
    paula_dmacon_fx(0x000F);
}
