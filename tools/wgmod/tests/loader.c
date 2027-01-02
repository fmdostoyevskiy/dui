/* The version.dll loader's startup decisions, against mocked Windows APIs: the old-install check, where dui.dll
 * is loaded from, and what is logged and shown when it cannot be. Also the log's name and place, and the lines about the
 * machine, which dui.dll shares. The export forwarding itself is only exercised by the game. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "loader/loader.c"

static const char *system_dir = "C:\\Windows\\System32";
static const char *present;   /* the one extra file that exists beside the loader */
static char loaded[8][300], fatal[512];
static u32 nloaded;
static int dui_fails, no_folder;   /* dui.dll's Windows error; the log folder cannot be used */
static char opened[4][300], moved[2][300], folder[300], logged[4096], shown[1200], shown_title[40];
static u32 nopened, nmoved;

BOOL WINAPI DisableThreadLibraryCalls(HANDLE h) { (void)h; return 1; }
void WINAPI OutputDebugStringA(const char *s) { (void)s; }
BOOL WINAPI WriteFile(HANDLE h, const void *p, u32 n, u32 *w, void *o)
{ assert(h == (HANDLE)77); (void)o; strncat(logged, p, n); *w = n; return 1; }
u32 WINAPI GetSystemDirectoryA(char *path, u32 cap) { (void)cap; strcpy(path, system_dir); return (u32)strlen(path); }
/* A Cyrillic folder: the wide calls get its real name. The mock's char strings spell it as '~'. */
static void narrow(char *out, const unsigned short *s) { do *out++ = *s == 0x0418 ? '~' : (char)*s; while (*s++); }
u32 WINAPI GetModuleFileNameW(HANDLE h, unsigned short *path, u32 cap)
{
    (void)h; (void)cap;
    const char *s = "D:\\~gra\\version.dll";
    u32 n = 0;
    for (; s[n]; n++) path[n] = s[n] == '~' ? 0x0418 : (unsigned char)s[n];
    path[n] = 0;
    return n;
}
HANDLE WINAPI LoadLibraryW(const unsigned short *name) { narrow(loaded[nloaded++], name); return dui_fails ? 0 : (HANDLE)1; }
u32 WINAPI GetLastError(void) { return (u32)dui_fails; }
HANDLE WINAPI LoadLibraryA(const char *name) { strcpy(loaded[nloaded++], name); return (HANDLE)1; }
static int WINAPI message_box(HANDLE owner, const unsigned short *text, const unsigned short *title, u32 flags)
{ assert(!owner && flags == 0x50010); narrow(shown, text); narrow(shown_title, title); return 1; }
static long WINAPI rtl_get_version(u32 *v) { assert(v[0] == 276); v[1] = 10; v[2] = 0; v[3] = 22631; return 0; }
static const char *wine_build;
static int WINAPI system_metric(int which) { return which ? 720 : 1280; }   /* 1080p at 150 % */
static BOOL WINAPI display_settings(const unsigned short *device, u32 which, u8 *out)
{
    assert(!device && which == 0xFFFFFFFFu && *(unsigned short *)(out+68) == 220 && !*(unsigned short *)(out+70));
    *(u32 *)(out+172) = 1920; *(u32 *)(out+176) = 1080; *(u32 *)(out+184) = 60;
    return 1;
}
static const char *wine_get_build_id(void) { return wine_build; }
void *WINAPI GetProcAddress(HANDLE h, const char *name)
{
    (void)h;
    if (!strcmp(name, "MessageBoxW")) return (void *)message_box;
    if (!strcmp(name, "RtlGetVersion")) return (void *)rtl_get_version;
    if (!strcmp(name, "GetSystemMetrics")) return (void *)system_metric;
    if (!strcmp(name, "EnumDisplaySettingsW")) return (void *)display_settings;
    if (!strncmp(name, "wine_", 5)) return wine_build && !strcmp(name, "wine_get_build_id") ? (void *)wine_get_build_id : 0;
    return (void *)1;
}
HANDLE WINAPI GetModuleHandleA(const char *name) { assert(!strcmp(name, "ntdll.dll") || !strcmp(name, "user32.dll")); return (HANDLE)1; }
void WINAPI GetSystemInfo(void *out) { ((u32 *)out)[5] = 12; }
HANDLE WINAPI CreateThread(void *a, u32 stack, u32 (WINAPI *run)(void *), void *with, u32 flags, u32 *id)
{ (void)a; (void)stack; (void)flags; (void)id; run(with); return (HANDLE)5; }
BOOL WINAPI CloseHandle(HANDLE h) { assert(h == (HANDLE)5); return 1; }
u32 WINAPI FormatMessageW(u32 flags, const void *from, u32 error, u32 language, unsigned short *out, u32 cap, void *with)
{
    (void)from; (void)language; (void)with;
    assert(flags == 0x12FF && error == (u32)dui_fails && cap == 500);
    return (u32)(beside_dll(out, 0, "Reason."), 7);
}
BOOL WINAPI CreateDirectoryW(const unsigned short *path, void *a) { (void)a; narrow(folder, path); return !no_folder; }
HANDLE WINAPI CreateFileW(const unsigned short *path, u32 access, u32 share, void *a, u32 how, u32 flags, HANDLE t)
{
    (void)a; (void)flags; (void)t;
    assert(access == 0x40000000 && share == 1 && how == 2);
    narrow(opened[nopened++], path);
    return no_folder && strstr(opened[nopened-1], "dui_logs") ? (HANDLE)-1 : (HANDLE)77;
}
BOOL WINAPI MoveFileW(const unsigned short *from, const unsigned short *to) { narrow(moved[0], from); narrow(moved[1], to); nmoved++; return 1; }
void WINAPI GetLocalTime(unsigned short *t)
{ static const unsigned short now[8] = {2027,1,6,2,9,4,57,123}; memcpy(t, now, sizeof now); }
u32 WINAPI GetFileAttributesW(const unsigned short *wide)
{ char path[300]; narrow(path, wide); return present && !strcmp(path, present) ? 0x80u : 0xFFFFFFFFu; }
void WINAPI FatalAppExitA(u32 action, const char *text) { (void)action; strcpy(fatal, text); }

static void start(const char *file)
{
    present = file; nloaded = nopened = nmoved = 0; fatal[0] = logged[0] = shown[0] = 0; g_log = (HANDLE)-1;
    assert(DllMain((HANDLE)1, 1, 0) == !fatal[0]);
}

int main(void)
{
    start(0);
    assert(!fatal[0] && nloaded == 2);
    assert(!strcmp(loaded[0], "C:\\Windows\\System32\\version.dll"));
    assert(!strcmp(loaded[1], "D:\\~gra\\dui.dll"));

    start("D:\\~gra\\wgmod.ini");
    assert(strstr(fatal, "Delete wgmod.ini") && nloaded == 1);   /* the mod is not loaded */

    start("D:\\~gra\\dui.ini");
    assert(!fatal[0] && nloaded == 2 && !nopened && !shown[0]);   /* dui.dll opens the log itself */

    /* dui.dll is missing: logged and shown, and the game goes on. */
    dui_fails = 126; start(0);
    assert(!strcmp(folder, "D:\\~gra\\dui_logs") && nopened == 1 && !strcmp(opened[0], "D:\\~gra\\dui_logs\\dui_2027-01-02_09-04-57.log"));
    assert(nmoved == 1 && !strcmp(moved[0], "D:\\~gra\\dui.log") && !strcmp(moved[1], "D:\\~gra\\dui_logs\\dui.log"));
    assert(strstr(logged, "could not load dui.dll, Windows error 126\n") && strstr(logged, "dui.dll is not in the game folder"));
    assert(strstr(logged, "system: Windows 10.0.22631\n") && strstr(logged, ", 12 threads\n"));
    assert(!strcmp(shown_title, "Dostoyevsky UI") && strstr(shown, "The game runs without it.\n\nWindows error 126: Reason.\n\ndui.dll is not in"));
    /* It is there but refused, and the folder for logs cannot be used. */
    dui_fails = 4551; no_folder = 1; wine_build = "wine-9.0"; start("D:\\~gra\\dui.dll");
    assert(nopened == 2 && !strcmp(opened[1], "D:\\~gra\\dui.log") && !nmoved);
    assert(strstr(shown, "Windows error 4551: Reason.\n\nAn antivirus") && strstr(logged, "An antivirus program"));
    assert(strstr(logged, "as Wine reports it (wine-9.0)\n"));
    u32 size[2] = {1600,900};
    logged[0] = 0; screen_log(size); screen_log(size);   /* once per size */
    assert(!strcmp(logged, "dui: screen: the game draws 1600x900, monitor 1920x1080 at 60 Hz, 1280x720 as Windows tells the game\n"));
    printf("loader: old install refused, dui.dll loaded from the loader's folder, a failure logged and shown: pass\n");
    return 0;
}
