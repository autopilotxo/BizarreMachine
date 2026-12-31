/* Reading the original media: what a file is, and taking the game files out of it. Paths are UTF-8. */
#ifndef EXTRACT_H
#define EXTRACT_H
#include <stddef.h>
#include <stdio.h>

enum { SRC_NONE, SRC_CD, SRC_CE1_DISK1, SRC_CE1_DISK2, SRC_AGA_DISK1, SRC_AGA_DISK2, SRC_AGA_DISK3,
       SRC_OCS_DISK1, SRC_OCS_DISK2, SRC_OCS_DISK3, SRC_DOS, SRC_COUNT };

typedef struct { int number, audio; char file[1024]; long long start, end; int sector; } Track;   /* byte range in its file */
typedef struct { int n; Track t[100]; } Disc;

FILE *x_open(const char *path, const char *mode);
int   x_mkdir(const char *path);                                    /* 0 also if it is there */
int   x_exists(const char *path);

/* what the file is (its contents decide, not its name); err gets the reason if it is close but unusable */
int identify(const char *path, char *err, size_t errn);
int disc_open(const char *path, Disc *d, char *err, size_t errn);    /* a .cue, or a single image (no music then) */
int disc_audio_tracks(const Disc *d);

/* each writes into `out` (made if needed). 0 = done; `done` (0..1) is updated on the way; *stop ends it early */
typedef struct { volatile double done; volatile int *stop; char err[400]; } Job;
int extract_cd(const char *path, const char *out, Job *j);           /* chaos1_cd32 */
int extract_music_track(const Disc *d, int number, const char *file, Job *j);   /* a 256 kbit/s Ogg Vorbis file */
int extract_ce1_disks(const char *const paths[2], const char *out, Job *j);     /* chaos_ocs */
int extract_ce2_disks(const char *const paths[3], const char *out, Job *j);     /* chaos2_aga, chaos2_ocs */
int extract_dos(const char *path, const char *out_file, Job *j);     /* STATUS.GFX out of CHAOS.DAT */
int copy_file(const char *from, const char *to, Job *j);
#endif
