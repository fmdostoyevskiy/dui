/* Fault containment. A hook that reads game objects it does not own can meet freed or swapped memory (the
 * 2026-12-13 crash: a visibility component, [vis+0x10] mapped nowhere). Those reads are checked, but a check cannot
 * catch a block freed between the test and the read, so each place where a hook runs our own code over game objects
 * is also wrapped in a guard:
 *
 *     WG_GUARD(WF_LABELS) { lr_plate(k, ctx, r); }
 *
 * The body runs once. If it faults inside this DLL, the vectored handler (crash_log.h) puts the thread back after the
 * block, as if the body had ended there, and counts a strike against the feature. Three strikes within five seconds
 * switch the feature off for the rest of the session and record it in dui.fault, so the next launch of the same build
 * starts with that feature off (delete the file to try again). A body that faults in the game's own image cannot be
 * resumed (the game may hold locks), but it is recorded the same way.
 *
 * Rules for a body:
 *   - A local the body assigns and the code after the block reads must be volatile or live behind a pointer: the
 *     block can be left from the middle (it is setjmp-like, so clang keeps such locals in memory only if told).
 *     The simplest body is one call.
 *   - A lock word registered with guard_register_lock (it holds its owner's thread id) that the body took is
 *     released when the body faults; any other flag taken inside the body is still taken after a fault. Guard the
 *     code that reads the game, not the code that publishes.
 *   - Do not call the game's original function inside a block; run it before or after.
 * Without a guard (or with TLS unavailable) a fault behaves as before: logged, then fatal.
 * Requires runtime.h. */
#ifndef WGMOD_FAULT_GUARD_H
#define WGMOD_FAULT_GUARD_H

/* The features a guard can name are the modules. */
#include "modules/list.h"
#define WG_MODULE_NAME(id,symbol,name) name,
static const char *const g_feature_name[WF_COUNT] = {"none", WG_MODULES(WG_MODULE_NAME)};

#define WG_STRIKES        3       /* faults within the window that switch a feature off */
#define WG_STRIKE_WINDOW  5000    /* milliseconds */

/* One live guard: the callee-saved registers and the resume point (guard_enter's return address), the thread's
 * exception chain, and the link to the guard around it. Lives on the guarded function's stack. */
typedef struct wg_guard {
    u32 ebx, esi, edi, ebp, esp, eip, seh;   /* offsets 0..24: the asm below stores them */
    struct wg_guard *prev;
    u32 feature, active, tid, held;   /* held: bit per registered lock this thread already owned when the guard began */
    u32 quiet;                        /* a probe (guard_probe): resumed without a log line, a strike or a marker */
} wg_guard;

static volatile u8 g_feature_off[WF_COUNT];

/* A feature the guards have switched off (or the marker file did): the code that would run its body does nothing,
 * or runs the game's own version. */
#define WG_FEATURE_OFF(feature) (g_feature_off[feature] != 0)

#ifdef WG_HOST_NOGUARD
/* The host tests built for a 64-bit target compile the same sources without the i386 asm: a guard runs its body
 * once and never resumes (the real thing is tested in crash-log.c, a 32-bit build). */
#define WG_GUARD(feature) for (int _wg_run = 1; _wg_run; _wg_run = 0) if (!g_feature_off[feature])
static u32 GetCurrentThreadId(void) { return 1; }
static void guard_register_lock(volatile u32 *word) { (void)word; }
#else

IMPORT u32 WINAPI TlsAlloc(void);
IMPORT void *WINAPI TlsGetValue(u32);
IMPORT BOOL WINAPI TlsSetValue(u32, void *);

#define WG_NO_TLS 0xFFFFFFFFu
static u32 g_guard_tls = WG_NO_TLS;

/* Switches a feature off in the settings that decide whether its hooks act (wgmod.c, after every feature's header). */
static void feature_disable(u32 feature);

/* Where Windows keeps the head of the thread's exception chain (the host tests run on Linux, where fs is null). */
#ifdef _WIN32
#define WG_SEH_HEAD "%fs:0"
#else
#define WG_SEH_HEAD "%gs:0"
#endif

/* setjmp for one guard: returns 0 now, and 1 when the handler later resumes here. The caller's esp after the call
 * after the call is saved so the resume looks the same. */
/* stdcall, so the esp saved is the one the caller has once the call returns, whether it passed the argument by a push
 * (which stdcall's ret 4 pops) or into a reserved area: resuming there is right either way. */
static int __attribute__((naked, noinline, returns_twice, stdcall)) guard_enter(wg_guard *g)
{
    __asm__ volatile(
        "movl 4(%esp), %eax\n\t"
        "movl %ebx, 0(%eax)\n\t"
        "movl %esi, 4(%eax)\n\t"
        "movl %edi, 8(%eax)\n\t"
        "movl %ebp, 12(%eax)\n\t"
        "leal 8(%esp), %ecx\n\t"
        "movl %ecx, 16(%eax)\n\t"
        "movl (%esp), %ecx\n\t"
        "movl %ecx, 20(%eax)\n\t"
        "movl " WG_SEH_HEAD ", %ecx\n\t"
        "movl %ecx, 24(%eax)\n\t"
        "xorl %eax, %eax\n\t"
        "ret $4");
}

/* Lock words (0 = free, else the owner's GetCurrentThreadId) the handler frees for a block that faults inside them. */
#define WG_MAX_LOCKS 4
static volatile u32 *g_guard_lock[WG_MAX_LOCKS];
static u32 g_guard_lock_count;
static void guard_register_lock(volatile u32 *word)
{ if (g_guard_lock_count < WG_MAX_LOCKS) g_guard_lock[g_guard_lock_count++] = word; }

/* The frame must be complete in memory before the code it protects runs, and stay so until it is popped: the handler
 * reads it from a fault, which the compiler cannot see. */
#define WG_FENCE() __asm__ volatile("" ::: "memory")

static int guard_push(wg_guard *g, u32 feature)
{
    g->feature = feature;
    g->active = 0;
    g->quiet = 0;
    if (g_guard_tls == WG_NO_TLS) return 1;   /* runs unprotected, as without guards */
    g->tid = g->held = 0;
    if (g_guard_lock_count) {
        g->tid = GetCurrentThreadId();
        for (u32 i = 0; i < g_guard_lock_count; i++) if (*g_guard_lock[i] == g->tid) g->held |= 1u << i;
    }
    g->prev = TlsGetValue(g_guard_tls);
    g->active = 1;
    TlsSetValue(g_guard_tls, g);
    WG_FENCE();
    return 1;
}

/* After a fault in the block: free the locks this thread took since the guard began. */
static void guard_release_locks(const wg_guard *g)
{
    for (u32 i = 0; i < g_guard_lock_count; i++)
        if (!(g->held & 1u << i)) __sync_bool_compare_and_swap(g_guard_lock[i],g->tid,0);
}

static void guard_leave(wg_guard *g)
{
    WG_FENCE();
    if (g->active) { g->active = 0; TlsSetValue(g_guard_tls, g->prev); }
}

/* ---- reading game memory that may not be there ---- */

/* Whether [p, p+n) can be read: touches the first byte, one byte per page and the last. The touches run under a
 * quiet guard, so a fault is the answer "no" (the vectored handler resumes here without a log line or a strike)
 * rather than an access violation. This replaces IsBadReadPtr, which probes inside kernelbase (and swallows a
 * stack guard-page fault). An answer is only as good as the instant it was given: a block freed a moment later
 * still faults when read, which the guards around the hooks catch. Reads that follow a probe should sit as close
 * to it as they can, and a chain into objects the sim frees can read each hop with probe_copy instead.
 * Without thread-local storage (never in practice) it answers yes. */
static int __attribute__((noinline)) guard_probe(const void *p, u32 n)
{
    u32 a = (u32)p, end = a+n;
    if (!n) return 1;
    if (end < a) return 0;
    if (g_guard_tls == WG_NO_TLS) return 1;
    wg_guard g;
    g.feature = WF_NONE; g.active = 0; g.quiet = 1; g.tid = g.held = 0; g.prev = 0;
    if (guard_enter(&g)) return 0;   /* the handler resumed us after a fault, and has already unlinked g */
    g.prev = TlsGetValue(g_guard_tls);
    g.active = 1;
    TlsSetValue(g_guard_tls,&g);
    WG_FENCE();
    (void)*(volatile const u8 *)a;
    for (u32 q = (a|4095)+1; q != 0 && q < end; q += 4096) (void)*(volatile const u8 *)q;
    (void)*(volatile const u8 *)(end-1);
    WG_FENCE();
    g.active = 0;
    TlsSetValue(g_guard_tls,g.prev);
    return 1;
}
static int probe_readable(const void *p, u32 n) { return guard_probe(p,n); }

/* Copies n bytes of game memory to dst; 0 (dst partly written) when they cannot be read. The read itself is under
 * the guard, so there is no gap between the check and the use. */
static int __attribute__((noinline)) probe_copy(void *dst, const void *src, u32 n)
{
    u32 a = (u32)src;
    if (a+n < a) return 0;
    if (g_guard_tls == WG_NO_TLS) { memcpy(dst,src,n); return 1; }
    wg_guard g;
    g.feature = WF_NONE; g.active = 0; g.quiet = 1; g.tid = g.held = 0; g.prev = 0;
    if (guard_enter(&g)) return 0;
    g.prev = TlsGetValue(g_guard_tls);
    g.active = 1;
    TlsSetValue(g_guard_tls,&g);
    WG_FENCE();
    for (u32 i = 0; i < n; i++) ((u8 *)dst)[i] = ((volatile const u8 *)src)[i];
    WG_FENCE();
    g.active = 0;
    TlsSetValue(g_guard_tls,g.prev);
    return 1;
}

/* The for/if shell runs the body once; the cleanup attribute pops the guard however the block is left. A resumed
 * guard_enter returns 1, which skips the body. */
#define WG_GUARD(feature) \
    for (wg_guard _wg __attribute__((cleanup(guard_leave))) = {0}, *_wg_run = &_wg; _wg_run; _wg_run = 0) \
        if (!g_feature_off[feature] && !guard_enter(&_wg) && guard_push(&_wg, feature))

/* ---- dui.fault: the features to start without, per build ---- */

/* One line per feature: the build stamp in 8 hex digits, a space, the name. Written by the fault handler. */
#define WG_MARKER_NAME "dui.fault"

static u32 marker_hex(const char *s, u32 n, int *ok)
{
    u32 v = 0;
    for (u32 i = 0; i < n; i++) {
        char c = s[i];
        u32 d = c >= '0' && c <= '9' ? (u32)(c-'0') : c >= 'A' && c <= 'F' ? (u32)(c-'A'+10) :
                c >= 'a' && c <= 'f' ? (u32)(c-'a'+10) : 16;
        if (d == 16) { *ok = 0; return 0; }
        v = v << 4 | d;
    }
    *ok = 1;
    return v;
}

/* Bit f of the result: line "STAMP name" of buf names feature f for this stamp. *matched says whether any line
 * did (a file with none is stale: the build changed since). */
static u32 marker_parse(const char *buf, u32 n, u32 stamp, int *matched)
{
    u32 mask = 0;
    *matched = 0;
    for (u32 i = 0; i < n;) {
        u32 end = i;
        while (end < n && buf[end] != '\n' && buf[end] != '\r') end++;
        int ok = 0;
        u32 line_stamp = end-i > 9 ? marker_hex(buf+i,8,&ok) : 0;
        if (ok && buf[i+8] == ' ' && line_stamp == stamp) {
            u32 len = end-i-9;
            for (u32 f = 1; f < WF_COUNT; f++) {
                const char *name = g_feature_name[f];
                u32 j = 0;
                while (name[j] && j < len && buf[i+9+j] == name[j]) j++;
                if (!name[j] && j == len) { mask |= 1u << f; *matched = 1; }
            }
        }
        i = end+1;
    }
    return mask;
}

IMPORT BOOL WINAPI ReadFile(HANDLE, void *, u32, u32 *, void *);
IMPORT BOOL WINAPI DeleteFileA(const char *);

/* Startup: switch off the features an earlier session of this same build tripped. A marker with no line for this
 * build is stale (the build changed since) and is removed. Needs g_dir and the build stamp. */
static void marker_apply(u32 stamp)
{
    char path[300], buf[512];
    path[0] = 0; scat(path,g_dir); scat(path,WG_MARKER_NAME);
    HANDLE h = CreateFileA(path,0x80000000u /*GENERIC_READ*/,3,0,3 /*OPEN_EXISTING*/,0x80,0);
    if (h == (HANDLE)-1) return;
    u32 n = 0;
    if (!ReadFile(h,buf,sizeof buf,&n,0)) n = 0;
    CloseHandle(h);
    int matched;
    u32 mask = marker_parse(buf,n,stamp,&matched);
    if (!matched) { DeleteFileA(path); return; }
    for (u32 f = 1; f < WF_COUNT; f++) if (mask & 1u << f) {
        g_feature_off[f] = 1;
        feature_disable(f);
        log_s("dui: ");
        log_s(g_feature_name[f]);
        log_s(" off: it faulted in an earlier session of this build (delete " WG_MARKER_NAME " to try it again)\n");
    }
}

static volatile u32 g_marker_written;   /* bit per feature already recorded this session */

/* Appends "STAMP name" for a feature; once per feature per session. Called from the fault handler. */
static void marker_write(u32 stamp, u32 feature)
{
    if (feature == WF_NONE || feature >= WF_COUNT || (g_marker_written & 1u << feature)) return;
    g_marker_written |= 1u << feature;
    char path[300], line[48], *p = line;
    path[0] = 0; scat(path,g_dir); scat(path,WG_MARKER_NAME);
    const char *hex = "0123456789ABCDEF";
    for (int i = 7; i >= 0; i--) *p++ = hex[(stamp >> (i*4)) & 15];
    *p++ = ' ';
    for (const char *s = g_feature_name[feature]; *s;) *p++ = *s++;
    *p++ = '\n';
    HANDLE h = CreateFileA(path,0x4 /*FILE_APPEND_DATA*/,3,0,4 /*OPEN_ALWAYS*/,0x80,0);
    if (h == (HANDLE)-1) return;
    u32 w;
    WriteFile(h,line,(u32)(p-line),&w,0);
    CloseHandle(h);
}

#endif   /* WG_HOST_NOGUARD */

#endif
