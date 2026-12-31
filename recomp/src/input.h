#ifndef INPUT_H
#define INPUT_H
#include <stdint.h>
#include <SDL.h>
/* Modern controllers + keyboard -> CD32 joyport words (lowlevel ReadJoyPort format).
   Player 1 = CD32 port 1 (joystick port), player 2 = CD32 port 0, unless swap_players. */
void     input_init(const char *db_dir);
void     input_shutdown(void);
void     input_handle_event(const SDL_Event *e);
uint32_t input_read_port(int port);          /* what cd32_read_joyports returns per port */
int      input_pad_count(void);
void     input_script_add(const char *spec);   /* headless testing */
const char *input_pad_name(int player);      /* NULL if no pad assigned */

/* Pure helper, unit-tested: compose a port word from abstract state */
typedef struct { int up, down, left, right, red, blue, yellow, green, fwd, rev, play; int present; } PadState;
uint32_t input_compose(const PadState *s);

/* controls = modern (src/twinstick.c): a pad's state by CD32 port. aim: Y up 1, A down 2, X left 4,
   B right 8 (the game's direction bits); stick_aim: the right stick's direction (0 = centred) */
typedef struct { int aim, stick_aim, up, down, left, right, lb, rb, sel; } ModernPad;
void input_modern(int port, ModernPad *m);
int  input_swap_held(int port);             /* pad_swap / twin_swap button (swap specials) */
void input_reload_pad(void);                /* after the controls screen changed the bindings */
const char *input_capture(void);            /* a newly pressed pad button's chaos.ini name, or NULL */
void input_capture_reset(void);
uint32_t input_read_menu(void);             /* both players, classic buttons: the port's own menus */
#endif
