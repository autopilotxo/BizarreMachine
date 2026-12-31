/* The way into a game that is a library of its own (see ShellApi in combined.h). */
#include "combined.h"
#include "build.h"
const ShellApi *shell_api;
int COMBINED_MAIN(int, char **);
#ifdef _WIN32
__declspec(dllexport)
#else
__attribute__((visibility("default")))
#endif
int game_start(const ShellApi *a, int argc, char **argv) {
    static int used;                                /* every start needs a freshly loaded library */
    if (used) return GAME_USED;
    used = 1; shell_api = a;
    return COMBINED_MAIN(argc, argv);
}
