/* The games' code is made on the player's computer, from the program files setup took from the original disks. */
#ifndef BUILD_H
#define BUILD_H
#define GAME_USED (-7777)                           /* game_start: this copy of the library has been used already */
struct SDL_Window; struct SDL_Renderer;
/* the game's library, made first if it isn't there or the game files have changed; 0 = failed or closed (it has said why) */
int  build_game(int game, struct SDL_Window *w, struct SDL_Renderer *r, char *path, unsigned long long n);
int  build_copy(int game, char *path, unsigned long long n);       /* another copy of it, under another name */
void build_forget(int game);                                       /* it is made again next time */
#endif
