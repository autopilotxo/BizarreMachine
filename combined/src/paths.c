#include "combined.h"
#include "paths.h"
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#include <sys/wait.h>
#endif

/* The folder of the game files, settings and saved games: the program's own. On a Mac that is the one the app is in; in the
   build with the games inside (tools/build.sh) it may also be Library/Application Support/Chaos Engine in the home folder. */
#ifdef __APPLE__
#include <sys/stat.h>
static int there(const char *dir) {
    static const char *const names[] = { "engine", "chaos1_cd32", "chaos2_aga" };
    char p[1400]; struct stat st;
    for (int i = 0; i < 3; i++) { snprintf(p, sizeof p, "%s%s", dir, names[i]); if (stat(p, &st) == 0) return 1; }
    return 0;
}
#endif
char *shell_base_path(void) {
    char *b = SDL_GetBasePath();
#ifdef __APPLE__
    static char dir[1200];
    if (!dir[0] && b) {
        char lib[1200]; const char *home = getenv("HOME"), *app = strstr(b, ".app/Contents/");
        snprintf(dir, sizeof dir, "%s", b);
        if (app) { dir[app - b] = 0; char *s = strrchr(dir, '/'); if (s) s[1] = 0; }
        if (!there(dir) && home) {
            snprintf(lib, sizeof lib, "%s/Library/Application Support/Chaos Engine/", home);
            if (there(lib)) snprintf(dir, sizeof dir, "%s", lib);
            else SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "The Chaos Engine", strstr(b, "/AppTranslocation/") ?
                "macOS is running this from a temporary copy, so it can't see the files beside it.\n\nOpen Terminal, type xattr -cr and a space, drag the whole Chaos Engine folder into the window, and press Return. Then open it again." :
                "The files that belong to this program weren't found.\n\nKeep the app in the folder it came in.", NULL);
        }
    }
    SDL_free(b);
    return SDL_strdup(dir);
#else
    return b;
#endif
}
void path_in(char *out, size_t n, const char *name) {
    static char base[1200]; if (!base[0]) { char *b = shell_base_path(); snprintf(base, sizeof base, "%s", b ? b : "./"); SDL_free(b); }
    snprintf(out, n, "%s%s", base, name);
}
long long path_size(const char *name) {
    char p[1400]; path_in(p, sizeof p, name); SDL_RWops *f = SDL_RWFromFile(p, "rb"); if (!f) return -1;
    long long n = SDL_RWsize(f); SDL_RWclose(f); return n;
}
int path_exists(const char *name) { return path_size(name) >= 0; }
static int either(const char *a, const char *b) { return path_exists(a) || path_exists(b); }      /* (names as on the CD, or in small letters) */
int shell_has(int what) {
    switch (what) {
    case HAS_CE1:      return either("chaos1_cd32/ACHAOS", "chaos1_cd32/achaos");
    case HAS_CE2:      return path_exists("chaos2_aga/seven.bin");
    case HAS_CE1_OCS:  return path_exists("chaos_ocs/brigand.bin") && path_exists("chaos_ocs/sngarc/28.bin");
    case HAS_DOS_HUD:  return either("STATUS.GFX", "status.gfx");
    case HAS_CE2_A500: return path_exists("chaos2_ocs/seven.bin") && path_exists("chaos2_ocs/disk_3.dir");
    }
    return 0;
}

void path_launch(const char *program) {
    char p[1400];
#ifdef _WIN32
    char n[64]; wchar_t w[1400], d[1400]; snprintf(n, sizeof n, "%s.exe", program); path_in(p, sizeof p, n); MultiByteToWideChar(CP_UTF8, 0, p, -1, w, 1400);
    path_in(p, sizeof p, ""); MultiByteToWideChar(CP_UTF8, 0, p, -1, d, 1400);
    STARTUPINFOW si = { sizeof si }; PROCESS_INFORMATION pi;
    if (CreateProcessW(w, NULL, NULL, NULL, FALSE, 0, NULL, d, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
#else
    char n[64];
#ifdef __APPLE__
    snprintf(n, sizeof n, "%s.app", program);
#else
    snprintf(n, sizeof n, "%s", program);
#endif
    path_in(p, sizeof p, n);
    pid_t c = fork();
    if (!c) {
        if (fork()) _exit(0);                       /* (so that nobody has to wait for it) */
        setsid();
#ifdef __APPLE__
        execl("/usr/bin/open", "open", p, (char *)NULL);
#else
        execl(p, p, (char *)NULL);
#endif
        _exit(127);
    }
    if (c > 0) waitpid(c, NULL, 0);
#endif
}
