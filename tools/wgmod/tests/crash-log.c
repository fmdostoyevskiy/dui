/* Fault handling (crash_log.h, fault_guard.h): which faults are reported, the line written, recovery of a guarded
 * block through a real SIGSEGV, strikes and the dui.fault marker. 32-bit host build: guard_enter is i386 asm. */
#define _GNU_SOURCE
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <ucontext.h>
#include <unistd.h>
typedef unsigned int u32;
typedef unsigned char u8;
typedef int BOOL;
typedef void *HANDLE;
#define WINAPI
#define IMPORT
#define IMAGE_LO 0x00400000u
#define IMAGE_HI 0x02268000u
static char logged[8192];
static int lines;
static void log_s(const char *s) { strcat(logged,s); lines++; }
static int mapped_ptr(const void *p, u32 n) { (void)n; return p != 0; }
static char g_dir[300];
static u32 slen(const char *s) { return (u32)strlen(s); }
static void scat(char *d, const char *s) { strcat(d,s); (void)slen; }
static u32 g_tick = 1000;
static u32 GetTickCount(void) { return g_tick; }
static u32 g_thread = 7;
static u32 GetCurrentThreadId(void) { return g_thread; }
static u32 g_tls_value;
static u32 TlsAlloc(void) { return 1; }
static void *TlsGetValue(u32 i) { (void)i; return (void *)(uintptr_t)g_tls_value; }
static BOOL TlsSetValue(u32 i, void *v) { (void)i; g_tls_value = (u32)(uintptr_t)v; return 1; }
static HANDLE CreateFileA(const char *path, u32 access, u32 share, void *sa, u32 how, u32 flags, HANDLE t)
{
    (void)share; (void)sa; (void)flags; (void)t;
    FILE *f = fopen(path,access == 0x4 ? "ab" : "rb");
    (void)how;
    return f ? (HANDLE)f : (HANDLE)-1;
}
static BOOL WriteFile(HANDLE h, const void *b, u32 n, u32 *w, void *o) { (void)o; *w = (u32)fwrite(b,1,n,h); return 1; }
static BOOL ReadFile(HANDLE h, void *b, u32 n, u32 *r, void *o) { (void)o; *r = (u32)fread(b,1,n,h); return 1; }
static BOOL CloseHandle(HANDLE h) { fclose(h); return 1; }
static BOOL DeleteFileA(const char *p) { return remove(p) == 0; }
static u32 g_disabled;
static void feature_disable(u32 feature);
#include "lib/fault_guard.h"
void *AddVectoredExceptionHandler(u32 first, long (*handler)(void *)) { (void)first; (void)handler; return (void *)1; }
#include "core/crash_log.h"
static void feature_disable(u32 feature) { g_disabled |= 1u << feature; }

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n",__FILE__,__LINE__,#c); failed = 1; } } while (0)

/* A real fault, translated to the Windows CONTEXT the handler reads and back again. */
static u32 g_raise_code = 0xC0000005u;   /* what the next real fault is reported as */
static void on_segv(int sig, siginfo_t *info, void *uc_)
{
    ucontext_t *uc = uc_;
    greg_t *r = uc->uc_mcontext.gregs;
    u8 context[716];
    memset(context,0,sizeof context);
#define SET(off,reg) *(u32 *)(context+(off)) = (u32)r[reg]
    SET(FAULT_CTX_EDI,REG_EDI); SET(FAULT_CTX_ESI,REG_ESI); SET(FAULT_CTX_EBX,REG_EBX); SET(FAULT_CTX_EDX,REG_EDX);
    SET(FAULT_CTX_ECX,REG_ECX); SET(FAULT_CTX_EAX,REG_EAX); SET(FAULT_CTX_EBP,REG_EBP); SET(FAULT_CTX_EIP,REG_EIP);
    SET(FAULT_CTX_ESP,REG_ESP);
    fault_record record;
    memset(&record,0,sizeof record);
    record.code = g_raise_code; record.parameters = 2; record.information[1] = (u32)(uintptr_t)info->si_addr;
    fault_pointers pointers = {&record,context};
    if (fault_handler(&pointers) != -1) { signal(sig,SIG_DFL); return; }   /* not recovered: die as before */
#define GET(off,reg) r[reg] = (greg_t)*(u32 *)(context+(off))
    GET(FAULT_CTX_EDI,REG_EDI); GET(FAULT_CTX_ESI,REG_ESI); GET(FAULT_CTX_EBX,REG_EBX); GET(FAULT_CTX_EBP,REG_EBP);
    GET(FAULT_CTX_EIP,REG_EIP); GET(FAULT_CTX_ESP,REG_ESP); GET(FAULT_CTX_EAX,REG_EAX);
}

static volatile int ran, after, seen_after;
/* Faults with the callee-saved registers overwritten, as real code deep in a body would leave them. */
static void __attribute__((noinline)) touch_bad(void)
{
    __asm__ volatile("movl $0xDEAD0001, %%ebx\n\tmovl $0xDEAD0002, %%esi\n\tmovl $0xDEAD0003, %%edi\n\t"
                     "movl $1, 0x10" ::: "ebx", "esi", "edi", "memory");
}
static void __attribute__((noinline)) touch_ok(void) { ran++; }

static int __attribute__((noinline)) guarded(u32 feature, int bad, int a, int b, int c)
{
    int sum = a*3 + b*5 + c*7;   /* values the resumed code still needs: callee-saved registers survive */
    WG_GUARD(WF_LABELS) { touch_ok(); if (bad) touch_bad(); after++; }
    (void)feature;
    return sum + a + b + c;
}

static void __attribute__((noinline)) nested(void)
{
    WG_GUARD(WF_ORDERS) {
        touch_ok();
        WG_GUARD(WF_ARTILLERY) { touch_ok(); touch_bad(); after++; }
        seen_after = 1;   /* the outer block goes on after the inner one is cut short */
    }
}

static void write_stack_fault(u8 *context, fault_record *record, u32 eip, u32 esp)
{
    memset(context,0,716);
    memset(record,0,sizeof *record);
    record->code = 0xC0000005u; record->parameters = 2; record->information[1] = 0x10;
    *(u32 *)(context+FAULT_CTX_EIP) = eip;
    *(u32 *)(context+FAULT_CTX_ESP) = esp;
}

int main(void)
{
    u8 *page = mmap(0,8192,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    u32 *stack = (u32 *)page;
    u8 context[716];
    fault_record record;
    fault_pointers pointers = {&record,context};
    g_fault_self = 0x6A490000; g_fault_self_size = 0x1B8E000; g_fault_self_stamp = 0x6B1E5851;
    memset(&record,0,sizeof record);
    memset(context,0,sizeof context);
    memset(stack,0,4096);
    stack[3] = 0x6A4A8903; stack[7] = 0x12345678; stack[9] = 0x6A4A1000;
    *(u32 *)(context+FAULT_CTX_ESP) = (u32)(uintptr_t)stack;
    *(u32 *)(context+FAULT_CTX_EAX) = 0x84CE15EE;
    snprintf(g_dir,sizeof g_dir,"/tmp/wgmod-test-%d-",(int)getpid());
    char marker[400];
    snprintf(marker,sizeof marker,"%s" WG_MARKER_NAME,g_dir);
    remove(marker);

    /* The 2026-12-13 crash, with no guard: described, not recovered. */
    record.code = 0xC0000005u; record.parameters = 2; record.information[0] = 0; record.information[1] = 0x84CE162Au;
    *(u32 *)(context+FAULT_CTX_EIP) = 0x6A4A8983;
    CHECK(fault_handler(&pointers) == 0);
    CHECK(lines == 1);
    CHECK(strstr(logged,"dui: FAULT 0xC0000005 in dui.dll build 0x6B1E5851 at 0x6A4A8983 (map address 0x10018983)"));
    CHECK(strstr(logged,", read of 0x84CE162A"));
    CHECK(strstr(logged," eax 0x84CE15EE"));
    CHECK(strstr(logged,"feature none (no guard)"));
    CHECK(strstr(logged,"callers: 0x10018903 0x10011000"));
    CHECK(!strstr(logged,"0x12345678"));
    CHECK(!g_fault_busy);

    /* In the game's image: reported with its RVA, and capped at 4. */
    *(u32 *)(context+FAULT_CTX_EIP) = 0x00C95E00;
    record.information[0] = 1;
    for (int i = 0; i < 6; i++) fault_handler(&pointers);
    CHECK(lines == 5);
    CHECK(strstr(logged,"in WarGame3.exe, dui build 0x6B1E5851 at 0x00C95E00 (RVA 0x00895E00), write to"));

    /* Elsewhere (a handled IsBadReadPtr probe in kernelbase) and other codes are ignored. */
    int quiet = lines;
    *(u32 *)(context+FAULT_CTX_EIP) = 0x76CC1234;
    fault_handler(&pointers);
    record.code = 0x80000003u; *(u32 *)(context+FAULT_CTX_EIP) = 0x6A4A8983;
    fault_handler(&pointers);
    CHECK(lines == quiet);
    /* A guard-page violation outside this DLL (the game's own guard pages) goes to the game untouched. */
    record.code = 0x80000001u; *(u32 *)(context+FAULT_CTX_EIP) = 0x00C95E00;
    CHECK(fault_handler(&pointers) == 0);
    *(u32 *)(context+FAULT_CTX_EIP) = 0x76CC1234;
    CHECK(fault_handler(&pointers) == 0);
    CHECK(lines == quiet);
    CHECK(!g_fault_busy);

    /* ---- guards ---- */
    struct sigaction sa;
    memset(&sa,0,sizeof sa);
    sa.sa_sigaction = on_segv; sa.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigaction(SIGSEGV,&sa,0);
    g_fault_self = (u32)(uintptr_t)&main & ~0xFFFFFu; g_fault_self_size = 0x400000;   /* the test's own text */
    g_guard_tls = TlsAlloc();
    logged[0] = 0; lines = 0; g_fault_ours = 0;

    ran = after = 0;
    CHECK(guarded(WF_LABELS,0,1,2,3) == 1*3+2*5+3*7 + 6);   /* no fault: the body runs to its end */
    CHECK(ran == 1 && after == 1 && g_tls_value == 0);

    ran = after = 0;
    CHECK(guarded(WF_LABELS,1,4,5,6) == 4*3+5*5+6*7 + 15);  /* a real SIGSEGV: cut short, the caller's state intact */
    CHECK(ran == 1 && after == 0);
    CHECK(g_tls_value == 0);
    CHECK(strstr(logged,"feature labels: recovered"));
    CHECK(strstr(logged,"read of 0x00000010") || strstr(logged,"write to 0x00000010"));

    ran = after = seen_after = 0;
    nested();
    CHECK(ran == 2 && after == 0 && seen_after == 1 && g_tls_value == 0);
    CHECK(strstr(logged,"feature artillery: recovered"));

    /* Registered lock words (thread id owner): a lock the faulting block took is freed; one taken before it is not. */
    static volatile u32 lock_a, lock_b;
    guard_register_lock(&lock_a); guard_register_lock(&lock_b);
    logged[0] = 0;
    lock_b = g_thread;   /* held by this thread before the guard begins */
    {
        WG_GUARD(WF_ARTILLERY) {
            lock_a = g_thread;   /* taken inside the block */
            touch_bad();
        }
    }
    CHECK(lock_a == 0 && lock_b == g_thread);
    lock_b = 0;
    lock_a = g_thread + 1;   /* another thread's hold is never released */
    {
        WG_GUARD(WF_ARTILLERY) { touch_bad(); }
    }
    CHECK(lock_a == g_thread + 1);
    lock_a = 0;
    g_strike_count[WF_ARTILLERY] = 0; g_feature_off[WF_ARTILLERY] = 0; g_disabled = 0; g_marker_written = 0;
    remove(marker);
    g_tick = 1000;
    g_strike_count[WF_LABELS] = 0;

    /* Strikes: three faults within five seconds switch the feature off and record it; the body no longer runs. */
    g_tick = 1000;
    CHECK(!g_feature_off[WF_LABELS] && !g_disabled);
    guarded(WF_LABELS,1,0,0,0);   /* the second labels fault (the first was above) */
    CHECK(!g_feature_off[WF_LABELS]);
    g_tick = 7000;                /* outside the window: counting starts again */
    guarded(WF_LABELS,1,0,0,0);
    CHECK(!g_feature_off[WF_LABELS]);
    guarded(WF_LABELS,1,0,0,0);
    CHECK(!g_feature_off[WF_LABELS]);
    g_tick = 7100;
    guarded(WF_LABELS,1,0,0,0);
    CHECK(g_feature_off[WF_LABELS] && (g_disabled & 1u << WF_LABELS));
    CHECK(strstr(logged,"dui: labels off for this session after repeated faults"));
    ran = 0;
    CHECK(guarded(WF_LABELS,1,1,1,1) == 15+3);   /* off: the body is skipped without running, without a fault */
    CHECK(ran == 0);
    FILE *f = fopen(marker,"rb");
    char text[200] = {0};
    CHECK(f && fread(text,1,sizeof text-1,f) > 0);
    if (f) fclose(f);
    CHECK(!strcmp(text,"6B1E5851 labels\n"));

    /* The marker: the next launch of this build starts with the feature off; another build's lines are stale. */
    g_feature_off[WF_LABELS] = 0; g_disabled = 0;
    marker_apply(0x6B1E5851);
    CHECK(g_feature_off[WF_LABELS] && (g_disabled & 1u << WF_LABELS) && !g_feature_off[WF_LOS]);
    CHECK(strstr(logged,"dui: labels off: it faulted in an earlier session of this build"));
    g_feature_off[WF_LABELS] = 0; g_disabled = 0;
    marker_apply(0x6B1E5852);   /* a new build */
    CHECK(!g_feature_off[WF_LABELS] && !(g_disabled));
    CHECK(!fopen(marker,"rb"));  /* removed */

    int matched;
    const char *file = "6B1E5851 los\r\n6B1E5851 artillery\nGARBAGE\n6B1E5850 panel\n6B1E5851 loss\n6B1E5851 \n";
    u32 mask = marker_parse(file,(u32)strlen(file),0x6B1E5851,&matched);
    CHECK(matched && mask == (1u << WF_LOS | 1u << WF_ARTILLERY));
    mask = marker_parse(file,(u32)strlen(file),0x11111111,&matched);
    CHECK(!matched && !mask);
    mask = marker_parse("",0,1,&matched);
    CHECK(!matched && !mask);

    /* Not recovered: the game's image under a guard (logged and recorded, not resumed); a stale guard on dead stack. */
    g_feature_off[WF_PANEL] = 0; g_marker_written = 0;
    wg_guard live;
    memset(&live,0,sizeof live);
    live.active = 1; live.feature = WF_PANEL; live.esp = (u32)(uintptr_t)&live;
    g_tls_value = (u32)(uintptr_t)&live;
    write_stack_fault(context,&record,0x00C95E00,(u32)(uintptr_t)&live - 256);   /* esp below the guard: live */
    g_fault_game = 0;
    CHECK(fault_handler(&pointers) == 0);
    CHECK(strstr(logged,"feature panel: not recoverable"));
    f = fopen(marker,"rb");
    memset(text,0,sizeof text);
    CHECK(f && fread(text,1,sizeof text-1,f) > 0);
    if (f) fclose(f);
    CHECK(!strcmp(text,"6B1E5851 panel\n"));
    remove(marker);
    g_tls_value = (u32)(uintptr_t)&live;
    write_stack_fault(context,&record,g_fault_self+0x100,(u32)(uintptr_t)&live + 4096);   /* esp above the guard: dead */
    g_fault_ours = 0;
    CHECK(fault_handler(&pointers) == 0 && g_tls_value == 0);

    /* A call through a corrupt function pointer: the fault is at the target, in neither image, but our call pushed the
     * return address. Contained under a guard; with no guard it is left alone; a jump with no return address in this
     * DLL (the stack top is something else) is not ours. */
    g_tls_value = 0; g_feature_off[WF_LABELS] = 0; g_fault_ours = 0; logged[0] = 0; lines = 0;
    ran = after = 0;
    {
        void (*volatile junk)(void) = (void (*)(void))(uintptr_t)0x12345678;
        WG_GUARD(WF_PANEL) { touch_ok(); junk(); after++; }
    }
    CHECK(ran == 1 && after == 0 && g_tls_value == 0);
    CHECK(strstr(logged,"calling a bad address from dui.dll build 0x6B1E5851 at 0x12345678 (called from map address 0x"));
    CHECK(strstr(logged,"feature panel: recovered"));
    write_stack_fault(context,&record,0x12345678,(u32)(uintptr_t)&live - 256);
    *(u32 *)(context+FAULT_CTX_ESP) = (u32)(uintptr_t)&record.parameters;   /* the stack top: not an address in this DLL */
    record.information[1] = 0x12345678;
    g_tls_value = (u32)(uintptr_t)&live;
    CHECK(fault_handler(&pointers) == 0 && lines == 1);   /* not ours: no new line */

    /* ---- probes: an unreadable answer, silently ---- */
    g_tls_value = 0; g_feature_off[WF_LABELS] = 0; g_feature_off[WF_ARTILLERY] = 0; g_feature_off[WF_ORDERS] = 0;
    g_fault_ours = 0; logged[0] = 0; lines = 0;
    u8 *pages = mmap(0,3*4096,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_32BIT,-1,0);
    CHECK(pages != MAP_FAILED);
    memset(pages,0x5A,3*4096);
    mprotect(pages+2*4096,4096,PROT_NONE);
    CHECK(guard_probe(pages,100) && guard_probe(pages,2*4096) && guard_probe(pages+4090,6));
    CHECK(!guard_probe(pages+4090,4096*2));               /* runs into the unreadable page: middle page touched too */
    CHECK(!guard_probe(pages,3*4096));                    /* the last page only: touched by the per-page loop */
    CHECK(!guard_probe(pages+2*4096,1));
    CHECK(!guard_probe((void *)16,4));
    CHECK(!guard_probe((void *)0xFFFFFFF0u,64));          /* wraps */
    CHECK(guard_probe((void *)16,0));
    CHECK(g_tls_value == 0 && lines == 0 && !logged[0]);  /* no log line, no strike, no marker */
    for (int i = 0; i < 20; i++) guard_probe((void *)16,4);
    CHECK(!g_feature_off[WF_NONE] && g_strike_count[WF_NONE] == 0 && !fopen(marker,"rb"));
    u8 out[64];
    memset(out,0,sizeof out);
    CHECK(probe_copy(out,pages+4000,64) && out[0] == 0x5A && out[63] == 0x5A);
    CHECK(!probe_copy(out,pages+2*4096-8,16) && out[7] == 0x5A);   /* copied up to the page, then stopped */
    CHECK(!probe_copy(out,(void *)16,4));
    CHECK(g_tls_value == 0 && lines == 0);
    /* Inside a guard: the probe's fault is its own, and the block goes on; a later real fault is still the guard's. */
    ran = after = seen_after = 0;
    {
        int answers = 0;
        WG_GUARD(WF_ORDERS) {
            touch_ok();
            answers = guard_probe((void *)16,4) ? 100 : 1;
            answers += guard_probe(pages,64) ? 10 : 0;
            seen_after = answers;
            touch_bad();
            after++;
        }
    }
    CHECK(ran == 1 && seen_after == 11 && after == 0 && g_tls_value == 0);
    CHECK(lines == 1 && strstr(logged,"feature orders: recovered"));   /* only the real fault was logged */
    CHECK(g_strike_count[WF_ORDERS] == 1);
    /* A stale pointer that lands on a PAGE_GUARD page raises STATUS_GUARD_PAGE_VIOLATION: also just "unreadable". */
    g_raise_code = 0x80000001u;
    CHECK(!guard_probe(pages+2*4096,1) && !probe_copy(out,pages+2*4096-8,16));
    CHECK(g_tls_value == 0 && lines == 1);
    g_raise_code = 0xC0000005u;
    munmap(pages,3*4096);

    if (!failed) printf("fault handling: faults described, guarded blocks resumed through a real SIGSEGV, strikes, dui.fault and silent probes: pass\n");
    return failed;
}
