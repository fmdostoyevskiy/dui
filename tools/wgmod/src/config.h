/* Finds dui.dll's folder and reads dui.ini: the colours here, the rest in each module (modules/<name>/config.h).
 * Requires runtime.h and module.h. */
#ifndef WGMOD_CONFIG_H
#define WGMOD_CONFIG_H

#include "log_file.h"

static void modules_config(const char *ini);   /* wgmod.c */

IMPORT u32 WINAPI GetShortPathNameW(const unsigned short *, unsigned short *, u32);
IMPORT int WINAPI WideCharToMultiByte(u32, u32, const unsigned short *, int, char *, int, const char *, BOOL *);

/* A folder in the system's ANSI code page; 0 when that cannot spell it. */
static int folder_ansi(const unsigned short *folder, char *out, int cap)
{
    BOOL lost = 0;
    return WideCharToMultiByte(0 /* CP_ACP */, 0x400 /* WC_NO_BEST_FIT_CHARS */, folder, -1, out, cap, 0, &lost) > 0 && !lost;
}

/* g_dir, this DLL's folder. The mod's file calls take ANSI paths, so a folder that code page cannot spell goes by its
 * short (8.3) name. A drive without short names leaves the lossy path: no settings or font file then. */
static void find_folder(HANDLE self)
{
    GetModuleFileNameA(self, g_dir, sizeof g_dir);
    for (int i = (int)slen(g_dir) - 1; i >= 0 && g_dir[i] != '\\' && g_dir[i] != '/'; i--) g_dir[i] = 0;
    unsigned short folder[260], brief[260];
    char ansi[sizeof g_dir];
    u32 n = module_folder(self, folder);
    if (!n || folder_ansi(folder, ansi, sizeof ansi)) return;
    n = GetShortPathNameW(folder, brief, 260);
    if (n && n < 260 && folder_ansi(brief, ansi, sizeof ansi)) { g_dir[0] = 0; scat(g_dir, ansi); }
}

static void load_config(HANDLE self)
{
    char path[300];
    find_folder(self);

    path[0] = 0; scat(path, g_dir); scat(path, "dui.ini");
    /* Missing keys, or the whole file, mean the shipped settings (tests/check-config.py compares them). */
    HANDLE ini = CreateFileA(path, 0x80000000u /*GENERIC_READ*/, 3 /*SHARE_READ|WRITE*/, 0, 3 /*OPEN_EXISTING*/, 0x80, 0);
    if (ini != (HANDLE)-1) CloseHandle(ini);
    else log_s("dui: dui.ini not found beside dui.dll (is it named dui.ini.txt?); using the default settings\n");
    for (u32 i = 0; i < CO_COUNT; i++) {
        char text[16];
        GetPrivateProfileStringA("colors", g_co_keys[i], "", text, sizeof text, path);
        g_co[i] = co_parse(text, g_co_default[i]);
    }
    modules_config(path);
}

#endif
