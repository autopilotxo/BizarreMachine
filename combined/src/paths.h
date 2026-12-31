/* Where things are, and what is installed. Paths are UTF-8. */
#ifndef PATHS_H
#define PATHS_H
#include <stddef.h>
char *shell_base_path(void);                        /* the program's folder, with a / at the end; on a Mac the one the app is in. SDL_free it */
void path_in(char *out, size_t n, const char *name);        /* base path + name */
int  path_exists(const char *name);                         /* in that folder */
long long path_size(const char *name);                      /* -1 = not there */
int  shell_has(int what);                                   /* combined.h's HAS_... */
void path_launch(const char *program);                      /* starts ChaosEngine or ChaosEngineSetup, from the same folder */
#endif
