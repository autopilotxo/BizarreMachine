#include "dialog.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <shobjidl.h>
int dialog_open(int kind, const char *title, char **out) {
    *out = NULL; int folder = kind == DIALOG_FOLDER;
    HRESULT co = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE); IFileOpenDialog *d = NULL; DWORD o; wchar_t t[200];
    if (FAILED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void **)&d))) { if (SUCCEEDED(co)) CoUninitialize(); return 0; }
    MultiByteToWideChar(CP_UTF8, 0, title, -1, t, 200); IFileOpenDialog_SetTitle(d, t);
    IFileOpenDialog_GetOptions(d, &o); IFileOpenDialog_SetOptions(d, o | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR | (folder ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST));
    if (!folder) {
        static const COMDLG_FILTERSPEC f[] = { { L"Disc and disk images, game files", L"*.cue;*.bin;*.iso;*.img;*.ipf;*.adf;*.dat" }, { L"All files", L"*.*" } };
        IFileOpenDialog_SetFileTypes(d, 2, f);
    }
    IShellItemArray *a = NULL;
    if (SUCCEEDED(IFileOpenDialog_Show(d, GetActiveWindow())) && SUCCEEDED(IFileOpenDialog_GetResults(d, &a))) {
        DWORD n = 0; IShellItemArray_GetCount(a, &n); size_t len = 0;
        for (DWORD i = 0; i < n; i++) {
            IShellItem *it; PWSTR w; if (FAILED(IShellItemArray_GetItemAt(a, i, &it))) continue;
            if (SUCCEEDED(IShellItem_GetDisplayName(it, SIGDN_FILESYSPATH, &w))) {
                int m = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL); char *g = realloc(*out, len + (size_t)m + 2);
                if (g) { *out = g; WideCharToMultiByte(CP_UTF8, 0, w, -1, g + len, m, NULL, NULL); len += (size_t)m - 1; g[len++] = '\n'; g[len] = 0; }
                CoTaskMemFree(w);
            }
            IShellItem_Release(it);
        }
        IShellItemArray_Release(a);
    }
    IFileOpenDialog_Release(d); if (SUCCEEDED(co)) CoUninitialize();
    return 1;
}
#else
static char *output_of(const char *cmd, int *code) {
    FILE *p = popen(cmd, "r"); if (!p) { *code = 127; return NULL; }
    char *b = NULL; size_t n = 0; char t[4096]; size_t k;
    while ((k = fread(t, 1, sizeof t, p)) > 0) { char *g = realloc(b, n + k + 1); if (!g) break; b = g; memcpy(b + n, t, k); n += k; b[n] = 0; }
    int st = pclose(p); *code = st == -1 ? 127 : st >> 8 & 255; return b;
}
int dialog_open(int kind, const char *title, char **out) {          /* (titles are the program's own: no quotes in them) */
    char c[1500]; int code, folder = kind == DIALOG_FOLDER; *out = NULL;
#ifdef __APPLE__
    if (folder) snprintf(c, sizeof c, "osascript -e 'tell me to activate' -e 'POSIX path of (choose folder with prompt \"%s\")' 2>/dev/null", title);
    else snprintf(c, sizeof c, "osascript -e 'tell me to activate' -e 'POSIX path of (choose file with prompt \"%s\")' 2>/dev/null", title);
    *out = output_of(c, &code);
#else
    if (getenv("XDG_CURRENT_DESKTOP") && strstr(getenv("XDG_CURRENT_DESKTOP"), "KDE")) snprintf(c, sizeof c, "command -v kdialog >/dev/null");
    else snprintf(c, sizeof c, "command -v zenity >/dev/null");
    int kde = strstr(c, "kdialog") != NULL;
    for (int i = 0; i < 2; i++, kde = !kde) {
        snprintf(c, sizeof c, "command -v %s >/dev/null 2>&1", kde ? "kdialog" : "zenity"); if (system(c)) continue;
        if (kde) snprintf(c, sizeof c, folder ? "kdialog --title '%s' --getexistingdirectory \"$HOME\" 2>/dev/null" : "kdialog --title '%s' --getopenfilename \"$HOME\" 2>/dev/null", title);
        else snprintf(c, sizeof c, "zenity --file-selection %s --title='%s' 2>/dev/null", folder ? "--directory" : "", title);
        *out = output_of(c, &code); if (code == 0) break;
        free(*out); *out = NULL; return 1;
    }
    if (!*out) return 0;
#endif
    if (*out && !(*out)[strspn(*out, " \r\n")]) { free(*out); *out = NULL; }
    return 1;
}
#endif
