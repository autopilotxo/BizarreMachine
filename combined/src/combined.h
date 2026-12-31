/* Forced into every source file of both games when they are built into one program (tools/build.sh):
   the window, SDL and the settings file belong to src/shell.c, which also starts and leaves the games. */
#ifndef COMBINED_H
#define COMBINED_H
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* what is installed (setup puts it there): an option for something that isn't is greyed out */
enum { HAS_CE1, HAS_CE2, HAS_CE1_OCS, HAS_DOS_HUD, HAS_CE2_A500 };
int shell_has(int what);
/* memory: what a game still has when it is left is freed then */
void *shell_malloc(size_t n);
void *shell_calloc(size_t n, size_t m);
void *shell_realloc(void *p, size_t n);
void  shell_free(void *p);
/* one window and renderer, kept when changing from one game to the other */
SDL_Window *shell_create_window(const char *title, int x, int y, int w, int h, Uint32 flags);
SDL_Renderer *shell_create_renderer(SDL_Window *w, int index, Uint32 flags);
char *shell_base_path(void);                /* where the game folders, the settings and the saved games are */
void shell_exit(int code);                  /* the program ends */
void shell_change_game(void);               /* back to the game selection (after the game's shutdown) */
void shell_restart_game(void);              /* the same game again, straight to its menu (a setting that needs it changed) */
int  shell_restarted(void);                 /* 1 = started that way */
int *shell_session(int game);               /* 16 numbers a game keeps until the program is closed (its cheats) */
/* settings: ChaosEngine.ini. [video] and [audio] have what both games share, the rest is each game's.
   Only what the options screens can change is there; everything else has the value in the game's config.c. */
const char *shell_ini_path(void);
const char *shell_ini_get(int game, const char *section, const char *key);
void shell_ini_set(int game, const char *section, const char *key, const char *value, const char *comment);
int  shell_ini_write(void);

/* The released program has no game code in it: the games are libraries, compiled from the player's own files at the first
   start (src/build.c), and get all of the above from the program through this. */
typedef struct ShellApi {
    int (*has)(int); void *(*alloc)(size_t); void *(*zalloc)(size_t, size_t); void *(*resize)(void *, size_t); void (*release)(void *);
    SDL_Window *(*window)(const char *, int, int, int, int, Uint32); SDL_Renderer *(*renderer)(SDL_Window *, int, Uint32);
    char *(*base_path)(void); void (*quit)(int); void (*change_game)(void); void (*restart_game)(void); int (*restarted)(void); int *(*session)(int);
    const char *(*ini_path)(void); const char *(*ini_get)(int, const char *, const char *);
    void (*ini_set)(int, const char *, const char *, const char *, const char *); int (*ini_write)(void);
} ShellApi;
#ifdef GAME_LIB
extern const ShellApi *shell_api;
#define shell_has(w) shell_api->has(w)
#define shell_malloc(n) shell_api->alloc(n)
#define shell_calloc(n, m) shell_api->zalloc(n, m)
#define shell_realloc(p, n) shell_api->resize(p, n)
#define shell_free(p) shell_api->release(p)
#define shell_create_window(t, x, y, w, h, f) shell_api->window(t, x, y, w, h, f)
#define shell_create_renderer(w, i, f) shell_api->renderer(w, i, f)
#define shell_base_path() shell_api->base_path()
#define shell_exit(c) shell_api->quit(c)
#define shell_change_game() shell_api->change_game()
#define shell_restart_game() shell_api->restart_game()
#define shell_restarted() shell_api->restarted()
#define shell_session(g) shell_api->session(g)
#define shell_ini_path() shell_api->ini_path()
#define shell_ini_get(g, s, k) shell_api->ini_get(g, s, k)
#define shell_ini_set(g, s, k, v, c) shell_api->ini_set(g, s, k, v, c)
#define shell_ini_write() shell_api->ini_write()
#endif

/* jumping out of a game. On Windows the compiler's own jump: longjmp there unwinds every function on the way, and gets stuck */
#ifdef _WIN32
typedef void *shell_jmp_buf[5];
#define shell_setjmp(b) __builtin_setjmp(b)
#define shell_longjmp(b) __builtin_longjmp(b, 1)
#else
#include <setjmp.h>
typedef jmp_buf shell_jmp_buf;
#define shell_setjmp(b) _setjmp(b)
#define shell_longjmp(b) _longjmp(b, 1)
#endif

#ifdef GAME                                 /* 1 or 2 */
#define malloc shell_malloc
#define calloc shell_calloc
#define realloc shell_realloc
#define free shell_free
#define exit shell_exit
#undef main
#define main COMBINED_MAIN
#define SDL_Init(f) 0
#define SDL_Quit() ((void)0)
#define SDL_GetBasePath shell_base_path
#ifdef __APPLE__                            /* the games' Alt + Enter is Cmd + Enter: Option is the fire key there */
#undef KMOD_ALT
#define KMOD_ALT KMOD_GUI
#endif
#define SDL_CreateWindow shell_create_window
#define SDL_CreateRenderer shell_create_renderer
#define SDL_DestroyWindow(w) ((void)(w))
#define SDL_DestroyRenderer(r) ((void)(r))
#endif
#endif
