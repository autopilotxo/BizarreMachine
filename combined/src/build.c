/* See build.h. The files of the "engine" folder: combined.h and game_lib.c, ceN/src (the port's code), maps (what
   translate.c needs to know about each program), sdl (headers, and what to link with), zig (the compiler). The results
   go to the "build" folder: ce1 and ce2 libraries, and ceN.txt, which says what each was made from. */
#include <SDL.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "build.h"
#include "combined.h"
#include "paths.h"
#include "ui.h"
#include "rnc.h"
#include "translate.h"
#ifdef _WIN32
#include <windows.h>
#define LIB_EXT ".dll"
#define ZIG "engine/zig/zig.exe"
#define TARGET "x86_64-windows-gnu"
#else
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#define ZIG "engine/zig/zig"
#ifdef __APPLE__
#define LIB_EXT ".dylib"
#ifdef __aarch64__
#define TARGET "aarch64-macos.11.0"
#else
#define TARGET "x86_64-macos.11.0"
#endif
#else
#define LIB_EXT ".so"
#ifdef __aarch64__
#define TARGET "aarch64-linux-gnu.2.28"
#else
#define TARGET "x86_64-linux-gnu.2.28"
#endif
#endif
#endif
#define VERSION "2"                                 /* changes with every release whose games must be made again */

/* ---- files and processes ---- */
#define P 1400
static const char *in(char *b, const char *fmt, ...) {              /* a path in the program's folder */
    char n[P]; va_list v; va_start(v, fmt); vsnprintf(n, sizeof n, fmt, v); va_end(v); path_in(b, P, n); return b;
}
#ifdef _WIN32
static wchar_t *wide(const char *s, wchar_t *b, int n) { MultiByteToWideChar(CP_UTF8, 0, s, -1, b, n); b[n - 1] = 0; return b; }
static void make_dir(const char *p) { wchar_t w[P]; CreateDirectoryW(wide(p, w, P), NULL); }
static void remove_file(const char *p) { wchar_t w[P]; DeleteFileW(wide(p, w, P)); }
static int move_file(const char *a, const char *b) { wchar_t x[P], y[P]; return MoveFileExW(wide(a, x, P), wide(b, y, P), MOVEFILE_REPLACE_EXISTING) ? 0 : -1; }
static void remove_tree(const char *p) {
    char q[P + 300], n[800]; wchar_t w[P + 300]; WIN32_FIND_DATAW d; snprintf(q, sizeof q, "%s/*", p); HANDLE h = FindFirstFileW(wide(q, w, P + 300), &d);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            WideCharToMultiByte(CP_UTF8, 0, d.cFileName, -1, n, sizeof n, NULL, NULL); if (!strcmp(n, ".") || !strcmp(n, "..")) continue;
            snprintf(q, sizeof q, "%s/%s", p, n);
            if ((d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) remove_tree(q); else DeleteFileW(wide(q, w, P + 300));
        } while (FindNextFileW(h, &d));
        FindClose(h);
    }
    RemoveDirectoryW(wide(p, w, P + 300));
}
/* runs a program (no console window), its output to `log`; returns its exit code */
static int run(char *const *argv, const char *log) {
    size_t cap = 1; for (int i = 0; argv[i]; i++) cap += strlen(argv[i]) * 2 + 4;
    char *c = malloc(cap), *q = c; wchar_t *w = malloc(cap * sizeof *w), l[P]; DWORD code = 1; if (!c || !w) return -1;
    for (int i = 0; argv[i]; i++) { if (i) *q++ = ' '; *q++ = '"'; for (const char *s = argv[i]; *s; s++) *q++ = *s; *q++ = '"'; }     /* (none has a quote or ends in \) */
    *q = 0; wide(c, w, (int)cap);
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE }; HANDLE h = CreateFileW(wide(log, l, P), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_ALWAYS, 0, NULL);
    STARTUPINFOW si = { sizeof si }; PROCESS_INFORMATION pi; si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = si.hStdError = h; si.hStdInput = NULL;
    if (CreateProcessW(NULL, w, NULL, NULL, TRUE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, NULL, NULL, &si, &pi)) { WaitForSingleObject(pi.hProcess, INFINITE); GetExitCodeProcess(pi.hProcess, &code); CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
    else code = 9999;
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    free(c); free(w); return (int)code;
}
static void set_env(const char *k, const char *v) { wchar_t a[64], b[P]; SetEnvironmentVariableW(wide(k, a, 64), wide(v, b, P)); }
#else
static void make_dir(const char *p) { mkdir(p, 0777); }
static void remove_file(const char *p) { unlink(p); }
static int move_file(const char *a, const char *b) { return rename(a, b); }
static void remove_tree(const char *p) {
    DIR *d = opendir(p); struct dirent *e; char q[P + 300]; struct stat s;
    while (d && (e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        snprintf(q, sizeof q, "%s/%s", p, e->d_name); if (lstat(q, &s) == 0 && S_ISDIR(s.st_mode)) remove_tree(q); else unlink(q);
    }
    if (d) closedir(d);
    rmdir(p);
}
static int run(char *const *argv, const char *log) {
    pid_t c = fork(); int st;
    if (!c) {
        int h = open(log, O_WRONLY | O_CREAT | O_APPEND, 0666); if (h >= 0) { dup2(h, 1); dup2(h, 2); }
        int z = open("/dev/null", O_RDONLY); if (z >= 0) dup2(z, 0);
        if (nice(5)) { }
        execv(argv[0], argv); _exit(127);
    }
    if (c < 0) return -1;
    while (waitpid(c, &st, 0) < 0) if (errno != EINTR) return -1;
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
static void set_env(const char *k, const char *v) { setenv(k, v, 1); }
#endif
static unsigned char *load(const char *path, size_t *n) {
    SDL_RWops *f = SDL_RWFromFile(path, "rb"); if (!f) return NULL;
    Sint64 s = SDL_RWsize(f); unsigned char *b = s >= 0 && s < (64 << 20) ? malloc((size_t)s + 1) : NULL;
    if (b && SDL_RWread(f, b, 1, (size_t)s) != (size_t)s) { free(b); b = NULL; }
    SDL_RWclose(f); if (b) { b[s] = 0; *n = (size_t)s; }
    return b;
}
static int store(const char *path, const void *b, size_t n) { SDL_RWops *f = SDL_RWFromFile(path, "wb"); if (!f) return -1; size_t w = SDL_RWwrite(f, b, 1, n); return SDL_RWclose(f) || w != n ? -1 : 0; }

/* ---- making a game ---- */
static const char *const game_name[3] = { "", "The Chaos Engine", "The Chaos Engine 2" };
static int game; static SDL_atomic_t next, done, failed, stop, over; static int njobs;
typedef struct { char src[P], obj[P]; int gen, a500; } Compile;
static Compile *jobs; static char message[1200]; static SDL_mutex *lock; static char stage[100];

static void failure(const char *fmt, ...) {
    SDL_LockMutex(lock);
    if (!SDL_AtomicGet(&failed)) { va_list v; va_start(v, fmt); vsnprintf(message, sizeof message, fmt, v); va_end(v); SDL_AtomicSet(&failed, 1); }
    SDL_UnlockMutex(lock);
}
static void say(const char *s) { SDL_LockMutex(lock); snprintf(stage, sizeof stage, "%s", s); SDL_UnlockMutex(lock); }
static void compile(const Compile *c) {
    char zig[P], i1[P + 4], i2[P + 4], i3[P + 4], i4[P + 4], i5[P + 4], inc[P], log[P], g[32], m[40], p[P]; char *a[48]; int n = 0;
    snprintf(i1, sizeof i1, "-I%s", in(p, "engine/ce%d/src", game)); snprintf(i2, sizeof i2, "-I%s", in(p, "build/ce%d/%s", game, c->a500 ? "gen_ocs" : "gen")); snprintf(i3, sizeof i3, "-I%s", in(p, "engine/sdl/include"));
    snprintf(i4, sizeof i4, "-I%s", in(p, "engine")); snprintf(i5, sizeof i5, "-I%s", in(p, "build/ce%d", game));
    snprintf(g, sizeof g, "-DGAME=%d", game); snprintf(m, sizeof m, "-DCOMBINED_MAIN=ce%d_main", game); in(inc, "engine/combined.h");
    const char *base[] = { in(zig, ZIG), "cc", "-target", TARGET, "-mcpu=baseline", "-std=gnu99", "-O2", "-g0", "-w", "-fPIC", "-fvisibility=hidden", "-fno-strict-aliasing", "-fno-sanitize=undefined", "-fno-stack-protector", "-DNDEBUG", i1, i2 };
    for (size_t k = 0; k < sizeof base / sizeof *base; k++) a[n++] = (char *)base[k];
    if (!c->gen) { const char *more[] = { "-DCOMBINED", "-DGAME_LIB", g, m, i3, i4, i5, "-include", inc }; for (size_t k = 0; k < sizeof more / sizeof *more; k++) a[n++] = (char *)more[k]; }
    a[n++] = "-c"; a[n++] = (char *)c->src; a[n++] = "-o"; a[n++] = (char *)c->obj; a[n] = NULL;
#ifdef _WIN32
    for (int k = 0; k < n; k++) if (!strcmp(a[k], "-fPIC")) { memmove(a + k, a + k + 1, (size_t)(n - k) * sizeof *a); n--; break; }
#endif
    int r = run(a, in(log, "build/log.txt"));
    if (r == 127 || r == 9999) failure("The compiler that comes with the program (engine/zig) didn't start.\n\nIf you moved or deleted parts of the folder, unpack the download again. A virus scanner may also be holding it back.");
    else if (r) failure("A part of the game couldn't be compiled (%s).\n\nWhat the compiler said is in build/log.txt.", strrchr(c->src, '/') + 1);
}
static int worker(void *u) {
    (void)u;
    for (;;) { int k = SDL_AtomicAdd(&next, 1); if (k >= njobs || SDL_AtomicGet(&failed) || SDL_AtomicGet(&stop)) return 0; compile(&jobs[k]); SDL_AtomicAdd(&done, 1); }
}
static void add(int gen, int a500, const char *src) {
    jobs = realloc(jobs, sizeof *jobs * (size_t)(njobs + 1)); Compile *c = &jobs[njobs]; c->gen = gen; c->a500 = a500; snprintf(c->src, sizeof c->src, "%s", src); in(c->obj, "build/ce%d/obj/%03d.o", game, njobs); njobs++;
}
static const char *program_of(int g, int a500, char *b) {
    if (g == 2) return in(b, a500 ? "chaos2_ocs/seven.bin" : "chaos2_aga/seven.bin");
    return in(b, path_exists("chaos1_cd32/ACHAOS") ? "chaos1_cd32/ACHAOS" : "chaos1_cd32/achaos");
}
static int translate_one(int a500) {
    char p[P], map[P], out[P], err[400]; size_t n; unsigned char *b = load(program_of(game, a500, p), &n);
    if (!b) { failure("Can't read %s.", p); return -1; }
    make_dir(in(out, "build/ce%d/%s", game, a500 ? "gen_ocs" : "gen"));
    int r = translate(b, n, in(map, "engine/maps/%s.map", game == 1 ? "ce1" : a500 ? "ce2_a500" : "ce2"), out, err, sizeof err); free(b);
    if (r) { failure("%s can't be used:\n%s.\n\nRun setup again with another copy of the game.", p, err); return -1; }
    for (int k = 0; k < 99; k++) { char f[P], nm[64]; snprintf(nm, sizeof nm, "build/ce%d/%s/code_%02d.c", game, a500 ? "gen_ocs" : "gen", k); if (!path_exists(nm)) break; add(1, a500, in(f, "%s", nm)); }
    in(p, "build/ce%d/%s/dispatch_table.c", game, a500 ? "gen_ocs" : "gen"); add(1, a500, p);
    return 0;
}
static void stamp_of(int g, char *s, size_t n) {
    unsigned crc[2] = { 0, 0 }; int a500 = g == 2 && shell_has(HAS_CE2_A500);
    for (int k = 0; k <= a500; k++) { char p[P]; size_t m; unsigned char *b = load(program_of(g, k, p), &m); if (b) crc[k] = rnc_crc16(b, m) | (unsigned)m << 16; free(b); }
    snprintf(s, n, "%s %s %08X %08X\n", VERSION, TARGET, crc[0], crc[1]);
}
static void link_game(void) {
    char zig[P], out[P], sdl[P], log[P]; char **a = malloc(sizeof *a * (size_t)(njobs + 24)); int n = 0; if (!a) return;
    const char *base[] = { in(zig, ZIG), "cc", "-target", TARGET, "-mcpu=baseline", "-O2", "-shared", "-s", "-o", in(out, "build/ce%d.new", game) };
    for (size_t k = 0; k < sizeof base / sizeof *base; k++) a[n++] = (char *)base[k];
    for (int k = 0; k < njobs; k++) a[n++] = jobs[k].obj;
#ifdef _WIN32
    a[n++] = (char *)in(sdl, "engine/sdl/libSDL2.dll.a");
#elif defined(__APPLE__)
    a[n++] = (char *)in(sdl, "engine/sdl/SDL2.tbd");
#else
    a[n++] = (char *)in(sdl, "lib/libSDL2-2.0.so.0"); a[n++] = "-lm";
#endif
    a[n] = NULL;
    if (run(a, in(log, "build/log.txt"))) failure("The game couldn't be put together.\n\nWhat the compiler said is in build/log.txt.");
    free(a);
}
static int make(void *u) {
    (void)u; char p[P], q[P], s[200]; int a500 = game == 2 && shell_has(HAS_CE2_A500);
    SDL_Thread *t[64]; int nt = SDL_GetCPUCount(), mem = SDL_GetSystemRAM() / 500; if (nt > mem) nt = mem; if (nt > 64) nt = 64; if (nt < 1) nt = 1;
    make_dir(in(p, "build")); remove_file(in(p, "build/log.txt")); remove_file(in(p, "build/ce%d.txt", game)); remove_tree(in(p, "build/ce%d", game));
    make_dir(p); make_dir(in(p, "build/ce%d/obj", game)); make_dir(in(p, "build/cache"));
    if (store(in(p, "build/ce%d/test", game), "x", 1)) { failure("The program can't write into its own folder.\n\nMove the whole folder somewhere else, for example to your documents or games folder."); goto end; }
#ifdef __APPLE__
    { char *x[] = { "/usr/bin/xattr", "-dr", "com.apple.quarantine", (char *)in(q, "engine"), NULL }; char l[P]; run(x, in(l, "build/ce%d/xattr.txt", game)); }      /* else macOS won't start the compiler */
#endif
#ifndef _WIN32
    chmod(in(p, ZIG), 0755);
#endif
    set_env("ZIG_GLOBAL_CACHE_DIR", in(p, "build/cache")); set_env("ZIG_LOCAL_CACHE_DIR", p);
    say("Translating the game's program");
    if (translate_one(0) || (a500 && translate_one(1))) goto end;
    if (game == 2 && !a500) { in(p, "build/ce2/no_a500.c"); const char *c = "#include \"m68k.h\"\nconst DispatchEntry o_table[1] = { { 0 } }; const int o_count = 0;\n"; store(p, c, strlen(c)); add(1, 0, p); }
    { size_t n; char *l = (char *)load(in(p, "engine/ce%d/files.txt", game), &n); if (!l) { failure("Parts of the program are missing (the engine folder). Unpack the download again."); goto end; }
      for (char *w = strtok(l, " \r\n"); w; w = strtok(NULL, " \r\n")) add(0, 0, in(p, "engine/ce%d/src/%s", game, w));
      free(l); add(0, 0, in(p, "engine/game_lib.c")); }
    say("Compiling");
    for (int k = 0; k < nt; k++) t[k] = SDL_CreateThread(worker, "compile", NULL);
    for (int k = 0; k < nt; k++) SDL_WaitThread(t[k], NULL);
    if (SDL_AtomicGet(&failed) || SDL_AtomicGet(&stop)) goto end;
    say("Putting it together"); link_game();
    if (SDL_AtomicGet(&failed) || SDL_AtomicGet(&stop)) goto end;
    if (move_file(in(p, "build/ce%d.new", game), in(q, "build/ce%d" LIB_EXT, game))) { failure("Can't write %s.", q); goto end; }
    stamp_of(game, s, sizeof s); store(in(p, "build/ce%d.txt", game), s, strlen(s));
    remove_tree(in(p, "build/ce%d", game)); remove_tree(in(p, "build/cache"));
end:
    SDL_AtomicSet(&over, 1); return 0;
}

int build_copy(int g, char *path, unsigned long long n) {
    char p[P]; size_t m; static int k; unsigned char *b = load(in(p, "build/ce%d" LIB_EXT, g), &m); if (!b) return 0;
    in(p, "build/ce%d_%d" LIB_EXT, g, k++ & 1); remove_file(p); int r = store(p, b, m); free(b); snprintf(path, (size_t)n, "%s", p); return !r;
}
void build_forget(int g) { char p[P]; remove_file(in(p, "build/ce%d.txt", g)); }

int build_game(int g, SDL_Window *w, SDL_Renderer *r, char *path, unsigned long long n) {
    char want[200], p[P], nm[64]; size_t m; stamp_of(g, want, sizeof want); snprintf(nm, sizeof nm, "build/ce%d" LIB_EXT, g); path_in(path, (size_t)n, nm);
    char *have = (char *)load(in(p, "build/ce%d.txt", g), &m); int ok = have && !strcmp(have, want) && path_exists(nm); free(have);
    if (ok) return 1;
    game = g; njobs = 0; jobs = NULL; message[0] = 0; if (!lock) lock = SDL_CreateMutex();
    SDL_AtomicSet(&next, 0); SDL_AtomicSet(&done, 0); SDL_AtomicSet(&failed, 0); SDL_AtomicSet(&stop, 0); SDL_AtomicSet(&over, 0); say("Starting");
    ui_open(w, r); SDL_SetWindowTitle(w, game_name[g]);
    SDL_Thread *t = SDL_CreateThread(make, "build", NULL); Uint32 t0 = SDL_GetTicks(); double shown = 0; const char *shot = getenv("CHAOS_BUILDSHOT");
    while (!SDL_AtomicGet(&over)) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) if (e.type == SDL_QUIT || (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE)) SDL_AtomicSet(&stop, 1);
        char s[100], b[160]; SDL_LockMutex(lock); snprintf(s, sizeof s, "%s", stage); SDL_UnlockMutex(lock);
        int d = SDL_AtomicGet(&done), all = !strcmp(s, "Compiling") || !strcmp(s, "Putting it together") ? njobs : 0;
        double part = all ? 0.03 + 0.9 * d / all : 0.02; shown += (part - shown) * 0.1;
        ui_begin(860, 480, 0xFF000000u);
        ui_panel(110, 90, 640, 290); ui_icon(0, 142, 116, 92);
        ui_text(UI_TITLE, 32, 254, 156, UI_LEFT, UI_GOLD, game_name[g]);
        ui_text(UI_TEXT, 17, 254, 186, UI_LEFT, UI_PALE, "Making the game for this computer, from your own copy.");
        ui_bar(142, 236, 576, 20, shown);
        if (SDL_AtomicGet(&stop)) snprintf(b, sizeof b, "Stopping\xE2\x80\xA6"); else if (all && d < all) snprintf(b, sizeof b, "Part %d of %d", d + 1, all); else snprintf(b, sizeof b, "%s\xE2\x80\xA6", s);
        ui_text(UI_BOLD, 17, 142, 288, UI_LEFT, UI_PALE, b);
        Uint32 el = (SDL_GetTicks() - t0) / 1000;
        if (all && d > 3 && d < all) { int left = (int)((double)el * (all - d) / d) + 5; if (left < 60) snprintf(b, sizeof b, "Less than a minute left"); else snprintf(b, sizeof b, "About %d minutes left", (left + 59) / 60); ui_text(UI_TEXT, 17, 718, 288, UI_RIGHT, UI_DIM, b); }
        ui_text(UI_TEXT, 15, 142, 340, UI_LEFT, UI_DIM, "This happens once. Next time the game starts at once.");
        if (shot && d == all / 2 && all) { ui_shot(shot); shot = NULL; }
        ui_end(); SDL_Delay(30);
    }
    SDL_WaitThread(t, NULL); ui_close(); free(jobs); jobs = NULL;
    if (SDL_AtomicGet(&stop)) return 0;
    if (SDL_AtomicGet(&failed)) { fprintf(stderr, "%s\n", message); if (!getenv("CHAOS_NOBOX")) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, game_name[g], message, w); return 0; }
    SDL_FlushEvents(SDL_KEYDOWN, SDL_KEYUP);
    return 1;
}
