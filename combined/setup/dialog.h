/* The system's own "open" windows. They run on a thread of their own; paths come back one per line (UTF-8), malloc'ed. */
#ifndef DIALOG_H
#define DIALOG_H
enum { DIALOG_FILE, DIALOG_FOLDER };
/* 1 = shown (out: the chosen path, NULL if cancelled), 0 = this system has none (Linux without zenity or kdialog) */
int dialog_open(int kind, const char *title, char **out);
#endif
