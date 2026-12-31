#ifndef FILES_H
#define FILES_H
#include <stddef.h>
#include <stdint.h>
/* Locates the CD32 data folder and loads files the way cd32_load_file does
   ("cd0:NAME" -> whole file read into memory). Lookups are case-insensitive on every OS. */
int   files_init(const char *data_dir_setting, const char *base_path);  /* 0 ok, -1 data not found */
const char *files_data_dir(void);
/* finds `file` (e.g. "Track02.ogg") in start, its parent or grandparent; writes the folder */
int   files_find_dir(const char *start, const char *file, char *out, size_t n);
/* Full path of NAME (prefix like "cd0:" stripped) if it exists; returns 0 on success. */
int   files_resolve(const char *name, char *out, size_t outlen);
int   files_resolve_in(const char *dir, const char *name, char *out, size_t outlen);
/* Loads the raw file. Caller frees with free(). NULL if missing. */
uint8_t *files_load(const char *name, size_t *size);
/* Loads and transparently unpacks an RNC file (for tools / native replacements). */
uint8_t *files_load_unpacked(const char *name, size_t *size);
#endif
