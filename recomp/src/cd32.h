/* CD32 hardware/OS constants shared by the platform layer and the translated game code. */
#ifndef CD32_H
#define CD32_H
#include <stdint.h>

/* lowlevel.library ReadJoyPort() result format (the game consumes these bits directly) */
#define JP_TYPE_MASK      0xF0000000u
#define JP_TYPE_NOTAVAIL  0x00000000u
#define JP_TYPE_GAMECTLR  0x10000000u
#define JP_TYPE_MOUSE     0x20000000u
#define JP_TYPE_JOYSTK    0x30000000u
#define JPF_BUTTON_BLUE   (1u << 23)
#define JPF_BUTTON_RED    (1u << 22)   /* fire */
#define JPF_BUTTON_YELLOW (1u << 21)
#define JPF_BUTTON_GREEN  (1u << 20)
#define JPF_BUTTON_FORWARD (1u << 19)
#define JPF_BUTTON_REVERSE (1u << 18)
#define JPF_BUTTON_PLAY   (1u << 17)
#define JPF_JOY_UP        (1u << 3)
#define JPF_JOY_DOWN      (1u << 2)
#define JPF_JOY_LEFT      (1u << 1)
#define JPF_JOY_RIGHT     (1u << 0)

/* PAL timing: the game runs off a 50 Hz lowlevel timer interrupt (StartTimerInt 20000 us) */
#define CD32_FRAME_HZ     50
/* Display framebuffer (PAL lowres, overscan trimmed) */
#define CD32_FB_W         432   /* framebuffer stride: room for the 16:9 view (wide = 1); g_fb_w is what is drawn */
#define CD32_FB_H         264   /* PAL lines $24..$12B: room for a 240-line view (tall_view = 2) */

#define CD32_NUM_PORTS    2   /* port 0 = mouse port (player 2), port 1 = joystick port (player 1) */
#endif
