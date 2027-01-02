/* Freestanding Windows ABI, CRT replacements and logging. Included first by wgmod.c and loader.c. */
#ifndef WGMOD_RUNTIME_H
#define WGMOD_RUNTIME_H

typedef unsigned int u32;
typedef unsigned char u8;
typedef int BOOL;
typedef void *HANDLE;

#define WINAPI __attribute__((stdcall))
#define THISCALL __attribute__((thiscall))
#define IMPORT __declspec(dllimport)

IMPORT HANDLE WINAPI LoadLibraryA(const char *);
IMPORT void *WINAPI GetProcAddress(HANDLE, const char *);
IMPORT u32 WINAPI GetSystemDirectoryA(char *, u32);
IMPORT u32 WINAPI GetFileAttributesW(const unsigned short *);
IMPORT int WINAPI MultiByteToWideChar(u32, u32, const char *, int, unsigned short *, int);
IMPORT BOOL WINAPI VirtualProtect(void *, u32, u32, u32 *);
IMPORT void *WINAPI VirtualAlloc(void *, u32, u32, u32);
IMPORT BOOL WINAPI VirtualFree(void *, u32, u32);
IMPORT HANDLE WINAPI CreateThread(void *, u32, u32 (WINAPI *)(void *), void *, u32, u32 *);
IMPORT BOOL WINAPI SetThreadPriority(HANDLE, int);
IMPORT HANDLE WINAPI CreateSemaphoreA(void *, int, int, const char *);
IMPORT BOOL WINAPI ReleaseSemaphore(HANDLE, int, int *);
IMPORT u32 WINAPI WaitForSingleObject(HANDLE, u32);
IMPORT void WINAPI GetSystemInfo(void *);
IMPORT BOOL WINAPI FlushInstructionCache(HANDLE, const void *, u32);
IMPORT HANDLE WINAPI GetCurrentProcess(void);
IMPORT u32 WINAPI GetModuleFileNameA(HANDLE, char *, u32);
IMPORT u32 WINAPI GetModuleFileNameW(HANDLE, unsigned short *, u32);
IMPORT u32 WINAPI GetPrivateProfileIntA(const char *, const char *, int, const char *);
IMPORT u32 WINAPI GetPrivateProfileStringA(const char *, const char *, const char *, char *, u32, const char *);
IMPORT HANDLE WINAPI CreateFileA(const char *, u32, u32, void *, u32, u32, HANDLE);
IMPORT BOOL WINAPI WriteFile(HANDLE, const void *, u32, u32 *, void *);
IMPORT BOOL WINAPI CloseHandle(HANDLE);
IMPORT BOOL WINAPI DisableThreadLibraryCalls(HANDLE);
IMPORT void WINAPI OutputDebugStringA(const char *);
IMPORT HANDLE WINAPI GetModuleHandleA(const char *);
IMPORT u32 WINAPI GetTickCount(void);
IMPORT u32 WINAPI GetCurrentThreadId(void);
IMPORT BOOL WINAPI QueryPerformanceCounter(long long *);
IMPORT BOOL WINAPI QueryPerformanceFrequency(long long *);

int _fltused = 0;

/* No CRT. The LoS frames put several MB at a time through these, so they use the string instructions rather than a
 * byte loop. The macros below let the compiler expand small constant sizes in place, which -fno-builtin otherwise
 * stops; larger ones, and struct assignments, still call these. */
void *memset(void *d, int c, u32 n)
{
    void *p = d;
    u32 words = n/4, tail = n%4, fill = (u8)c*0x01010101u;
    __asm__ volatile("rep stosl" : "+D"(p), "+c"(words) : "a"(fill) : "memory");
    for (u8 *q = p; tail--;) *q++ = (u8)c;
    return d;
}
void *memcpy(void *d, const void *s, u32 n)
{
    void *p = d;
    u32 words = n/4, tail = n%4;
    __asm__ volatile("rep movsl" : "+D"(p), "+S"(s), "+c"(words) : : "memory");
    const u8 *r = s;
    for (u8 *q = p; tail--;) *q++ = *r++;
    return d;
}
#define memset __builtin_memset
#define memcpy __builtin_memcpy
int memcmp(const void *a, const void *b, u32 n)
{
    const u8 *p = a, *q = b;
    for (; n--; p++, q++) if (*p != *q) return *p < *q ? -1 : 1;
    return 0;
}

static char g_dir[260];
static HANDLE g_log = (HANDLE)-1;

static u32 slen(const char *s) { u32 n = 0; while (s[n]) n++; return n; }
static void scat(char *d, const char *s) { d += slen(d); while ((*d++ = *s++)); }

static void log_s(const char *s)
{
    u32 w;
    OutputDebugStringA(s);
    if (g_log != (HANDLE)-1) WriteFile(g_log, s, slen(s), &w, 0);
}

#include "util.h"
#include "text.h"

static void log_hex(const char *label, u32 v)
{
    sbuf b = SBUF(200);
    sb_s(&b,label); sb_x(&b,v); sb_log(&b);
}

#endif
