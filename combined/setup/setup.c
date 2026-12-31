/* ChaosEngine Setup: takes the game files out of the player's own disc images, floppy images and DOS version, and puts them
   where the program looks for them (its own folder). extract.c knows the formats, this is the window. */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "combined.h"
#include "paths.h"
#include "ui.h"
#include "extract.h"
#include "dialog.h"
#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

#define VW 900.f
#define VH 744.f
enum { I_CE1, I_MUSIC, I_OCS1, I_HUD, I_CE2, I_OCS2, I_COUNT };
static const struct { const char *name; int first, disks; } item[I_COUNT] = {
    { "CD32 version (required)", SRC_CD, 1 }, { "CD music", SRC_CD, 1 }, { "OCS/ECS version", SRC_CE1_DISK1, 2 }, { "DOS status display", SRC_DOS, 1 },
    { "AGA version (required)", SRC_AGA_DISK1, 3 }, { "OCS/ECS version", SRC_OCS_DISK1, 3 } };
/* each file has a path of its own: what its box says while it is empty, the title of its "open" window, and its name in messages */
static const struct { const char *label, *empty, *choose, *is; } slot[SRC_COUNT] = {
    [SRC_CD]        = { "Disc",   "BIN/CUE or ISO image", "Choose the CD32 disc image of The Chaos Engine", "the CD32 disc" },
    [SRC_CE1_DISK1] = { "Disk 1", "IPF or ADF image", "Choose Amiga disk 1 of The Chaos Engine", "The Chaos Engine, OCS/ECS disk 1" },
    [SRC_CE1_DISK2] = { "Disk 2", "IPF or ADF image", "Choose Amiga disk 2 of The Chaos Engine", "The Chaos Engine, OCS/ECS disk 2" },
    [SRC_DOS]       = { "File",   "CHAOS.DAT", "Choose CHAOS.DAT from the DOS version", "the DOS version's CHAOS.DAT" },
    [SRC_AGA_DISK1] = { "Disk 1", "IPF or ADF image", "Choose AGA disk 1 of The Chaos Engine 2", "The Chaos Engine 2, AGA disk 1" },
    [SRC_AGA_DISK2] = { "Disk 2", "IPF or ADF image", "Choose AGA disk 2 of The Chaos Engine 2", "The Chaos Engine 2, AGA disk 2" },
    [SRC_AGA_DISK3] = { "Disk 3", "IPF or ADF image", "Choose AGA disk 3 of The Chaos Engine 2", "The Chaos Engine 2, AGA disk 3" },
    [SRC_OCS_DISK1] = { "Disk 1", "IPF or ADF image", "Choose OCS/ECS disk 1 of The Chaos Engine 2", "The Chaos Engine 2, OCS/ECS disk 1" },
    [SRC_OCS_DISK2] = { "Disk 2", "IPF or ADF image", "Choose OCS/ECS disk 2 of The Chaos Engine 2", "The Chaos Engine 2, OCS/ECS disk 2" },
    [SRC_OCS_DISK3] = { "Disk 3", "IPF or ADF image", "Choose OCS/ECS disk 3 of The Chaos Engine 2", "The Chaos Engine 2, OCS/ECS disk 3" } };

static char *source[SRC_COUNT];                     /* what was chosen; written by the finder thread under `lock` */
static SDL_mutex *lock; static char note[500]; static int note_bad;
static int installed[I_COUNT], tracks;              /* tracks: CD music tracks of the chosen image, 0 = none */
static SDL_atomic_t finding, working, finished; static volatile int stop;
static Job job[I_COUNT]; static int state[I_COUNT];  /* 0 idle, 1 waiting, 2 running, 3 done, 4 failed */

static void say(int bad, const char *s) { SDL_LockMutex(lock); snprintf(note, sizeof note, "%s", s); note_bad = bad; SDL_UnlockMutex(lock); }
static int music_there(void) { int n = 0; for (int t = 2; t <= 14; t++) { char f[40]; snprintf(f, sizeof f, "music/Track%02d.ogg", t); n += path_exists(f); } return n; }
static void look(void) {                            /* what is there already */
    installed[I_CE1] = shell_has(HAS_CE1); installed[I_MUSIC] = music_there() == 13; installed[I_OCS1] = shell_has(HAS_CE1_OCS);
    installed[I_HUD] = shell_has(HAS_DOS_HUD); installed[I_CE2] = shell_has(HAS_CE2); installed[I_OCS2] = shell_has(HAS_CE2_A500);
}

/* ---- finding the files: chosen or dropped files and folders ---- */
static int found, wanted;                           /* wanted: the box a single file was chosen for, 0 = whatever there is */
static int other;                                   /* the file chosen for it was this one instead */
static void take(int kind, const char *path) {
    SDL_LockMutex(lock);
    int better = !source[kind] || kind != SRC_CD || wanted;   /* a disc image with music is preferred, unless it was chosen by hand */
    int audio = 0;
    if (kind == SRC_CD) { Disc *d = malloc(sizeof *d); char e[200]; if (d && !disc_open(path, d, e, sizeof e)) audio = disc_audio_tracks(d); free(d); if (audio > tracks) better = 1; }
    if (better) { free(source[kind]); source[kind] = SDL_strdup(path); if (kind == SRC_CD) tracks = audio; }
    found++; SDL_UnlockMutex(lock);
}
static int ends(const char *s, const char *e) { size_t n = strlen(s), m = strlen(e); return n >= m && !SDL_strcasecmp(s + n - m, e); }
static int is_dir(const char *p) {
#ifdef _WIN32
    wchar_t w[2048]; MultiByteToWideChar(CP_UTF8, 0, p, -1, w, 2048); DWORD a = GetFileAttributesW(w); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat s; return stat(p, &s) == 0 && S_ISDIR(s.st_mode);
#endif
}
static void one_file(const char *p, char *err, size_t errn) {       /* a disc image without its cue sheet: is there one beside it? */
    int k = identify(p, err, errn); if (!k) return;
    if (wanted && k != wanted) other = k;
    take(k, p);
}
static void walk(const char *dir, int depth, int only_cue);
static void entry(const char *dir, const char *name, int depth, int only_cue) {
    if (name[0] == '.' || stop) return;
    char p[2048], e[400]; size_t n = strlen(dir); snprintf(p, sizeof p, "%s%s%s", dir, n && (dir[n - 1] == '/' || dir[n - 1] == '\\') ? "" : "/", name);
    if (is_dir(p)) { if (depth > 0) walk(p, depth - 1, only_cue); return; }
    if (ends(p, ".cue") || (!only_cue && (ends(p, ".ipf") || ends(p, ".adf") || ends(p, ".iso") || ends(p, ".img") || ends(p, "CHAOS.DAT") || (ends(p, ".bin") && !strstr(name, "(Track "))))) one_file(p, e, sizeof e);
}
static void walk(const char *dir, int depth, int only_cue) {
#ifdef _WIN32
    char q[2100], n[800]; wchar_t w[2100]; WIN32_FIND_DATAW d; snprintf(q, sizeof q, "%s\\*", dir); MultiByteToWideChar(CP_UTF8, 0, q, -1, w, 2100); HANDLE h = FindFirstFileW(w, &d);
    if (h == INVALID_HANDLE_VALUE) return;
    do { if (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue; WideCharToMultiByte(CP_UTF8, 0, d.cFileName, -1, n, sizeof n, NULL, NULL); entry(dir, n, depth, only_cue); } while (FindNextFileW(h, &d));
    FindClose(h);
#else
    DIR *d = opendir(dir); struct dirent *e; if (!d) return;
    while ((e = readdir(d))) entry(dir, e->d_name, depth, only_cue);
    closedir(d);
#endif
}
static int finder(void *u) {                        /* paths, one per line */
    char *all = u, err[400] = "", last[400] = ""; int n = 0; found = other = 0;
    for (char *p = strtok(all, "\r\n"); p; p = strtok(NULL, "\r\n")) {
        size_t l = strlen(p); n++;
        if (is_dir(p)) { if (l > 1 && (p[l - 1] == '/' || p[l - 1] == '\\')) p[l - 1] = 0; walk(p, 5, 0); continue; }
        err[0] = 0; one_file(p, err, sizeof err); if (err[0]) snprintf(last, sizeof last, "%s", err);
        if (ends(p, ".bin") || ends(p, ".iso") || ends(p, ".img")) { char d[2048]; snprintf(d, sizeof d, "%s", p); char *a = strrchr(d, '/'), *b = strrchr(d, '\\'); if (b > a) a = b; if (a) { *a = 0; walk(d, 0, 1); } }
    }
    if (last[0]) say(1, last); else if (!found) say(1, n == 1 ? "Nothing the games need was found there." : "None of these files belong to the games."); else if (other) { char m[300]; snprintf(m, sizeof m, "That file is %s, so it was put in that box.", slot[other].is); say(0, m); } else say(0, "");
    wanted = 0; free(all); SDL_AtomicSet(&finding, 0); return 0;
}
static void find(char *paths) { if (!paths) return; if (SDL_AtomicGet(&working) || !SDL_AtomicCAS(&finding, 0, 1)) { free(paths); return; } SDL_DetachThread(SDL_CreateThread(finder, "find", paths)); }

static SDL_atomic_t asking; static int ask_kind;    /* a SRC_ number, or -1: a folder */
static int ask(void *u) {
    (void)u; char *out = NULL; int f = ask_kind < 0;
    if (!dialog_open(f ? DIALOG_FOLDER : DIALOG_FILE, f ? "Choose a folder to search for the disc and disk images" : slot[ask_kind].choose, &out)) say(1, "This system has no file window. Drop the files or a folder onto this window instead.");
    SDL_AtomicSet(&asking, 0); if (out) { wanted = f ? 0 : ask_kind; find(out); } return 0;
}
static void ask_for(int kind) { if (SDL_AtomicGet(&working) || SDL_AtomicGet(&finding) || !SDL_AtomicCAS(&asking, 0, 1)) return; ask_kind = kind; SDL_DetachThread(SDL_CreateThread(ask, "ask", NULL)); }
static void forget(int kind) { SDL_LockMutex(lock); free(source[kind]); source[kind] = NULL; if (kind == SRC_CD) tracks = 0; SDL_UnlockMutex(lock); say(0, ""); }

/* ---- doing it ---- */
static int chosen(int i) {                          /* disks chosen */
    int n = 0; for (int k = 0; k < item[i].disks; k++) n += source[item[i].first + k] != NULL;
    return i == I_MUSIC && !tracks ? 0 : n;
}
static int ready(int i) { return !installed[i] && chosen(i) == item[i].disks; }
static SDL_atomic_t next_track;
static struct { Disc d; Job j[100]; int list[100], n; } mus;
static int music_worker(void *u) {
    (void)u; char f[40], p[1400];
    for (;;) {
        int k = SDL_AtomicAdd(&next_track, 1); if (k >= mus.n || stop) return 0;
        snprintf(f, sizeof f, "music/Track%02d.ogg", mus.list[k]); path_in(p, sizeof p, f);
        if (path_exists(f)) { mus.j[k].done = 1; continue; }
        if (extract_music_track(&mus.d, mus.list[k], p, &mus.j[k])) return 0;
    }
}
static int music(Job *j) {
    char p[1400]; path_in(p, sizeof p, "music"); memset(&mus, 0, sizeof mus); SDL_AtomicSet(&next_track, 0);
    if (disc_open(source[SRC_CD], &mus.d, j->err, sizeof j->err)) return -1;
    if (x_mkdir(p)) { snprintf(j->err, sizeof j->err, "Can't make the music folder"); return -1; }
    for (int i = 0; i < mus.d.n; i++) if (mus.d.t[i].audio) { mus.j[mus.n].stop = &stop; mus.list[mus.n++] = mus.d.t[i].number; }
    int nt = SDL_GetCPUCount(); if (nt > mus.n) nt = mus.n; if (nt < 1) nt = 1;
    SDL_Thread *t[100]; SDL_atomic_t left; (void)left;
    for (int k = 0; k < nt; k++) t[k] = SDL_CreateThread(music_worker, "music", NULL);
    for (;;) { double s = 0; for (int k = 0; k < mus.n; k++) s += mus.j[k].done; j->done = mus.n ? s / mus.n : 1; int bad = stop; for (int k = 0; k < mus.n; k++) if (mus.j[k].err[0]) bad = 1; if (bad || s >= mus.n - 1e-9) break; SDL_Delay(50); }
    for (int k = 0; k < nt; k++) SDL_WaitThread(t[k], NULL);
    for (int k = 0; k < mus.n; k++) if (mus.j[k].err[0]) { snprintf(j->err, sizeof j->err, "%s", mus.j[k].err); return -1; }
    return stop ? -1 : 0;
}
static int work(void *u) {
    (void)u; int bad = 0, any = 0;
    for (int i = 0; i < I_COUNT && !stop; i++) {
        if (state[i] != 1) continue;
        char o[1400]; Job *j = &job[i]; const char *const *src = (const char *const *)&source[item[i].first]; int r = -1; state[i] = 2; any = 1;
        switch (i) {
        case I_CE1:   path_in(o, sizeof o, "chaos1_cd32"); r = extract_cd(src[0], o, j); break;
        case I_MUSIC: r = music(j); break;
        case I_OCS1:  path_in(o, sizeof o, "chaos_ocs"); r = extract_ce1_disks(src, o, j); break;
        case I_HUD:   path_in(o, sizeof o, "STATUS.GFX"); r = extract_dos(src[0], o, j); break;
        case I_CE2:   path_in(o, sizeof o, "chaos2_aga"); r = extract_ce2_disks(src, o, j); break;
        case I_OCS2:  path_in(o, sizeof o, "chaos2_ocs"); r = extract_ce2_disks(src, o, j); break;
        }
        state[i] = r ? 4 : 3; if (r) { bad = 1; if (!stop) say(1, j->err); }
    }
    look();
    if (!bad && any) say(0, installed[I_CE1] || installed[I_CE2] ? "Done. The first start of a game takes a minute or two: it is compiled for this computer." : "Done. You also need one of the games itself.");
    SDL_AtomicSet(&working, 0); SDL_AtomicSet(&finished, 1); return 0;
}
static int pending(void) { int n = 0; for (int i = 0; i < I_COUNT; i++) n += ready(i); return n; }
static void begin(void) {
    if (SDL_AtomicGet(&working) || SDL_AtomicGet(&finding) || !pending()) return;
    SDL_LockMutex(lock); for (int i = 0; i < I_COUNT; i++) { memset(&job[i], 0, sizeof job[i]); job[i].stop = &stop; state[i] = ready(i) ? 1 : 0; } SDL_UnlockMutex(lock);
    say(0, ""); SDL_AtomicSet(&working, 1); SDL_DetachThread(SDL_CreateThread(work, "work", NULL));
}

/* ---- the window ---- */
static float mx, my; static int clicked;
static int button(float x, float y, float w, float h, const char *s, int kind, int on) {        /* kind 1 = the main one */
    int over = on && mx >= x && mx < x + w && my >= y && my < y + h;
    ui_box(x, y, w, h, h / 2, !on ? 0xFF12352Eu : kind ? (over ? 0xFF2AD43Au : 0xFF14A322u) : over ? 0xFFBF5F00u : UI_BRASS);
    ui_frame(x, y, w, h, h / 2, 1.4f, !on ? 0xFF2A5A50u : kind ? 0xFFA8F0A0u : UI_EDGE);
    ui_text(UI_BOLD, kind ? 19 : 15, x + w / 2, y + h / 2 + (kind ? 6.5f : 5), UI_CENTRE, !on ? 0xFF5F7F76u : kind ? 0xFF03210Au : UI_PALE, s);
    return over && clicked;
}
static void tail(float size, float w, const char *path, char *s, size_t n) {   /* the end of a path that is too long for its box */
    snprintf(s, n, "%s", path); if (ui_width(UI_TEXT, size, s) <= w) return;
    const char *p = path;
    while (*p) { do p++; while ((*p & 0xC0) == 0x80); snprintf(s, n, "\xE2\x80\xA6%s", p); if (ui_width(UI_TEXT, size, s) <= w) return; }
}
#define ROW 36.f
static float row(int i, float y) {                  /* an item: a line for each of its files. Returns where the next one starts */
    char s[1400]; int busy = SDL_AtomicGet(&working), idle = !busy && !SDL_AtomicGet(&finding), got = chosen(i), lamp = installed[i] ? 1 : got == item[i].disks ? 2 : 0;
    ui_lamp(56, y + 14, lamp); ui_text(UI_BOLD, 17, 78, y + 20, UI_LEFT, UI_PALE, item[i].name);
    if (item[i].disks > 1 && !installed[i] && got && got < item[i].disks) ui_text(UI_TEXT, 14, 78, y + 40, UI_LEFT, UI_GOLD, "All its disks are needed");
    for (int k = 0; k < item[i].disks; k++, y += ROW) {
        int kind = item[i].first + k, own = i != I_MUSIC; SDL_LockMutex(lock); int have = own && source[kind] != NULL; Uint32 c = UI_DIM;
        if (own) ui_text(UI_TEXT, 15, 300, y + 19, UI_LEFT, UI_DIM, slot[kind].label);
        if (installed[i]) { snprintf(s, sizeof s, "Installed"); c = UI_LIT; }
        else if (state[i] == 1) snprintf(s, sizeof s, "Waiting");
        else if (state[i] == 4) { snprintf(s, sizeof s, "Didn't work"); c = UI_RED; }
        else if (!own) { snprintf(s, sizeof s, !source[SRC_CD] ? "Comes from the disc image, if it is a BIN/CUE" : tracks ? "Found, %d tracks" : "No music in this image", tracks); if (tracks) c = UI_GOLD; }
        else if (have) { tail(15, 354, source[kind], s, sizeof s); c = UI_GOLD; }
        else snprintf(s, sizeof s, "%s", slot[kind].empty);
        SDL_UnlockMutex(lock);
        if (own) { ui_box(352, y, 392, 28, 5, 0xFF021C17u); ui_frame(352, y, 392, 28, 5, 1, 0xFF2A5A50u); }
        if (state[i] == 2) { if (!k) { ui_bar(362, y + 8, 320, 12, job[i].done); snprintf(s, sizeof s, "%d%%", (int)(job[i].done * 100)); ui_text(UI_BOLD, 14, 734, y + 19, UI_RIGHT, UI_PALE, s); } continue; }
        ui_text(UI_TEXT, 15, 362, y + 19, UI_LEFT, c, s);
        if (installed[i] || !own) continue;
        if (have && idle) {                         /* takes the file out of its box */
            int over = mx >= 720 && mx < 744 && my >= y && my < y + 28; ui_text(UI_BOLD, 17, 731, y + 20, UI_CENTRE, over ? UI_PALE : UI_DIM, "\xC3\x97");
            if (over && clicked) { forget(kind); clicked = 0; continue; }
        }
        if (button(756, y, 100, 28, "Browse\xE2\x80\xA6", 0, idle) || (idle && clicked && mx >= 352 && mx < 720 && my >= y && my < y + 28)) ask_for(kind);
    }
    return y;
}
static void page(void) {
    int busy = SDL_AtomicGet(&working), play = installed[I_CE1] || installed[I_CE2], todo = pending(); char s[500];
    ui_begin(VW, VH, UI_GREEN);
    ui_icon(1, 34, 18, 74);
    ui_text(UI_TITLE, 36, 124, 58, UI_LEFT, UI_GOLD, "Chaos Engine Setup");
    ui_text(UI_TEXT, 17, 124, 84, UI_LEFT, UI_PALE, "Choose each file from your own copies, drop them here, or search a folder for them all.");
    if (button(716, 34, 150, 34, "Search a folder\xE2\x80\xA6", 0, !busy)) ask_for(-1);
    ui_panel(24, 104, 852, 238); ui_text(UI_TITLE, 24, 48, 140, UI_LEFT, UI_GOLD, "The Chaos Engine");
    ui_panel(24, 352, 852, 274); ui_text(UI_TITLE, 24, 48, 388, UI_LEFT, UI_GOLD, "The Chaos Engine 2");
    float at = 154; for (int i = 0; i < I_CE2; i++) at = row(i, at);
    at = 402; for (int i = I_CE2; i < I_COUNT; i++) at = row(i, at);
    SDL_LockMutex(lock); snprintf(s, sizeof s, "%s", note); int bad = note_bad; SDL_UnlockMutex(lock);
    if (SDL_AtomicGet(&finding)) { snprintf(s, sizeof s, "Looking\xE2\x80\xA6"); bad = 0; }
    if (busy) { snprintf(s, sizeof s, "Taking the files out of the images. Your originals aren't changed."); bad = 0; }
    else if (!s[0]) snprintf(s, sizeof s, todo ? "Ready. Set up copies what was found into the game's folder." : play ? "You can add more, or play." : "Each game needs the version marked required. The rest is optional and can be added later.");
    {   /* the note, on up to three lines */
        char *w = s; float y = 656; while (*w && y < 710) { char l[500]; size_t n = strlen(w), cut = n; snprintf(l, sizeof l, "%s", w); while (ui_width(UI_TEXT, 16, l) > 520 && cut) { while (cut && w[--cut] != ' ') { } l[cut] = 0; } if (!cut) cut = n; ui_text(UI_TEXT, 16, 34, y, UI_LEFT, bad ? UI_RED : UI_PALE, l); w += cut; while (*w == ' ') w++; y += 21; }
    }
    if (busy) { if (button(716, 642, 150, 44, "Stop", 0, !stop)) stop = 1; }
    else {
        if (button(play ? 580 : 716, 642, play ? 124 : 150, 44, "Set up", !play || todo, todo && !SDL_AtomicGet(&finding))) begin();
        if (play && button(716, 642, 150, 44, "Play", !todo, 1)) { path_launch("ChaosEngine"); SDL_Event q; q.type = SDL_QUIT; SDL_PushEvent(&q); }
    }
    ui_text(UI_TEXT, 14, 34, 726, UI_LEFT, UI_DIM, "No game files come with this program. It reads images of the original media that you made or own.");
}

int main(int argc, char **argv) {
    const char *shot = NULL; int script = 0; char *first = NULL; size_t fl = 0;
    if (SDL_Init(SDL_INIT_VIDEO) != 0) { fprintf(stderr, "%s\n", SDL_GetError()); return 1; }
    for (int i = 1; i < argc; i++) {                /* (tests) --go: set everything up and leave; --shot FILE */
        if (!strcmp(argv[i], "--go")) script = 1;
        else if (!strcmp(argv[i], "--find")) script = 2;
        else if (!strcmp(argv[i], "--shot") && i + 1 < argc) shot = argv[++i];
        else { size_t l = strlen(argv[i]); first = realloc(first, fl + l + 2); memcpy(first + fl, argv[i], l); fl += l; first[fl++] = '\n'; first[fl] = 0; }
    }
    lock = SDL_CreateMutex(); look();
    SDL_Rect u; float k = 1; if (SDL_GetDisplayUsableBounds(0, &u) == 0) { k = (float)u.h * 0.86f / VH; if ((float)u.w * 0.92f / VW < k) k = (float)u.w * 0.92f / VW; if (k > 1.6f) k = 1.6f; }
    SDL_Window *w = SDL_CreateWindow("Chaos Engine Setup", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, (int)(VW * k), (int)(VH * k), SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    SDL_Renderer *r = w ? SDL_CreateRenderer(w, -1, SDL_RENDERER_PRESENTVSYNC) : NULL; if (w && !r) r = SDL_CreateRenderer(w, -1, SDL_RENDERER_SOFTWARE);
    if (!r) { SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Chaos Engine Setup", SDL_GetError(), NULL); return 1; }
    ui_open(w, r); ui_window_icon(w, 1); SDL_EventState(SDL_DROPFILE, SDL_ENABLE);
    if (first) find(first);
    char *drop = NULL; size_t dn = 0; int px_ = -1, py = -1;
    for (int run = 1; run; ) {
        SDL_Event e; int had = SDL_WaitEventTimeout(&e, SDL_AtomicGet(&working) || SDL_AtomicGet(&finding) || SDL_AtomicGet(&asking) || script ? 40 : 250); clicked = 0;
        for (; had; had = SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) { if (SDL_AtomicGet(&working)) stop = 1; run = 0; }
            else if (e.type == SDL_MOUSEMOTION) { px_ = e.motion.x; py = e.motion.y; }
            else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) { px_ = e.button.x; py = e.button.y; clicked = 1; break; }
            else if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_RETURN && !e.key.repeat) begin();
            else if (e.type == SDL_DROPFILE) { size_t l = strlen(e.drop.file); drop = realloc(drop, dn + l + 2); memcpy(drop + dn, e.drop.file, l); dn += l; drop[dn++] = '\n'; drop[dn] = 0; SDL_free(e.drop.file); }
            else if (e.type == SDL_DROPCOMPLETE && drop) { find(drop); drop = NULL; dn = 0; }
        }
        if (!run) break;
        ui_mouse(px_, py, &mx, &my); page(); ui_end();
        if (script && !SDL_AtomicGet(&finding) && !SDL_AtomicGet(&working)) {
            if (script == 1 && !SDL_AtomicGet(&finished) && pending()) { begin(); continue; }
            if (shot) { page(); ui_shot(shot); }
            for (int i = 0; i < I_COUNT; i++) printf("%d installed %d chosen %d state %d %s\n", i, installed[i], chosen(i), state[i], job[i].err);
            printf("%s\n", note); break;
        }
        if (script == 1 && shot && state[I_MUSIC] == 2 && job[I_MUSIC].done > 0.4) { char f[1200]; snprintf(f, sizeof f, "%s.busy.bmp", shot); ui_shot(f); }
    }
    for (int i = 0; SDL_AtomicGet(&working) && i < 400; i++) SDL_Delay(25);      /* (it was told to stop) */
    ui_close(); SDL_DestroyRenderer(r); SDL_DestroyWindow(w); SDL_Quit(); return 0;
}
