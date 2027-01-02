/* version.dll: the file the game loads by itself (WarGame3.exe imports VERSION.dll). It forwards the version
 * exports to the system DLL, refuses to start beside an install from before the rename to Dostoyevsky UI, and
 * loads the mod, dui.dll, from its own folder. When that fails the game runs unmodified, and a message says why. */
#include "runtime.h"
#include "version_proxy.h"
#include "log_file.h"
#include "system_log.h"

IMPORT u32 WINAPI GetFileAttributesW(const unsigned short *);
IMPORT HANDLE WINAPI LoadLibraryW(const unsigned short *);
IMPORT void WINAPI FatalAppExitA(u32, const char *);
IMPORT u32 WINAPI GetLastError(void);
IMPORT u32 WINAPI FormatMessageW(u32, const void *, u32, u32, unsigned short *, u32, void *);

/* The settings file every old install has beside the exe. The old version.dll itself is this file's name, so
 * installing has already replaced it. */
#define LEGACY_FILE "wgmod.ini"

static unsigned short g_report[1024];

static u32 WINAPI show_report(void *unused)
{
    (void)unused;
    HANDLE user = LoadLibraryA("user32.dll");
    int (WINAPI *box)(HANDLE, const unsigned short *, const unsigned short *, u32) =
        user ? (int (WINAPI *)(HANDLE, const unsigned short *, const unsigned short *, u32))GetProcAddress(user, "MessageBoxW") : 0;
    unsigned short title[24];
    if (box) box(0, g_report, beside(title, 0, "Dostoyevsky UI"), 0x50010 /* error icon, in front, on top */);
    return 0;
}

/* dui.dll did not load: `error` is Windows' reason. Logs it and shows it. */
static void report_failure(HANDLE self, u32 error, int missing)
{
    const char *advice = missing ?
        "dui.dll is not in the game folder. Copy it there from dui.zip, or delete version.dll to remove the mod." :
        "An antivirus program or Windows Smart App Control may have blocked it: allow dui.dll there. Otherwise copy "
        "dui.dll from dui.zip again.";
    log_open(self);
    sbuf b = SBUF(300);
    sb_s(&b, "dui: could not load dui.dll, Windows error "); sb_u(&b, error); sb_log(&b);
    log_s("dui: "); log_s(advice); log_s("\n");
    log_system();

    sb_clear(&b);
    sb_s(&b, "The mod could not be loaded. The game runs without it.\n\nWindows error "); sb_u(&b, error); sb_s(&b, ": ");
    beside(g_report, 0, b.b);
    u32 n = b.n;
    n += FormatMessageW(0x12FF /* the system's text, no inserts, on one line */, 0, error, 0, g_report+n, 500, 0);
    beside(g_report, n, "\n\n"); n += 2;
    beside(g_report, n, advice);
    /* On a thread of its own: it starts once every DLL is ready, and the game goes on behind the message. */
    HANDLE thread = CreateThread(0, 0, show_report, 0, 0, 0);
    if (thread) CloseHandle(thread);
}

BOOL WINAPI DllMain(HANDLE self, u32 reason, void *reserved)
{
    (void)reserved;
    if (reason != 1 /*DLL_PROCESS_ATTACH*/) return 1;
    DisableThreadLibraryCalls(self);
    if (!load_real_version()) return 0;
    unsigned short path[300];
    u32 n = module_folder(self, path);
    if (!n) return 1;
    if (GetFileAttributesW(beside(path, n, LEGACY_FILE)) != 0xFFFFFFFFu) {
        FatalAppExitA(0, "Dostoyevsky UI: files from the old version of the mod are still installed.\n\n"
                         "Delete " LEGACY_FILE " from the game folder and start the game again. Copy any settings "
                         "you changed into dui.ini first. wgmod.log and wgmod.fault can be deleted too.");
        return 0;
    }
    if (!LoadLibraryW(beside(path, n, "dui.dll"))) {
        u32 error = GetLastError();
        report_failure(self, error, GetFileAttributesW(path) == 0xFFFFFFFFu);
    }
    return 1;
}
