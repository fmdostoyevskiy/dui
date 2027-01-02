/* The log: a file of its own for each start of the game, in dui_logs beside the DLLs, named as the game names replays
 * (replay_2026-11-01_19-10-26.wargamerpl2), so the lines of a crash are still there after the next start. dui.dll opens
 * it, or version.dll when dui.dll cannot be loaded. Requires runtime.h. */
#ifndef WGMOD_LOG_FILE_H
#define WGMOD_LOG_FILE_H

IMPORT BOOL WINAPI CreateDirectoryW(const unsigned short *, void *);
IMPORT HANDLE WINAPI CreateFileW(const unsigned short *, u32, u32, void *, u32, u32, HANDLE);
IMPORT BOOL WINAPI MoveFileW(const unsigned short *, const unsigned short *);
IMPORT void WINAPI GetLocalTime(unsigned short *);   /* year, month, day of the week, day, hour, minute, second, ms */

#define LOG_FOLDER "dui_logs"

/* The folder of `self`, with its last slash, in path (at least 260 long); its length, or 0. Wide: the game's folder may
 * have a name the system's ANSI code page cannot spell. */
static u32 module_folder(HANDLE self, unsigned short *path)
{
    u32 n = GetModuleFileNameW(self, path, 260);
    if (!n || n >= 260) return 0;
    while (n && path[n-1] != '\\' && path[n-1] != '/') n--;
    path[n] = 0;
    return n;
}

/* The file `name` (ASCII) in path, whose folder part is n long. */
static const unsigned short *beside_dll(unsigned short *path, u32 n, const char *name)
{
    do path[n++] = (u8)*name; while (*name++);
    return path;
}

static void log_file_name(sbuf *b, const unsigned short *t)
{
    static const struct { u8 field; const char *before; } parts[] = {
        {0,LOG_FOLDER "\\dui_"},{1,"-"},{3,"-"},{4,"_"},{5,"-"},{6,"-"}};
    for (u32 i = 0; i < sizeof parts/sizeof parts[0]; i++) {
        u32 v = t[parts[i].field];
        sb_s(b,parts[i].before);
        if (v < 10) sb_s(b,"0");
        sb_u(b,v);
    }
    sb_s(b,".log");
}

static HANDLE log_create(const unsigned short *path)
{ return CreateFileW(path, 0x40000000 /*GENERIC_WRITE*/, 1 /*SHARE_READ*/, 0, 2 /*CREATE_ALWAYS*/, 0x80, 0); }

static void log_open(HANDLE self)
{
    unsigned short path[320], old[320], now[8];
    u32 n = module_folder(self, path);
    if (!n) return;
    CreateDirectoryW(beside_dll(path, n, LOG_FOLDER), 0);   /* fails when it is there already */
    sbuf name = SBUF(64);
    GetLocalTime(now);
    log_file_name(&name, now);
    g_log = log_create(beside_dll(path, n, name.b));
    if (g_log == (HANDLE)-1) { g_log = log_create(beside_dll(path, n, "dui.log")); return; }
    /* The one log of earlier versions goes along: left beside the exe it would be taken for the newest. */
    memcpy(old, path, sizeof old);
    MoveFileW(beside_dll(old, n, "dui.log"), beside_dll(path, n, LOG_FOLDER "\\dui.log"));
}

#endif
