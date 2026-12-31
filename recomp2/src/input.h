#ifndef INPUT_H
#define INPUT_H
#include <stdint.h>
#include <SDL.h>
/* Controllers + keyboard -> the game's two joysticks and its special-power keys.
   Player 1 = joystick port 1, player 2 = port 0 (the mouse port), unless swap_players. */
#define JPF_JOY_RIGHT (1u << 0)
#define JPF_JOY_LEFT  (1u << 1)
#define JPF_JOY_DOWN  (1u << 2)
#define JPF_JOY_UP    (1u << 3)
#define JPF_FIRE      (1u << 4)
#define JPF_SPECIAL   (1u << 5)   /* use the selected special (the game's Alt keys) */
#define JPF_CYCLE     (1u << 6)   /* select the next special (its Shift keys) */
#define JPF_PAUSE     (1u << 7)   /* P */
#define JPF_MENU      (1u << 8)   /* leaves ENTER PASSWORD, as Esc */
#define JPF_AIM_SHIFT 12          /* scripted input only: aim up 1, down 2, left 4, right 8 */
void     input_init(const char *db_dir);
void     input_shutdown(void);
void     input_handle_event(const SDL_Event *e);
uint32_t input_read_port(int port);
int      input_pad_count(void);
void     input_reload_pad(void);
const char *input_capture(void);
void     input_twin(int player, int *buttons, int *stick);   /* aim (up 1, down 2, left 4, right 8) by the face buttons, the right stick */
extern int g_twin; int twin_in_game(int player);              /* twinstick.c */
int      input_next_key(void);               /* next Amiga key code typed ($00-$7F, +$80 = released), or -1 */
void     input_script_add(const char *spec); /* headless testing: FRAME:PORT:HEXBITS:FRAMES */
void     input_script_key(const char *spec); /* headless testing: FRAME:AMIGAKEY */
#endif
