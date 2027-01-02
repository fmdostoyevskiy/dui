/* Fault handling. The game writes its own minidump on a crash, but dui.log said nothing about it; this vectored
 * handler adds one line per access violation (and other fatal codes) raised in this DLL or in WarGame3.exe: the code,
 * where, what was touched, the registers, the feature a guard names (fault_guard.h), and the stack words that point
 * into this DLL (an approximate call chain).
 *
 * A fault in this DLL under a WG_GUARD is recovered: the context is rewritten to resume after the guarded block and
 * the exception is handled (CONTINUE_EXECUTION). Everything else only logs, and the exception goes on to the game's
 * handlers unchanged; a fault in the game's image under a guard, or in this DLL with none, also records the feature
 * in dui.fault so the next launch of the same build starts without it. Faults in this DLL under a probe
 * (guard_probe, behind mapped_ptr and readable) are resumed silently: the answer is just "not readable".
 * Map an address as `address - base + 0x10000000` against build/dui.map of the same build (the line carries the
 * build's timestamp). Requires runtime.h, game_api.h and fault_guard.h. */
#ifndef WGMOD_CRASH_LOG_H
#define WGMOD_CRASH_LOG_H

IMPORT void *WINAPI AddVectoredExceptionHandler(u32 first, long (WINAPI *handler)(void *));

typedef struct { u32 code, flags; void *chained; u32 address, parameters, information[15]; } fault_record;
typedef struct { fault_record *record; u8 *context; } fault_pointers;
#define FAULT_CTX_EDI 0x9C
#define FAULT_CTX_ESI 0xA0
#define FAULT_CTX_EBX 0xA4
#define FAULT_CTX_EDX 0xA8
#define FAULT_CTX_ECX 0xAC
#define FAULT_CTX_EAX 0xB0
#define FAULT_CTX_EBP 0xB4
#define FAULT_CTX_EIP 0xB8
#define FAULT_CTX_ESP 0xC4

static u32 g_fault_self, g_fault_self_size, g_fault_self_stamp;
static volatile u32 g_fault_ours, g_fault_game, g_fault_busy;
static u32 g_strike_count[WF_COUNT], g_strike_first[WF_COUNT];

static u32 fault_image_size(u32 base) { return base ? *(const u32 *)(base+*(const u32 *)(base+0x3C)+24+56) : 0; }

static void fault_hex(char **p, u32 v)
{
    const char *hex = "0123456789ABCDEF";
    *(*p)++ = '0'; *(*p)++ = 'x';
    for (int i = 7; i >= 0; i--) *(*p)++ = hex[(v >> (i*4)) & 15];
}
static void fault_text(char **p, const char *s) { while (*s) *(*p)++ = *s++; }

/* STATUS_GUARD_PAGE_VIOLATION: a read met a PAGE_GUARD page (the kernel has already cleared the flag). A stale pointer
 * out of sim memory can land on one; IsBadReadPtr used to swallow it. It is only ours to handle when raised by this
 * DLL's own code; the game's own guard pages (stack growth, its allocators) must reach its handlers untouched. */
#define FAULT_GUARD_PAGE 0x80000001u

/* The first code that stops the process unless something handles it. */
static int fault_fatal(u32 code)
{
    return code == 0xC0000005u || code == 0xC000001Du || code == 0xC0000094u || code == 0xC00000FDu ||
           code == 0xC0000096u || code == 0xC0000025u || code == FAULT_GUARD_PAGE;
}

/* What a guard can resume from: reads and writes of bad memory, and a division by zero. Not a blown stack, an
 * illegal instruction or a breakpoint, which say the thread's state is not trustworthy. */
static int fault_recoverable(u32 code) { return code == 0xC0000005u || code == 0xC0000094u || code == FAULT_GUARD_PAGE; }

/* The innermost guard of this thread that is still on its stack (above the faulting esp). A guard left behind by a
 * block that was exited some other way would point at dead stack: those are dropped. */
static wg_guard *fault_frame(u32 esp)
{
    if (g_guard_tls == WG_NO_TLS) return 0;
    wg_guard *g = TlsGetValue(g_guard_tls);
    while (g) {
        if (((u32)g & 3) || (u32)g < esp || (u32)g-esp > 0x4000000u) { g = 0; break; }   /* not live stack: drop all */
        if (g->active && g->esp+0x100 >= esp) break;   /* slack: the caller may re-pad its stack just after guard_enter returns */
        g = g->prev;
    }
    TlsSetValue(g_guard_tls,g);
    return g;
}

#ifdef _WIN32
static void fault_set_seh(u32 chain) { __asm__ volatile("movl %0, %%fs:0" :: "r"(chain)); }
#else
static void fault_set_seh(u32 chain) { (void)chain; }   /* host tests: fs:0 is not an exception chain */
#endif

static long WINAPI fault_handler(void *pointers)
{
    const fault_pointers *e = pointers;
    if (!e || !e->record || !e->context || !fault_fatal(e->record->code)) return 0;
    u8 *ctx = e->context;
    u32 eip = *(const u32 *)(ctx+FAULT_CTX_EIP), esp = *(const u32 *)(ctx+FAULT_CTX_ESP);
    int ours = eip-g_fault_self < g_fault_self_size, game = !ours && eip-IMAGE_LO < IMAGE_HI-IMAGE_LO;
    if (e->record->code == FAULT_GUARD_PAGE && !ours) return 0;
    /* A call through a corrupt pointer (a freed object's vtable slot) faults at the target, which is in neither image.
     * It is ours if a call from this DLL just pushed its return address: the stack top points back into it. */
    u32 called_from = 0;
    if (!ours && !game) {
        if (e->record->code != 0xC0000005u || e->record->parameters < 2 || e->record->information[1] != eip) return 0;
        if (!mapped_ptr((const void *)esp,4) || *(const u32 *)esp-g_fault_self >= g_fault_self_size) return 0;
        called_from = *(const u32 *)esp;
    }
    int mine = ours || called_from;
    wg_guard *frame = fault_frame(esp);
    u32 feature = frame ? frame->feature : WF_NONE;
    int recover = mine && frame && fault_recoverable(e->record->code);
    if (recover && frame->quiet) {   /* a probe (guard_probe): the answer is "unreadable"; nothing to report */
        TlsSetValue(g_guard_tls,frame->prev);
        frame->active = 0;
        goto resume;
    }
    /* One thread logs at a time; a second one meeting it still recovers, just without a line or a strike. */
    int owner = !__sync_lock_test_and_set(&g_fault_busy,1);
    if (owner) {
        int capped = mine ? g_fault_ours >= 16 : g_fault_game >= 4;
        if (mine) g_fault_ours++; else g_fault_game++;
        if (!capped) {
            char line[704], *p = line;
            fault_text(&p,"dui: FAULT ");
            fault_hex(&p,e->record->code);
            fault_text(&p,ours ? " in dui.dll build " : called_from ? " calling a bad address from dui.dll build " : " in WarGame3.exe, dui build ");
            fault_hex(&p,g_fault_self_stamp);
            fault_text(&p," at ");
            fault_hex(&p,eip);
            fault_text(&p,ours ? " (map address " : called_from ? " (called from map address " : " (RVA ");
            fault_hex(&p,ours ? eip-g_fault_self+0x10000000u : called_from ? called_from-g_fault_self+0x10000000u : eip-IMAGE_LO);
            fault_text(&p,")");
            if (e->record->code == 0xC0000005u && e->record->parameters >= 2) {
                fault_text(&p,e->record->information[0] == 0 ? ", read of " : e->record->information[0] == 1 ? ", write to " : ", execute of ");
                fault_hex(&p,e->record->information[1]);
            }
            static const struct { u32 at; const char *name; } regs[] = {
                {FAULT_CTX_EAX," eax "},{FAULT_CTX_ECX," ecx "},{FAULT_CTX_EDX," edx "},{FAULT_CTX_EBX," ebx "},
                {FAULT_CTX_ESI," esi "},{FAULT_CTX_EDI," edi "},{FAULT_CTX_EBP," ebp "},{FAULT_CTX_ESP," esp "}};
            for (u32 i = 0; i < sizeof regs/sizeof regs[0]; i++) {
                fault_text(&p,regs[i].name);
                fault_hex(&p,*(const u32 *)(ctx+regs[i].at));
            }
            fault_text(&p,"\n  feature ");
            fault_text(&p,frame ? g_feature_name[feature] : "none (no guard)");
            fault_text(&p,recover ? ": recovered" : frame ? ": not recoverable" : "");
            /* Stack words inside this DLL: return addresses, nearest first. */
            const u32 *stack = (const u32 *)esp;
            u32 shown = 0;
            if (mapped_ptr(stack,64*4)) {
                fault_text(&p,"\n  callers:");
                for (u32 i = 0; i < 64 && shown < 8; i++)
                    if (stack[i]-g_fault_self < g_fault_self_size) { *p++ = ' '; fault_hex(&p,stack[i]-g_fault_self+0x10000000u); shown++; }
            }
            *p++ = '\n'; *p = 0;
            log_s(line);
        }
        if (recover) {
            u32 now = GetTickCount();
            if (!g_strike_count[feature] || now-g_strike_first[feature] > WG_STRIKE_WINDOW) {
                g_strike_count[feature] = 0; g_strike_first[feature] = now;
            }
            if (++g_strike_count[feature] >= WG_STRIKES && !g_feature_off[feature]) {
                g_feature_off[feature] = 1;
                feature_disable(feature);
                log_s("dui: "); log_s(g_feature_name[feature]);
                log_s(" off for this session after repeated faults; the next launch of this build starts without it\n");
                marker_write(g_fault_self_stamp,feature);
            }
        } else if (frame) {
            marker_write(g_fault_self_stamp,feature);
        }
        __sync_lock_release(&g_fault_busy);
    }
    if (!recover) return 0;   /* EXCEPTION_CONTINUE_SEARCH */
    TlsSetValue(g_guard_tls,frame->prev);
    frame->active = 0;
    guard_release_locks(frame);
resume:
    /* Resume after the guarded block, in the state guard_enter saw, as if it had returned 1. */
    *(u32 *)(ctx+FAULT_CTX_EBX) = frame->ebx;
    *(u32 *)(ctx+FAULT_CTX_ESI) = frame->esi;
    *(u32 *)(ctx+FAULT_CTX_EDI) = frame->edi;
    *(u32 *)(ctx+FAULT_CTX_EBP) = frame->ebp;
    *(u32 *)(ctx+FAULT_CTX_ESP) = frame->esp;
    *(u32 *)(ctx+FAULT_CTX_EIP) = frame->eip;
    *(u32 *)(ctx+FAULT_CTX_EAX) = 1;
    fault_set_seh(frame->seh);
    return -1;   /* EXCEPTION_CONTINUE_EXECUTION */
}

static void install_fault_log(HANDLE self)
{
    g_fault_self = (u32)self;
    g_fault_self_size = fault_image_size(g_fault_self);
    g_fault_self_stamp = *(const u32 *)(g_fault_self+*(const u32 *)(g_fault_self+0x3C)+8);
    g_guard_tls = TlsAlloc();   /* WG_NO_TLS when none is left: guards then run unprotected */
    if (!AddVectoredExceptionHandler(0,fault_handler)) log_s("dui: fault log unavailable\n");
}

#endif
