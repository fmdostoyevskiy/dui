/* Exercise the actual installers/cache code with read-only game-address pages
 * and failing Windows APIs. Destructor routing executes native wrappers/thunks
 * with mocked cleanup/free functions; other game callbacks are not executed. */
#define _GNU_SOURCE
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#include <asm/ldt.h>
#include "core/wgmod.c"

static u32 mock_base = WG_IMAGE_BASE;
static u32 protections[WG_IMAGE_SIZE/4096];
static u32 protect_calls, fail_protect, flush_calls, fail_flush, alloc_calls;
static int fail_alloc;
static u32 unreadable_page;

HANDLE WINAPI GetModuleHandleA(const char *name) { (void)name; return (HANDLE)mock_base; }
static char logged[65536];
void WINAPI OutputDebugStringA(const char *s) { if (strlen(logged)+strlen(s) < sizeof logged) strcat(logged,s); }
BOOL WINAPI WriteFile(HANDLE h, const void *p, u32 n, u32 *w, void *o)
{ (void)h; (void)p; (void)o; *w = n; return 1; }
HANDLE WINAPI GetCurrentProcess(void) { return (HANDLE)-1; }
HANDLE WINAPI CreateThread(void *a, u32 stack, u32 (WINAPI *run)(void *), void *with, u32 flags, u32 *id) { (void)a; (void)stack; (void)run; (void)with; (void)flags; (void)id; return 0; }
BOOL WINAPI SetThreadPriority(HANDLE h, int p) { (void)h; (void)p; return 1; }
BOOL WINAPI CloseHandle(HANDLE h) { (void)h; return 1; }
HANDLE WINAPI CreateSemaphoreA(void *a, int first, int most, const char *name) { (void)a; (void)first; (void)most; (void)name; return 0; }
BOOL WINAPI ReleaseSemaphore(HANDLE h, int n, int *before) { (void)h; (void)n; (void)before; return 1; }
u32 WINAPI WaitForSingleObject(HANDLE h, u32 ms) { (void)h; (void)ms; return 1; }
void WINAPI GetSystemInfo(void *out) { ((u32 *)out)[5] = 1; }
BOOL WINAPI VirtualFree(void *p, u32 n, u32 kind) { (void)p; (void)n; (void)kind; return 1; }
void *WINAPI VirtualAlloc(void *p, u32 n, u32 kind, u32 protection)
{
    (void)p; (void)kind; (void)protection;
    alloc_calls++;
    if (fail_alloc) { fail_alloc = 0; return 0; }
    void *mem = mmap(0,n,PROT_READ|PROT_WRITE|PROT_EXEC,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    return mem == MAP_FAILED ? 0 : mem;
}
u32 WINAPI VirtualQuery(const void *p, wg_memory_info *m, u32 size)
{
    u32 at = (u32)p, page = at&~4095u;
    if (size != sizeof *m || page < WG_IMAGE_BASE || page >= WG_IMAGE_BASE+WG_IMAGE_SIZE) return 0;
    memset(m,0,sizeof *m);
    m->base = page; m->size = 4096; m->allocation_base = WG_IMAGE_BASE;
    m->state = 0x1000; m->protect = protections[(page-WG_IMAGE_BASE)/4096];
    return sizeof *m;
}
BOOL WINAPI VirtualProtect(void *p, u32 n, u32 protection, u32 *old)
{
    u32 at = (u32)p;
    assert(!(at&4095) && n == 4096);
    if (++protect_calls == fail_protect) return 0;
    *old = protections[(at-WG_IMAGE_BASE)/4096];
    int prot = PROT_READ|PROT_EXEC;
    if (protection == 0x40) prot |= PROT_WRITE;
    assert(!mprotect(p,n,prot));
    protections[(at-WG_IMAGE_BASE)/4096] = protection;
    return 1;
}
static int list_patches;
static void patch_list_commit(void);
BOOL WINAPI FlushInstructionCache(HANDLE h, const void *p, u32 n)
{
    (void)h;
    if (list_patches && !p && !n) patch_list_commit();   /* patch_commit has just written its transaction */
    return ++flush_calls != fail_flush;
}
static short WINAPI fake_key(int key) { (void)key; return 0; }
void *WINAPI GetProcAddress(HANDLE h, const char *name) { (void)h; (void)name; return fake_key; }
HANDLE WINAPI LoadLibraryA(const char *name) { (void)name; return (HANDLE)1; }
u32 WINAPI GetSystemDirectoryA(char *path, u32 cap) { (void)path; (void)cap; return 0; }
u32 WINAPI GetModuleFileNameW(HANDLE h, unsigned short *path, u32 cap) { (void)h; (void)path; (void)cap; return 0; }
u32 WINAPI GetShortPathNameW(const unsigned short *a, unsigned short *b, u32 n) { (void)a; (void)b; (void)n; return 0; }
int WINAPI WideCharToMultiByte(u32 cp, u32 flags, const unsigned short *s, int n, char *out, int cap, const char *def, BOOL *used)
{ (void)cp; (void)flags; (void)s; (void)n; (void)out; (void)cap; (void)def; (void)used; return 0; }
static u32 test_ms = 1000;
u32 WINAPI GetTickCount(void) { return test_ms; }
u32 WINAPI GetFileAttributesW(const unsigned short *path) { (void)path; return 0x20; }
int WINAPI MultiByteToWideChar(u32 cp, u32 flags, const char *s, int n, unsigned short *out, int cap)
{ (void)cp; (void)flags; (void)s; (void)n; (void)out; (void)cap; return 0; }
u32 WINAPI GetPrivateProfileIntA(const char *section, const char *key, int fallback, const char *path)
{ (void)section; (void)key; (void)path; return (u32)fallback; }
u32 WINAPI GetPrivateProfileStringA(const char *section, const char *key, const char *fallback, char *out, u32 cap, const char *path)
{ (void)section; (void)key; (void)path; snprintf(out,cap,"%s",fallback); return strlen(out); }
static char saved[3][64];
static int save_works = 1;
BOOL WINAPI WritePrivateProfileStringA(const char *section, const char *key, const char *value, const char *path)
{
    assert(strstr(path,"dui.ini"));
    snprintf(saved[0],64,"%s",section); snprintf(saved[1],64,"%s",key); snprintf(saved[2],64,"%s",value);
    return save_works;
}
BOOL WINAPI QueryPerformanceCounter(long long *t) { *t = 1000000; return 1; }
BOOL WINAPI QueryPerformanceFrequency(long long *t) { *t = 1000000; return 1; }
BOOL WINAPI IsBadReadPtr(const void *p, u32 n) { (void)n; return (u32)p < 0x10000; }
static void *tls_value;
u32 WINAPI TlsAlloc(void) { return 1; }
void *WINAPI TlsGetValue(u32 i) { (void)i; return tls_value; }
BOOL WINAPI TlsSetValue(u32 i, void *v) { (void)i; tls_value = v; return 1; }
u32 WINAPI GetCurrentThreadId(void) { return 1; }
BOOL WINAPI ReadFile(HANDLE h, void *b, u32 n, u32 *r, void *o) { (void)h; (void)b; (void)n; (void)o; *r = 0; return 0; }
BOOL WINAPI DeleteFileA(const char *p) { (void)p; return 1; }

static const u32 sites[] = {0xC95E00,0xCA04C0};
static const u8 prefixes[2][5] = {{0x51,0x56,0x57,0x8B,0xF1}, {0x56,0xFF,0x74,0x24,0x08}};

static const u8 *executable_image(void)
{
    static u8 *image;
    if (image) return image;
    FILE *file = fopen("../../Wargame Red Dragon/WarGame3.exe","rb");
    assert(file);
    assert(!fseek(file,0,SEEK_END));
    long length = ftell(file); assert(length > 0);
    rewind(file);
    u8 *raw = malloc((u32)length); assert(raw);
    assert(fread(raw,1,(u32)length,file) == (u32)length); fclose(file);
    image = calloc(1,WG_IMAGE_SIZE); assert(image);
    u32 pe = *(u32 *)(raw+0x3C), opt = pe+24;
    assert(*(u32 *)(raw+opt+56) == WG_IMAGE_SIZE);
    memcpy(image,raw,*(u32 *)(raw+opt+60));
    u32 section = opt+*(unsigned short *)(raw+pe+20);
    for (u32 i = 0; i < *(unsigned short *)(raw+pe+6); i++, section += 40) {
        u32 va = *(u32 *)(raw+section+12), n = *(u32 *)(raw+section+16), off = *(u32 *)(raw+section+20);
        assert(off+n <= (u32)length && va+n <= WG_IMAGE_SIZE);
        memcpy(image+va,raw+off,n);
    }
    free(raw);
    return image;
}

static void fixture(void)
{
    memset(g_handlers,0,sizeof g_handlers);
    assert(!mprotect((void *)WG_IMAGE_BASE,WG_IMAGE_SIZE,PROT_READ|PROT_WRITE));
    memcpy((void *)WG_IMAGE_BASE,executable_image(),WG_IMAGE_SIZE);
    assert(!mprotect((void *)WG_IMAGE_BASE,WG_IMAGE_SIZE,PROT_READ|PROT_EXEC));
    for (u32 i = 0; i < WG_IMAGE_SIZE/4096; i++) protections[i] = 0x20;
    protect_calls = fail_protect = flush_calls = fail_flush = alloc_calls = 0;
    fail_alloc = 0; mock_base = WG_IMAGE_BASE; unreadable_page = 0;
    g_tramp_used = g_patch_total = g_patch_count = g_link_total = g_link_count = 0;
    orig_pm_damage_update = 0; orig_pm_damage_publish = 0;
    assert(validate_game_image());
}

static void unchanged(void)
{
    for (u32 i = 0; i < 2; i++) assert(!memcmp((void *)sites[i],prefixes[i],5));
    assert(g_tramp_used == 0);
    for (u32 i = 0; i < WG_IMAGE_SIZE/4096; i++) assert(protections[i] == 0x20);
}

static void image_checks(void)
{
    fixture(); mock_base += 0x10000;
    assert(!validate_game_image() && !g_game_image_end);
    fixture();
    unreadable_page = WG_IMAGE_BASE+0x1000;
    protections[1] = 1;
    assert(!mprotect((void *)unreadable_page,4096,PROT_NONE));
    assert(!validate_game_image() && !g_game_image_end);
    assert(!bytes_match(unreadable_page,prefixes[0],5));
    fixture();
    assert(!bytes_match(0x50000000,prefixes[0],5));
    assert(!game_image_range(0xFFFFFFFC,8));
    assert(!mprotect((void *)WG_IMAGE_BASE,4096,PROT_READ|PROT_WRITE));
    *(u32 *)(WG_IMAGE_BASE+0x3C) = ~0u;
    assert(!validate_game_image());
    fixture();
    assert(!mprotect((void *)WG_IMAGE_BASE,4096,PROT_READ|PROT_WRITE));
    u32 pe = *(u32 *)(WG_IMAGE_BASE+0x3C);
    *(u32 *)(WG_IMAGE_BASE+pe+24+56) = WG_IMAGE_SIZE-4096;
    assert(!validate_game_image());
}

static void patch_checks(void)
{
    fixture();
    /* A transient first allocation failure must never enable the publishers. */
    g_tramp_mem = 0; fail_alloc = 1;
    patch_begin("test"); install_panel_damage();
    assert(!patch_commit() && alloc_calls == 1); unchanged();
    for (u32 failure = 1; failure <= 2; failure++) {
        fixture(); fail_protect = failure;
        patch_begin("test"); install_panel_damage(); assert(!patch_commit()); unchanged();
    }
    /* Both the trampoline flush and the post-write flush can fail safely. */
    for (u32 failure = 1; failure <= 2; failure++) {
        fixture(); fail_flush = failure;
        patch_begin("test"); install_panel_damage(); assert(!patch_commit()); unchanged();
    }
    fixture();
    patch_begin("test"); install_panel_damage();
    for (u32 i = 0; i < 2; i++) assert(!memcmp((void *)sites[i],prefixes[i],5));
    assert(patch_commit());
    assert(orig_pm_damage_update && orig_pm_damage_publish);
    for (u32 i = 0; i < 2; i++) assert(*(u8 *)sites[i] == 0xE9);
    assert(protect_calls == 4 && g_tramp_used == 64);

    fixture(); fail_protect = 3; /* restoration fails after all writes */
    patch_begin("restore failure"); install_panel_damage(); assert(patch_commit());
    /* Installed detours must retain their original-function trampolines. */
    assert(g_tramp_used == 64 && orig_pm_damage_update && *(u8 *)sites[0] == 0xE9);

    fixture();
    /* Shared vtable pages and a patch crossing a page boundary restore each
     * page's original protection exactly once. */
    patch_begin("test"); patch_u32(0x700FF8,123); patch_u32(0x700FFE,456); patch_u32(0x701008,789);
    assert(patch_commit() && protect_calls == 4);
    assert(protections[(0x700000-WG_IMAGE_BASE)/4096] == 0x20);
    assert(protections[(0x701000-WG_IMAGE_BASE)/4096] == 0x20);
    fixture(); fail_protect = 2;
    patch_begin("test"); patch_u32(sites[0],123); patch_u32(sites[1],456);
    assert(!patch_commit()); unchanged();
    fixture(); patch_begin("test");
    for (u32 i = 0; i <= PATCH_MAX; i++) patch_u32(0x700000+i*4,i);
    assert(!patch_commit()); unchanged();
    fixture(); g_tramp_used = TRAMP_BYTES;
    patch_begin("test"); install_panel_damage(); assert(!patch_commit());
    g_tramp_used = 0; unchanged();
}

/* The registry, on a small function written into the game's image: handlers that run for real. */
typedef int (*chain_fn)(void);
static char chain_trace[32];
static chain_fn chain_next[4], chain_slot_next[2];
static void chain_say(char c) { u32 n = strlen(chain_trace); assert(n+1 < sizeof chain_trace); chain_trace[n] = c; chain_trace[n+1] = 0; }
static int chain_a(void) { chain_say('a'); int v = chain_next[0](); chain_say('A'); return v; }
static int chain_b(void) { chain_say('b'); int v = chain_next[1](); chain_say('B'); return v; }
static int chain_r(void) { chain_say('r'); return 1; }                 /* replaces: never calls on */
static int chain_d(void) { chain_say('d'); return chain_next[3](); }
static int chain_slot_a(void) { chain_say('s'); return chain_slot_next[0](); }
static int chain_slot_b(void) { chain_say('t'); return chain_slot_next[1](); }
#define CHAIN_AT   0x700000u
#define CHAIN_SLOT 0x702000u
static const u8 chain_code[] = {0x55,0x8B,0xEC,0x33,0xC0, 0xB8,7,0,0,0, 0x5D,0xC3};   /* push ebp; mov ebp,esp; xor eax,eax; ... 7 */
static u8 chain_image[2][4096];

static void chain_fixture(void)
{
    fixture();
    assert(!mprotect((void *)CHAIN_AT,3*4096,PROT_READ|PROT_WRITE));
    memcpy((void *)CHAIN_AT,chain_code,sizeof chain_code);
    *(u32 *)CHAIN_SLOT = CHAIN_AT;
    assert(!mprotect((void *)CHAIN_AT,3*4096,PROT_READ|PROT_EXEC));
    memset(chain_next,0,sizeof chain_next); memset(chain_slot_next,0,sizeof chain_slot_next);
    memcpy(chain_image[0],(void *)CHAIN_AT,4096); memcpy(chain_image[1],(void *)CHAIN_SLOT,4096);
}
static int chain_run(const char *trace)
{
    chain_trace[0] = 0;
    int v = ((chain_fn)CHAIN_AT)();
    if (strcmp(chain_trace,trace)) { printf("chain: ran %s, not %s\n",chain_trace,trace); abort(); }
    return v;
}
static int chain_add(const char *who, void *to, void *next, int replaces)
{
    patch_begin(who);
    (replaces ? hook_replace : hook)(CHAIN_AT,chain_code,5,to,next);
    return patch_commit();
}

static void registry_checks(void)
{
    u32 hash = 2166136261u;
    for (u32 i = 0; i < sizeof chain_code; i++) hash = (hash^chain_code[i])*16777619u;
    const wg_fingerprint guard = {CHAIN_AT,sizeof chain_code,hash};

    /* Two that call on: the module installed first is the outer one. */
    chain_fixture();
    assert(chain_run("") == 7);
    assert(chain_add("a",chain_a,&chain_next[0],0) && chain_run("aA") == 7);
    assert(chain_add("b",chain_b,&chain_next[1],0) && chain_run("abBA") == 7);
    /* The game still looks untouched to the checks of a later module, but not to the eye. */
    assert(*(u8 *)CHAIN_AT == 0xE9 && image_matches(&guard) && bytes_match(CHAIN_AT,chain_code,5));
    assert(original_u32(CHAIN_AT) == *(const u32 *)chain_code);
    /* One that replaces goes last, also when a later module joins. */
    assert(chain_add("r",chain_r,&chain_next[2],1) && chain_run("abrBA") == 1);
    assert(chain_add("d",chain_d,&chain_next[3],0) && chain_run("abdrBA") == 1);
    assert(chain_next[2]() == 7);      /* the replacing handler can still reach the game's own */
    /* A second replacement: refused, by name, and nothing else changes. */
    chain_fn spare = chain_a;
    assert(!chain_add("r2",chain_a,&spare,1) && !spare && chain_run("abdrBA") == 1);
    for (u32 i = 0; i < WG_IMAGE_SIZE/4096; i++) assert(protections[i] == 0x20);

    /* The replacement first: a later module goes in front of it, which takes a new jump in the game. */
    chain_fixture();
    assert(chain_add("r",chain_r,&chain_next[2],1) && chain_run("r") == 1);
    assert(chain_add("a",chain_a,&chain_next[0],0) && chain_run("arA") == 1);
    assert(chain_add("b",chain_b,&chain_next[1],0) && chain_run("abrBA") == 1);
    assert(g_patch_total == 1 && g_link_total == 3 && g_tramp_used == TRAMP_ONE);
    assert(image_matches(&guard));
    /* The same with the write refused, and with the flush failing after it: the old chain goes on as it was. */
    for (u32 failure = 0; failure < 2; failure++) {
        chain_fixture();
        assert(chain_add("r",chain_r,&chain_next[2],1));
        if (failure) fail_flush = flush_calls+1; else fail_protect = protect_calls+1;
        assert(!chain_add("a",chain_a,&chain_next[0],0) && !chain_next[0]);
        assert(chain_run("r") == 1 && g_patch_total == 1 && g_link_total == 1);
        assert(chain_add("b",chain_b,&chain_next[1],0) && chain_run("brB") == 1);
    }

    /* A module that fails for another reason leaves the chain it had joined, and every other patch of its own. */
    chain_fixture();
    assert(chain_add("a",chain_a,&chain_next[0],0));
    patch_begin("b");
    assert(hook(CHAIN_AT,chain_code,5,(void *)chain_b,&chain_next[1]) && chain_next[1]);
    assert(hook_slot(CHAIN_SLOT,CHAIN_AT,(void *)chain_slot_a,&chain_slot_next[0]));
    patch_u32(0x50000000,1);           /* no such place */
    assert(!patch_commit() && !chain_next[1] && !chain_slot_next[0]);
    assert(chain_run("aA") == 7 && *(u32 *)CHAIN_SLOT == CHAIN_AT && g_link_total == 1 && g_patch_total == 1);
    /* One module may not take a place twice. */
    patch_begin("c");
    assert(hook(CHAIN_AT,chain_code,5,(void *)chain_b,&chain_next[1]) && !hook(CHAIN_AT,chain_code,5,(void *)chain_d,&chain_next[3]));
    assert(!patch_commit() && chain_run("aA") == 7);

    /* Vtable slots chain the same way, and through a function that is hooked as well. */
    chain_fixture();
    patch_begin("s"); assert(hook_slot(CHAIN_SLOT,CHAIN_AT,(void *)chain_slot_a,&chain_slot_next[0]) && patch_commit());
    patch_begin("t"); assert(hook_slot(CHAIN_SLOT,CHAIN_AT,(void *)chain_slot_b,&chain_slot_next[1]) && patch_commit());
    assert(chain_add("a",chain_a,&chain_next[0],0));
    chain_trace[0] = 0;
    assert((*(chain_fn *)CHAIN_SLOT)() == 7 && !strcmp(chain_trace,"staA"));
    assert(original_u32(CHAIN_SLOT) == CHAIN_AT);
    patch_begin("wrong native");
    assert(!hook_slot(CHAIN_SLOT,CHAIN_AT+1,(void *)chain_slot_a,&spare) && !patch_commit());

    /* Anything else on the same bytes is a conflict, whoever comes second. */
    patch_begin("bytes over a hook"); patch_u32(CHAIN_AT+2,0); assert(!patch_commit());
    patch_begin("slot over a hook"); assert(!hook_slot(CHAIN_AT,original_u32(CHAIN_AT),(void *)chain_b,&spare) && !patch_commit());
    patch_begin("call"); patch_call(0x701000,chain_a); assert(patch_commit());
    patch_begin("the same call"); patch_call(0x701000,chain_b); assert(!patch_commit());
    assert(0x701005+*(u32 *)0x701001 == (u32)chain_a);

    /* A commit that fails at any step leaves the image byte for byte as it was. */
    for (u32 failure = 1; failure <= 3; failure++) {
        chain_fixture();
        if (failure == 3) fail_flush = 2; else fail_protect = failure;
        patch_begin("a");
        hook(CHAIN_AT,chain_code,5,(void *)chain_a,&chain_next[0]);
        hook_slot(CHAIN_SLOT,CHAIN_AT,(void *)chain_slot_a,&chain_slot_next[0]);
        assert(!patch_commit() && !chain_next[0] && !chain_slot_next[0] && !g_patch_total && !g_link_total);
        assert(!memcmp(chain_image[0],(void *)CHAIN_AT,4096) && !memcmp(chain_image[1],(void *)CHAIN_SLOT,4096));
    }
    fixture();
    puts("hook registry: chains, one replacement, conflicts, rollback and checks through other modules' hooks pass");
}

static void label_checks(void)
{
    u8 *a=(u8 *)0x10000000, *b=a, *c;   /* three keys of one home slot */
    const u32 mask = POINTER_MAP_SLOTS-1, home = pointer_hash(a) & mask;
    do b += 16; while ((pointer_hash(b) & mask) != home);
    c = b;
    do c += 16; while ((pointer_hash(c) & mask) != home);
    void *la=(void *)0x30000000, *lb=(void *)0x30010000, *lc=(void *)0x30020000;
    static pointer_map map;
    pointer_map_put(&map,a,la); pointer_map_put(&map,b,lb); pointer_map_drop(&map,a,la);
    for (u32 i = 0; i < 100; i++) pointer_map_put(&map,b,lb);
    pointer_map_drop(&map,b,lb); pointer_map_put(&map,c,lc);
    assert(!pointer_map_get(&map,b) && pointer_map_get(&map,c) == lc);
    /* An older destructor must not clear a new label at the same key. */
    pointer_map_put(&map,b,lc); pointer_map_drop(&map,b,lb); assert(pointer_map_get(&map,b) == lc);
    memset(&map,0,sizeof map);
    pointer_map_put(&map,a,la); pointer_map_put(&map,b,lb); pointer_map_drop_value(&map,la);
    pointer_map_put(&map,b,lc); pointer_map_drop_value(&map,lc); pointer_map_put(&map,c,la);
    assert(!pointer_map_get(&map,b) && pointer_map_get(&map,c) == la);

    /* The stun timer runs on with the wall clock between sim ticks, by at most half a second. */
    long long saved = g_clock_frequency, qpc;
    g_clock_frequency = 1LL << 62;   /* no wall time passes */
    QueryPerformanceCounter(&qpc);
    lr_stun stun = {10,8,12,qpc};
    record_store(&g_lr_stun,la,0,&stun);
    assert(lr_stun_left(la) == .75f && lr_stun_left(lb) == -1);
    stun.qpc = qpc-(1LL << 62); record_store(&g_lr_stun,la,0,&stun);
    assert(lr_stun_left(la) == (6-.5f*g_lr_rate)/8);
    stun.now = 30; record_store(&g_lr_stun,la,0,&stun); assert(lr_stun_left(la) == 0);
    stun.dur = 0; record_store(&g_lr_stun,la,0,&stun); assert(lr_stun_left(la) == -1);
    g_clock_frequency = saved;

    /* Low-fuel blinking is independent of resupply. The cached widget count may be stale. */
    union { u32 align; u8 bytes[0x140]; } feedback = {0};
    *(u32 *)(feedback.bytes + 0xF0) = 1;
    feedback.bytes[0xB4] = 1;
    for (int refilling = 0; refilling < 2; refilling++) {
        int have[8] = {0}, refill[8] = {0};
        feedback.bytes[0xB5] = refilling;
        lr_feedback_state(feedback.bytes, have, refill);
        assert(have[0] && refill[0] == refilling);
        for (u32 i = 1; i < 8; i++) assert(!have[i]);
    }
    *(u32 *)(feedback.bytes + 0xF0) = 0;
    *(u32 *)(feedback.bytes + 0x114) = 1;
    int have[8] = {0}, refill[8] = {0};
    lr_feedback_state(feedback.bytes, have, refill);
    assert(!have[0]);  /* removal takes effect even while vanilla's widget still exists */

    /* Every resource tile draws black glyphs on white (low) or yellow (resupplying). */
    int batch = g_panel_batch;
    g_panel_batch = 1;
    for (u32 index = 0; index < 7; index++) {
        if (index == 2) continue;
        for (int refilling = 0; refilling < 2; refilling++) {
            pdraw d = {0};
            g_pb_n = 0;
            ut_tile(&d, 0, 0, 17, index, refilling);
            assert(g_pb_n > 2 && g_pb[0].argb == 0xFF000000);
            assert(g_pb[1].argb == (refilling ? 0xFFCDD700 : 0xFFD6D6D6));
            for (u32 i = 2; i < g_pb_n; i++) assert(g_pb[i].argb == 0xFF000000);
        }
    }
    g_pb_n = 0;
    g_panel_batch = batch;

    /* Vanilla's share of the feedback list: kept indices only, in list order, flags with them. */
    u8 list[64] = {0}, out[64];
    const u32 order[5] = {3, 7, 2, 0, 9};
    for (u32 i = 0; i < 5; i++) { *(u32 *)(list + 8 * i) = order[i]; list[8 * i + 4] = (u8)(10 + i); }
    assert(lr_keep_entries(list, 5, 1u << 7, out) == 1 && *(u32 *)out == 7 && out[4] == 11);
    assert(lr_keep_entries(list, 5, 1u << 7 | 1u << 2, out) == 2);
    assert(*(u32 *)out == 7 && *(u32 *)(out + 8) == 2 && out[12] == 12);
    assert(lr_keep_entries(list, 5, 1u << 5, out) == 0);

    /* Reject incompatible native layouts at both corrected field boundaries. */
    const u32 fields[] = {0x11B5B8E, 0x11B5CD4};
    for (u32 i = 0; i < sizeof fields / sizeof fields[0]; i++) {
        fixture();
        assert(images_match(g_labels_guards,sizeof g_labels_guards/sizeof g_labels_guards[0]));
        u32 page = fields[i] & ~4095u;
        assert(!mprotect((void *)page, 4096, PROT_READ|PROT_WRITE));
        *(u8 *)fields[i] ^= 1;
        assert(!mprotect((void *)page, 4096, PROT_READ|PROT_EXEC));
        assert(!images_match(g_labels_guards,sizeof g_labels_guards/sizeof g_labels_guards[0]));
    }
    fixture();
}

static void panel_damage_checks(void)
{
    fixture(); g_panel_redraw = 0;
    assert(!module_install(WF_PANEL) && !g_patch_count); unchanged();
    assert(!orig_pm_damage_update && !orig_pm_damage_publish);

    /* Change each dependency independently, including bytes past the original
     * five-byte hook prefixes. No capture hook may be staged on mismatch. */
    for (u32 i = 0; i < sizeof g_pm_damage_guards/sizeof g_pm_damage_guards[0]; i++) {
        fixture();
        u32 at = g_pm_damage_guards[i].at+g_pm_damage_guards[i].n/2;
        assert(!mprotect((void *)(at&~4095u),4096,PROT_READ|PROT_WRITE));
        *(u8 *)at ^= 1;
        assert(!mprotect((void *)(at&~4095u),4096,PROT_READ|PROT_EXEC));
        g_panel_redraw = 1;
        assert(!module_install(WF_PANEL) && !g_panel_redraw);
        assert(!g_patch_count && !g_tramp_used && !alloc_calls && !protect_calls);
        assert(!orig_pm_damage_update && !orig_pm_damage_publish); unchanged();
    }
    fixture();
    u32 at = 0xBFEA80&~4095u;
    protections[(at-WG_IMAGE_BASE)/4096] = 1;
    assert(!mprotect((void *)at,4096,PROT_NONE));
    g_panel_redraw = 1;
    assert(!module_install(WF_PANEL) && !g_panel_redraw);
    assert(!g_patch_count && !g_tramp_used && !alloc_calls && !protect_calls);
    fixture();
    assert(!image_matches(&(wg_fingerprint){0xFFFFFFFC,8,0}));
}

/* Execute the real game's release/switch routines on synthetic UI nodes. No Windows focus APIs or game
 * allocation are involved; the native editor node uses no-op acquired/lost callbacks in this build. */
static void rail_editor_focus_checks(void)
{
    fixture();
    u8 flare[0x100] = {0}, editor[0xC0] = {0}, placement[0x10] = {0};
    u32 owner[8] = {0}, other[8] = {0}, child[8] = {0};
    u32 owner_vt[6] = {0}, child_vt[5] = {0};
    owner_vt[5] = 0x10C3C40;  /* native SetFocusedChild(node) */
    child_vt[4] = 0x731FE0;   /* native no-op lost-focus callback */
    owner[0] = (u32)owner_vt; child[0] = (u32)child_vt;
    *(u32 *)flare = RH_FLARE_VT;
    *(u8 **)(flare+0xD8) = editor;
    *(u8 **)(flare+0xE0) = placement;
    *(u32 *)(editor+0xB0) = 0x19FB0DC;
    *(u8 **)(editor+8) = flare+0x54;
    editor[0x26] = 1;
    g_rh_flare = flare; memset(&g_rh_model,0,sizeof g_rh_model);

    /* Reproduce state 4 + hidden + focused from the player log. SetState alone leaves focus intact. */
    *(u32 *)(flare+0xDC) = 3;
    *(u32 **)(editor+0xB4) = owner; owner[2] = (u32)(editor+0xB0); editor[0xBC] = 3;
    *(u32 **)(editor+0xB8) = child; child[1] = (u32)(editor+0xB0);
    RH_FLARE_STATE(flare,4);
    assert(!rh_editor() && owner[2] == (u32)(editor+0xB0) && *(u32 *)(editor+0xB4));
    rh_editor_unfocus();
    assert(!owner[2] && !*(u32 *)(editor+0xB4) && !*(u32 *)(editor+0xB8) && !child[1]);
    assert(!(editor[0xBC]&1));

    /* Visible custom typing retains focus and its request. Hidden/disabled/detached editors and marker
     * placement release it; an open LoS tool (scenario 4) does not. Placement and the editor's visible flag are preserved by the cleanup. */
    for (int scenario = 0; scenario < 7; scenario++) {
        *(u32 *)(flare+0xDC) = 3;
        *(u8 **)(editor+8) = flare+0x54;
        editor[0x26] = 1; editor[0x27] = 0; placement[0xC] = 0; g_rh_model.tool = 0;
        *(u32 **)(editor+0xB4) = owner; owner[2] = (u32)(editor+0xB0); editor[0xBC] = 3;
        if (scenario == 1) editor[0x26] = 0;
        if (scenario == 2) editor[0x27] = 1;
        if (scenario == 3) *(u32 *)(editor+8) = 0;
        if (scenario == 4) g_rh_model.tool = &los_tool;
        if (scenario == 5) placement[0xC] = 1;
        if (scenario == 6) *(u32 *)(flare+0xDC) = 0;
        rh_editor_unfocus();
        int keeps = scenario == 0 || scenario == 4;
        assert(!!owner[2] == keeps && !!*(u32 *)(editor+0xB4) == keeps && !!(editor[0xBC]&1) == keeps);
        assert(placement[0xC] == (scenario == 5));
        assert(editor[0x26] == (scenario == 1 ? 0 : 1));
    }

    /* A pending request can outlive focus loss; clear it without dropping another widget's focus. */
    *(u32 *)(flare+0xDC) = 4; editor[0xBC] = 3;
    *(u32 *)(editor+0xB4) = 0; owner[2] = (u32)other; other[1] = (u32)owner;
    rh_editor_unfocus(); rh_editor_unfocus();
    assert(!(editor[0xBC]&1) && owner[2] == (u32)other && other[1] == (u32)owner);
    /* A different widget layout is never passed to the native release function. */
    *(u32 *)(editor+0xB0) = 0; editor[0xBC] = 3;
    rh_editor_unfocus(); assert(editor[0xBC] == 3 && owner[2] == (u32)other);
    g_rh_flare = 0; memset(&g_rh_model,0,sizeof g_rh_model);

    /* No rail hooks are staged when one of the new native focus dependencies differs. */
    static const u32 dependencies[] = {0x116DF45,0x19FB0DC,0x10C1D00,0x10C3C40,
                                      0x10C19D0,0x1176970,0x10C3700,0x10C54B0};
    for (u32 i = 0; i < sizeof dependencies/sizeof dependencies[0]; i++) {
        fixture(); g_rail_redraw = 1;
        u32 at = dependencies[i];
        assert(!mprotect((void *)(at&~4095u),4096,PROT_READ|PROT_WRITE));
        *(u8 *)at ^= 1;
        assert(!mprotect((void *)(at&~4095u),4096,PROT_READ|PROT_EXEC));
        assert(!module_install(WF_RAIL) && !g_rail_redraw);
        assert(!g_patch_count && !g_tramp_used && !alloc_calls && !protect_calls);
    }
    puts("rail editor: native focus release, pending requests, visible typing, placement and dependency rejection pass");
    fixture();
}

static void feature_dependency_checks(void)
{
    /* LOS, rail and events share the range-checked fingerprint API. A changed
     * or unreadable dependency must reject installation before any patch or
     * allocation; unreadable pages must never reach the hash byte loop. */
    static const u32 helpers[] = {0xB3B860,0x10C5290,0xBFEDE0};
    for (u32 feature = 0; feature < 3; feature++) for (int unreadable = 0; unreadable < 2; unreadable++) {
        fixture();
        g_los_overlay = g_rail_redraw = g_events_enabled = 1;
        g_events_active = 0;
        u32 at = helpers[feature], page = at&~4095u;
        if (unreadable) {
            protections[(page-WG_IMAGE_BASE)/4096] = 1;
            assert(!mprotect((void *)page,4096,PROT_NONE));
        } else {
            assert(!mprotect((void *)page,4096,PROT_READ|PROT_WRITE));
            *(u8 *)at ^= 1;
            assert(!mprotect((void *)page,4096,PROT_READ|PROT_EXEC));
        }
        if (feature == 0) assert(!module_install(WF_LOS) && !g_los_overlay);
        else if (feature == 1) assert(!module_install(WF_RAIL) && !g_rail_redraw);
        else assert(!module_install(WF_EVENTS) && !g_events_enabled);
        assert(!g_patch_count && !g_tramp_used && !alloc_calls && !protect_calls);
        assert(!g_events_active);
    }
    fixture();
}

static void minimap_checks(void)
{
    fixture(); g_minimap_compass = 0;
    assert(!module_install(WF_MINIMAP) && !g_patch_count && strstr(logged,"minimap off in dui.ini"));
    assert(*(u32 *)(MINIMAP_VT+8) == 0x120DF10);
    g_minimap_compass = 1;
    const u32 dependencies[] = {0x120DF10,0x1210100,0x531870};
    for (u32 i = 0; i < sizeof dependencies/sizeof dependencies[0]; i++) for (int unreadable = 0; unreadable < 2; unreadable++) {
        fixture();
        u32 at = dependencies[i], page = at&~4095u;
        if (unreadable) {
            protections[(page-WG_IMAGE_BASE)/4096] = 1;
            assert(!mprotect((void *)page,4096,PROT_NONE));
        } else {
            assert(!mprotect((void *)page,4096,PROT_READ|PROT_WRITE));
            *(u8 *)at ^= 1;
            assert(!mprotect((void *)page,4096,PROT_READ|PROT_EXEC));
        }
        g_minimap_compass = 1;
        assert(!module_install(WF_MINIMAP) && !g_minimap_compass && strstr(logged,"minimap disabled"));
        assert(!g_patch_count && !g_tramp_used && !alloc_calls && !protect_calls);
        assert(*(u32 *)(MINIMAP_VT+8) == 0x120DF10);
    }
    for (int failure = 0; failure < 3; failure++) {
        fixture();
        if (failure == 1) fail_protect = 1;
        if (failure == 2) fail_flush = 1;
        /* This feature uses shared rendering without requiring the redesigned panel or rail. */
        g_panel_redraw = g_rail_redraw = 0;
        g_minimap_compass = 1;
        assert(module_install(WF_MINIMAP) == !failure && g_minimap_compass == !failure);
        assert(*(u32 *)(MINIMAP_VT+8) == (failure ? 0x120DF10 : (u32)mm_draw_minimap));
        for (u32 i = 0; i < WG_IMAGE_SIZE/4096; i++) assert(protections[i] == 0x20);
    }
    fixture(); g_minimap_compass = 1;
    /* Ground captions take the map's applied rotation, and the world frame when the map does not rotate. */
    {
        static u8 widget[0x100], resource[0x60];
        *(u32 *)widget = MINIMAP_VT; *(float *)(widget+0xC4) = 1; *(u8 **)(widget+0x90) = resource;
        *(float *)(widget+0xD0) = 1.5707963f; resource[0x58] = 1;
        view_follow_minimap(widget);
        assert(g_view_right[0] > -1e-6f && g_view_right[0] < 1e-6f && g_view_right[1] < -.999999f);
        resource[0x58] = 0; view_follow_minimap(widget);
        assert(g_view_right[0] == 1 && g_view_right[1] == 0);
        resource[0x58] = 1; *(float *)(widget+0xC4) = 0; view_follow_minimap(widget); /* hidden: kept */
        assert(g_view_right[0] == 1 && g_view_right[1] == 0);
    }
}

static u8 *panel_destroy_target;
static u32 panel_destroy_calls, panel_free_calls;
static void THISCALL panel_destroy_mock(void *panel)
{
    assert(panel == panel_destroy_target);
    /* Clear BEFORE native cleanup: neither its children nor its allocation
     * need remain readable after this point. */
    assert(!g_panel && !g_wb_panel && !g_wb_ncontrol && !g_wb_nspot);
    assert(!g_wb_pressed.button && !g_pl_click.name);
    panel_destroy_calls++;
}
static void __attribute__((cdecl)) panel_free_mock(void *panel, u32 size)
{
    assert(panel == panel_destroy_target && size == 0x1A8 && panel_destroy_calls);
    assert(!g_panel && !g_wb_panel);
    panel_free_calls++;
}
static void panel_destroy_checks(void)
{
    fixture();
    g_panel_redraw = g_weapon_icons = 1;
    patch_begin("panel destructor"); install_unit_panel();
    assert(patch_commit() && g_panel_dtor_ok && orig_panel_destroy);
    handler_add(WH_PANEL_GONE,WF_PANEL,0,(void *)wb_panel_gone);
    handler_add(WH_PANEL_GONE,WF_WEAPON_ICONS,0,(void *)weapon_icons_forget);
    /* Keep the real deleting wrappers and this-adjusting thunks. Only native
     * cleanup and free are mocked, so routing, return value and flags are real. */
    orig_panel_destroy = panel_destroy_mock;
    u8 jump[5] = {0xE9};
    *(u32 *)(jump+1) = (u32)panel_free_mock-0x1805FC0-5;
    patch_begin("mock panel free"); patch_bytes(0x1805FC0,jump,sizeof jump);
    assert(patch_commit());
    static u8 panel[0x1A8];
    panel_destroy_target = panel;
    *(u32 *)panel = PANEL_VTABLE;
    *(u32 *)(panel+0x68) = 0x1A01250;
    *(u32 *)(panel+0xB8) = 0x1A01264;
    static const u32 offsets[] = {0,0x68,0xB8};
    for (u32 i = 0; i < 3; i++) for (int flags = 0; flags < 2; flags++) {
        g_panel = g_wb_panel = panel;
        g_wb_ncontrol = g_wb_nspot = 1;
        g_wb_pressed.button = panel; g_pl_click.name = 1;
        u32 before = panel_destroy_calls, freed = panel_free_calls;
        void *subobject = panel+offsets[i];
        assert(((fn_dtor)(*(u32 **)subobject)[0])(subobject,flags) == panel);
        assert(panel_destroy_calls == before+1 && panel_free_calls == freed+(u32)flags);
    }
    /* Direct calls to the shared non-deleting body must clear bindings too. */
    g_panel = g_wb_panel = panel;
    ((fn_void)0x11D60A0)(panel);
    assert(panel_destroy_calls == 7 && panel_free_calls == 3);

    fixture(); fail_alloc = 1; g_tramp_mem = 0;
    patch_begin("panel destructor allocation failure"); install_unit_panel();
    assert(!patch_commit() && !g_panel_dtor_ok);
    assert(!memcmp((void *)0x11D60A0,executable_image()+0x11D60A0-WG_IMAGE_BASE,10));
    assert(*(u32 *)PANEL_VTABLE == 0x11D6C50);
    fixture();
}

static void root_input_dependency_checks(void)
{
    /* The redrawn panel's weapon/supply cells are clicked through the HUD root. Without that hook they must go back to
     * the game's own buttons rather than stay bound and dead, and the rail stays off. A helper only the rail calls
     * (the flare SetState) takes nothing from the panel. */
    static const u32 broken[] = {0x10D4F00,0x11DE2A0};
    for (u32 i = 0; i < 2; i++) {
        fixture();
        orig_wpn_publish = 0; orig_panel_draw = 0;
        g_wb_actions_enabled = g_hud_root_ok = g_panel_dtor_ok = 0;
        g_countdown = g_los_overlay = g_orders = g_artillery = g_label_redesign = g_selection = 0;
        g_weapon_icons = g_panel_redraw = g_rail_redraw = g_events_enabled = 1;
        void *page = (void *)(broken[i]&~4095u);
        assert(!mprotect(page,4096,PROT_READ|PROT_WRITE));
        *(u8 *)broken[i] ^= 1;
        assert(!mprotect(page,4096,PROT_READ|PROT_EXEC));
        logged[0] = 0;
        install_game_features();
        assert(orig_panel_draw && g_panel_dtor_ok && *(u32 *)(PANEL_VTABLE+12) == (u32)hk_panel_input && !g_rail_redraw);
        assert(*(u32 *)(HUD_ROOT_VT+12) == (i ? (u32)hk_hud_input : 0x10D4F00));
        assert((g_hud_root_ok != 0) == (i == 1) && (g_wb_actions_enabled != 0) == (i == 1));
        assert(g_handlers[WH_HUD_INPUT].count == i);
        if (!i) assert(strstr(logged,"rail stays off: it needs the HUD root") && strstr(logged,"events stays off: it needs the rail"));
    }
    fixture();
}

/* A module made for another library version stays off and takes along what needs it; the services only it needs are not
 * installed either. */
static void library_version_checks(void)
{
    const u32 major = WG_LIBRARY_MAJOR, minor = WG_LIBRARY_MINOR;
    assert(library_fits(WG_LIBRARY) && library_fits(WG_LIBRARY_AT(major,0)) && !library_fits(0));
    assert(!library_fits(WG_LIBRARY_AT(major,minor+1)) && !library_fits(WG_LIBRARY_AT(major+1,0)) && !library_fits(WG_LIBRARY_AT(major-1,minor)));
    for (u32 i = 1; i < WF_COUNT; i++) assert(library_fits(g_modules[i]->library));
    const struct { u32 library; const char *why; } cases[] = {
        {WG_LIBRARY,0}, {WG_LIBRARY_AT(major,0),0}, {0,"rail stays off: it does not say which library version"},
        {WG_LIBRARY_AT(major,minor+1),"rail stays off: it was made for library version "},
        {WG_LIBRARY_AT(major+1,0),"rail stays off: it was made for library version "},
    };
    const wg_module *rail = g_modules[WF_RAIL];
    for (u32 i = 0; i < sizeof cases/sizeof cases[0]; i++) {
        fixture();
        memset(g_handlers,0,sizeof g_handlers);
        g_hud_root_ok = g_events_active = 0;
        g_countdown = g_los_overlay = g_orders = g_artillery = g_label_redesign = g_selection = g_weapon_icons = g_panel_redraw = 0;
        g_rail_redraw = g_events_enabled = 1;
        wg_module other = *rail;
        other.library = cases[i].library;
        g_modules[WF_RAIL] = &other;
        logged[0] = 0;
        install_game_features();
        int in = !cases[i].why;
        assert(g_hud_root_ok == in && !g_rail_redraw == !in && !g_events_enabled == !in && !g_handlers[WH_HUD_INPUT].count == !in);
        assert(*(u32 *)(HUD_ROOT_VT+12) == (in ? (u32)hk_hud_input : 0x10D4F00));
        if (in) assert(strstr(logged,"rail on"));
        else assert(strstr(logged,cases[i].why) && strstr(logged,"events stays off: it needs the rail") && !strstr(logged,"rail off in"));
        g_modules[WF_RAIL] = rail;
    }
    g_rail_redraw = g_events_enabled = 1;
    fixture();
    puts("library: a module made for another version stays off, with what needs it");
}

static u32 handler_calls[4], handler_order;
static void handler_a(void *r, void *c) { (void)r; (void)c; handler_calls[0] = ++handler_order; }
static void handler_b(void *r, void *c) { (void)r; (void)c; handler_calls[1] = ++handler_order; }
static void handler_c(void *r, void *c) { (void)r; (void)c; handler_calls[2] = ++handler_order; }
static void handler_checks(void)
{
    memset(g_handlers,0,sizeof g_handlers);
    handler_add(WH_HUD_DRAW,WF_RAIL,10,(void *)handler_a);
    handler_add(WH_HUD_DRAW,WF_PANEL,0,(void *)handler_b);
    handler_add(WH_HUD_DRAW,WF_LOS,10,(void *)handler_c);
    handler_add(WH_HUD_DRAW,WF_LOS,10,(void *)handler_c);     /* once */
    assert(g_handlers[WH_HUD_DRAW].count == 3);
    HANDLERS_CALL(WH_HUD_DRAW,hud_draw_fn,(0,0));
    assert(handler_calls[1] == 1 && handler_calls[0] == 2 && handler_calls[2] == 3);
    /* One that is off leaves the others running; one that was rolled back is gone. */
    g_feature_off[WF_RAIL] = 1; handler_order = 0; memset(handler_calls,0,sizeof handler_calls);
    HANDLERS_CALL(WH_HUD_DRAW,hud_draw_fn,(0,0));
    assert(handler_calls[1] == 1 && !handler_calls[0] && handler_calls[2] == 2);
    g_feature_off[WF_RAIL] = 0; handlers_drop(WF_PANEL); assert(g_handlers[WH_HUD_DRAW].count == 2);
    memset(g_handlers,0,sizeof g_handlers);
    puts("handlers: order, guards and removal pass");
}

static int zn_camp;
static void *THISCALL zn_mock(void *dico, void *out, u32 zone, int camp, int letter)
{
    assert(dico == (void *)1 && zone == 3 && letter == -1);
    zn_camp = camp;
    return out;
}

static void zone_name_checks(void)
{
    fixture(); g_zone_names_fixed = 0;
    assert(!module_install(WF_ZONE_NAMES) && !g_patch_count);
    for (int camp = 0; camp < 2; camp++) {
        fixture(); g_zone_names = camp; g_zone_names_fixed = 1;
        assert(module_install(WF_ZONE_NAMES));
        u32 target = ZN_CALL+5+*(u32 *)(ZN_CALL+1);
        assert(target == (u32)zn_name);
        assert(!mprotect((void *)(0xCBBA30&~4095u),4096,PROT_READ|PROT_WRITE|PROT_EXEC));
        *(u8 *)0xCBBA30 = 0xE9;
        *(u32 *)(0xCBBA30+1) = (u32)zn_mock-0xCBBA30-5;
        int out;
        assert(((zn_name_fn)target)((void *)1,&out,3,!camp,-1) == &out && zn_camp == camp);
        feature_disable(WF_ZONE_NAMES);     /* the game's own choice again */
        assert(((zn_name_fn)target)((void *)1,&out,3,!camp,-1) == &out && zn_camp == !camp);
    }
    fixture();
    assert(!mprotect((void *)(0xCBBA30&~4095u),4096,PROT_READ|PROT_WRITE));
    *(u8 *)0xCBBA30 ^= 1;
    g_zone_names_fixed = 1;
    assert(!module_install(WF_ZONE_NAMES) && !g_zone_names_fixed && !g_patch_count);
    fixture();
    puts("objective names: off by default, either camp forced, dependency rejection passes");
}

static void executable_checks(void)
{
    /* Install the real feature groups against the shipped PE, without executing
     * its code. This catches interactions between fingerprints and staging. */
    fixture();
    orig_wpn_publish = 0;
    g_countdown = g_weapon_icons = g_panel_redraw = g_rail_redraw = g_events_enabled = 1;
    g_los_overlay = g_label_redesign = g_label_lock_tile = 1;
    install_game_features();
    assert(orig_pm_damage_update && orig_pm_damage_publish);
    assert(orig_damage_tick && *(u8 *)DAMAGE_TICK == 0xE9);
    assert(g_panel_dtor_ok && orig_icon_dtor && orig_set_refit_bar && orig_icon_draw);
    assert(g_los_overlay && orig_cursor_input && orig_cursor_feedback && orig_world_proxy_update && orig_world_proxy_destroy);
    assert(*(u8 *)0xBDFEF0 == 0xE9 && *(u8 *)0xBDE0D0 == 0xE9);
    assert(orig_los_battle_ctor && orig_los_battle_dtor && orig_los_armory_ctor);
    assert(*(u8 *)0x11E8A60 == 0xE9 && *(u8 *)0x11EA500 == 0xE9 && *(u8 *)0x12C9600 == 0xE9);
    assert(orig_wpn_publish && orig_panel_draw && g_wb_actions_enabled);
    assert(g_events_active && g_rail_redraw && g_label_redesign && orig_dmg_label && orig_crit_build);
    assert(!memcmp((void *)0x11DE900, executable_image()+0x11DE900-WG_IMAGE_BASE, 0x12C));
    assert(*(u8 *)0xC95E00 == 0xE9 && *(u8 *)0xCA04C0 == 0xE9);
    assert(orig_panel_destroy && *(u8 *)0x11D60A0 == 0xE9);
    assert(*(u32 *)(PANEL_VTABLE) == 0x11D6C50);
    assert(*(u32 *)(UL_LABEL_VT) == (u32)lr_label_dtor);
    assert(*(u32 *)(LR_FEEDBACK_VT+8) == (u32)lr_feedback_draw && *(u32 *)(LR_AIM_VT+8) == (u32)lr_aim_draw);
    assert(*(u32 *)(LP_ICON_VT+8) == (u32)lp_icon_draw && *(u32 *)(LR_TEXT_VT+8) == (u32)lr_text_draw);
    /* The HUD root's service comes before the rail, the minimap's rotation is read after the compass. */
    assert(*(u32 *)(HUD_ROOT_VT+8) == (u32)hk_hud_draw && orig_hud_draw == rh_draw_main && (u32)rh_main_draw == 0x11FA310);
    assert(*(u32 *)(ST_LISTENER_VT) == (u32)st_menu_button);
    assert(*(u32 *)(MINIMAP_VT+8) == (u32)hk_camera_minimap && orig_camera_minimap == mm_draw_minimap);
    for (u32 i = 0; i < 3; i++)
        assert(g_income_calls[i]+5+*(u32 *)(g_income_calls[i]+1) ==
               (i == 2 ? (u32)income_format_shared : (u32)income_format));
    assert(INCOME_SPLIT_CALL+5+*(u32 *)(INCOME_SPLIT_CALL+1) == (u32)income_split_hook);
    assert(INCOME_MODULE_CALL+5+*(u32 *)(INCOME_MODULE_CALL+1) == (u32)income_module_hook);
    assert(*(u8 *)0xC95040 == 0xE9);
    /* The event log leaves the stock red notifications: minimap warnings, removal trails, own-loss effect. */
    assert(!memcmp((void *)0x120BA40, executable_image()+0x120BA40-WG_IMAGE_BASE, 6));
    assert(!memcmp((void *)0x120850B, executable_image()+0x120850B-WG_IMAGE_BASE, 5));
    assert(!memcmp((void *)0xC9C03A, executable_image()+0xC9C03A-WG_IMAGE_BASE, 5));
    /* LoS: SC_KEYMENU routed to the return-0 case; the rest of the table untouched. */
    assert(*(u8 *)0x7D1DC8 == 2 && *(u32 *)(0x7D1DB8+2*4) == 0x7D1CDA);
    assert(!memcmp((void *)0x7D1DC9, executable_image()+0x7D1DC9-WG_IMAGE_BASE, 0x70));
    for (u32 i = 0; i < WG_IMAGE_SIZE/4096; i++) assert(protections[i] == 0x20);
}

static void income_unchanged(void)
{
    for (u32 i = 0; i < 3; i++)
        assert(!memcmp((void *)g_income_calls[i], executable_image()+g_income_calls[i]-WG_IMAGE_BASE, 5));
    assert(!memcmp((void *)INCOME_SPLIT_CALL, executable_image()+INCOME_SPLIT_CALL-WG_IMAGE_BASE, 5));
    assert(!memcmp((void *)INCOME_MODULE_CALL, executable_image()+INCOME_MODULE_CALL-WG_IMAGE_BASE, 5));
}


static u32 income_allocations, income_frees, income_string_frees, income_fallbacks;
static int income_oom;
static void *__attribute__((cdecl)) income_alloc_mock(u32 n)
{
    assert(n == 0x44);
    income_allocations++;
    return income_oom ? 0 : malloc(n);
}
static void *THISCALL income_string_mock(void *out, void *string)
{
    /* Model the interned string's ownership, retaining the input independently
     * of income_format's stack. The native copy/text/destructor code stays real. */
    char *copy = malloc(4+slen(string)+1); assert(copy);
    *(u32 *)copy = 1;
    memcpy(copy+4, string, slen(string)+1);
    *(void **)out = copy;
    return out;
}
static void THISCALL income_string_release_mock(void *value)
{
    u32 *string = *(u32 **)value;
    if (string && !--*string) { free(string); income_string_frees++; }
}
static void __attribute__((cdecl)) income_free_mock(void *obj, u32 n)
{ assert(n == 0x44); free(obj); income_frees++; }
static void *__attribute__((cdecl)) income_fallback_mock(void *out, void *format, const int *value)
{
    assert(format && *value == 79);
    income_fallbacks++;
    *(u32 *)out = 0x1234;
    return out;
}
static void income_mock_at(u32 at, void *fn)
{
    u8 jump[5] = {0xE9};
    *(u32 *)(jump+1) = (u32)fn-at-5;
    patch_bytes(at, jump, sizeof jump);
}

static float damage_max = 800;
static u8 damage_ui[3][0x24];
static float THISCALL damage_max_mock(void *mod) { (void)mod; return damage_max; }
static void *THISCALL damage_module_mock(void *unit, u32 key)
{ (void)unit; return key == 1 ? damage_ui[0] : 0; }
static u32 damage_updates, damage_publishes;
static void THISCALL damage_update_mock(void *mod)
{ damage_updates++; *(float *)((u8 *)mod + 0x190) = 200.25f; }
static void THISCALL damage_publish_mock(void *mod, void *arg)
{ assert(mod && arg == mod); damage_publishes++; }

static void panel_damage_snapshot_checks(void)
{
    fixture();
    patch_begin("panel damage mocks");
    income_mock_at(0xBFEA80, damage_max_mock);
    income_mock_at(0x131B2E0, damage_module_mock);
    assert(patch_commit());
    memset(g_pm_damage_heads,0,sizeof g_pm_damage_heads); g_pm_damage.gen = 0;
    u8 mod[0x1B4] = {0}, bridge[0x24] = {0}, unit[8] = {0}, keys[0x1A4] = {0};
    *(void **)(mod+0xC) = bridge;
    for (u32 i = 0; i < 3; i++) {
        *(void **)(bridge+0x18+4*i) = damage_ui[i];
        *(u32 *)(damage_ui[i]+0x20) = 1;
    }
    *(int *)(mod+0x1B0) = 1;
    *(u32 *)(keys+UNIT_KEY_DAMAGE) = 1;
    pm_damage_data d;
    assert(!record_find(&g_pm_damage,damage_ui[0],&d) && !record_find(&g_pm_damage,0,&d));
    orig_pm_damage_update = damage_update_mock;
    orig_pm_damage_publish = damage_publish_mock;
    hk_pm_damage_update(mod);
    assert(damage_updates == 1);
    for (u32 i = 0; i < 3; i++) {
        assert(record_find(&g_pm_damage,damage_ui[i],&d) && d.supp == 201 && d.max == 800);
        assert(*(u32 *)(damage_ui[i]+0x20) == 1); /* no packed game state */
    }
    pm_model model = {0};
    pm_unit_read(&model,0,unit,keys,0,1);
    assert(model.u[0].has_morale && model.u[0].morale == 1 && model.u[0].supp == 201 && model.u[0].supp_max == 800);
    model.enemy = 1;
    pm_unit_read(&model,0,unit,keys,0,1);
    assert(model.u[0].morale == 1 && model.u[0].supp == -1);

    *(float *)(mod+0x190) = 0;
    hk_pm_damage_publish(mod,mod);
    assert(damage_publishes == 1 && record_find(&g_pm_damage,damage_ui[0],&d) && !d.supp);
    /* In-flight bridge rotation preserves the prior complete buffer set. */
    *(void **)(bridge+0x18) = damage_ui[1];
    *(float *)(mod+0x190) = 0.01f;
    pm_damage_capture(mod);
    assert(record_find(&g_pm_damage,damage_ui[0],&d) && d.supp == 1);
    damage_max = 4000.4f; *(float *)(mod+0x190) = 1133.5f;
    pm_damage_capture(mod);
    assert(record_find(&g_pm_damage,damage_ui[0],&d) && d.supp == 1134 && d.max == 4000);
    damage_max = 10000; *(float *)(mod+0x190) = 40000;
    pm_damage_capture(mod);
    assert(record_find(&g_pm_damage,damage_ui[0],&d) && d.supp == 32767 && d.max == 8191);
    damage_max = 0; *(float *)(mod+0x190) = -1;
    pm_damage_capture(mod);
    assert(record_find(&g_pm_damage,damage_ui[0],&d) && !d.supp && d.max == 1);

    /* A reused native buffer selects the newest copy; a busy slot is never read. */
    u8 bridge2[0x24] = {0};
    for (u32 i = 0; i < 3; i++) *(void **)(bridge2+0x18+4*i) = damage_ui[i];
    *(void **)(mod+0xC) = bridge2;
    damage_max = 800; *(float *)(mod+0x190) = 42;
    pm_damage_capture(mod);
    assert(record_find(&g_pm_damage,damage_ui[0],&d) && d.supp == 42);
    for (u32 i = 0; i < PM_DAMAGE_SLOTS; i++) if (g_pm_damage_heads[i].key) g_pm_damage_heads[i].seq |= 1;
    assert(!record_find(&g_pm_damage,damage_ui[0],&d));
    memset(g_pm_damage_heads,0,sizeof g_pm_damage_heads);
    model.enemy = 0;
    pm_unit_read(&model,0,unit,keys,0,1);
    assert(model.u[0].morale == 1 && model.u[0].supp == -1);
    /* Calm and never suppressed: zero, not "unknown". The damage tick then supplies the copy. */
    *(u32 *)(damage_ui[0]+0x20) = 0;
    pm_unit_read(&model,0,unit,keys,0,1);
    assert(!model.u[0].morale && !model.u[0].supp && model.u[0].supp_max == 1);
    *(u32 *)(damage_ui[0]+0x20) = 1;
    orig_damage_tick = damage_publish_mock; g_label_redesign = 0; g_panel_redraw = 1;
    handler_add(WH_DAMAGE_TICK,WF_PANEL,0,(void *)pm_damage_tick);
    hk_damage_tick(mod,mod);
    assert(damage_publishes == 2 && record_find(&g_pm_damage,damage_ui[0],&d) && d.supp == 42);
    memset(g_pm_damage_heads,0,sizeof g_pm_damage_heads);

    /* Full probe runs evict the oldest entry and never inherit its values. */
    u32 h = pointer_hash(bridge2) & (PM_DAMAGE_SLOTS-1);
    g_pm_damage.gen = 100;
    for (u32 i = 0; i < 16; i++) {
        u32 k = (h+i)&(PM_DAMAGE_SLOTS-1);
        record_head *e = &g_pm_damage_heads[k];
        e->key = (void *)(0x30000000+16*i); e->gen = 90+i;
        e->alias[0] = (void *)(0x31000000+16*i); g_pm_damage_values[k].supp = 999;
    }
    pm_damage_capture(mod);
    assert(g_pm_damage_heads[h].key == bridge2 && record_find(&g_pm_damage,damage_ui[0],&d) && d.supp == 42);
    assert(!record_find(&g_pm_damage,(void *)0x31000000,&d));
    fixture();
    puts("panel suppression: copied values, stock states, enemy filtering, bridge rotation, reuse and eviction pass");
}

static u32 income_publishes;
static void THISCALL income_publish_mock(void *module) { (void)module; income_publishes++; }
static u32 income_vtable[0x60/4];
static u8 income_ui[3][0x60], income_bridge[0x24], income_mod[0x50];

/* Runs the native 0xC1D9F0 division through the redirect, then formats the shared income. */
static const char *income_shared_text(u32 total, int players, u32 shown_extra, const void *ui)
{
    static char text[16];
    *(u32 *)(income_mod+0x48) = total;
    income_split_hook(income_mod, players);
    u32 share = *(u32 *)(income_mod+0x4C);
    for (u32 i = 0; i < 3; i++) *(u32 *)(income_ui[i]+0x5C) = share;
    g_income_ui = ui;
    u32 format_refs = 1, format[4] = {2,0,(u32)&format_refs,0}, out[4];
    int value = (int)(share + shown_extra);
    assert(income_format_shared(out, format, &value) == out);
    u32 *obj = (u32 *)out[3];
    memcpy(text, (char *)obj[8]+4, slen((char *)obj[8]+4)+1);
    TextDtor(out);
    return text;
}

static void *THISCALL income_module_mock(void *proxy, u32 key)
{ (void)proxy; return key == 1 ? income_ui[0] : 0; }

static void income_split_checks(void)
{
    memset(g_income_split_heads, 0, sizeof g_income_split_heads); g_income_split.gen = 0;
    for (u32 i = 0; i < sizeof income_vtable/4; i++) income_vtable[i] = (u32)income_publish_mock;
    memset(income_mod, 0, sizeof income_mod);
    *(u32 **)income_mod = income_vtable;
    *(void **)(income_mod+0xC) = income_bridge;
    for (u32 i = 0; i < 3; i++) *(void **)(income_bridge+0x18+4*i) = income_ui[i];
    assert(!__builtin_strcmp(income_shared_text(7,2,0,income_ui[0]),"3.5"));
    assert(*(u32 *)(income_mod+0x4C) == 3 && *(u32 *)(income_mod+0x48) == 3 && income_publishes == 1);
    assert(!__builtin_strcmp(income_shared_text(7,2,0,income_ui[2]),"3.5"));   /* any of the bridge's buffers */
    assert(!__builtin_strcmp(income_shared_text(7,2,2,income_ui[1]),"5.5"));   /* stock mode-2 addition kept */
    assert(!__builtin_strcmp(income_shared_text(7,3,0,income_ui[0]),"2.3"));
    assert(!__builtin_strcmp(income_shared_text(8,3,0,income_ui[0]),"2.7"));
    assert(!__builtin_strcmp(income_shared_text(14,2,0,income_ui[0]),"7.0"));
    assert(!__builtin_strcmp(income_shared_text(1,2,0,income_ui[0]),"0.5"));
    assert(!__builtin_strcmp(income_shared_text(199,20,0,income_ui[0]),"10.0")); /* 9.95 rounds up with carry */
    assert(!__builtin_strcmp(income_shared_text(0,0,0,income_ui[0]),"0.0"));   /* no players: native zero */
    assert(!__builtin_strcmp(income_shared_text(7,2,0,income_ui[0]+4),"3.0"));  /* unknown module */
    assert(!__builtin_strcmp(income_shared_text(7,2,0,0),"3.0"));
    /* A UI copy that is behind the sim (different share) keeps the whole number it shows. */
    *(u32 *)(income_mod+0x48) = 9; income_split_hook(income_mod, 2);
    *(u32 *)(income_ui[0]+0x5C) = 3; g_income_ui = income_ui[0];
    { u32 refs = 1, format[4] = {2,0,(u32)&refs,0}, out[4]; int value = 3;
      income_format_shared(out, format, &value);
      assert(!__builtin_strcmp((char *)((u32 *)out[3])[8]+4,"3.0")); TextDtor(out); }
    /* During buffer rotation the last complete set is kept. */
    *(void **)(income_bridge+0x1C) = 0;
    assert(!__builtin_strcmp(income_shared_text(5,2,0,income_ui[1]),"2.5"));
    *(void **)(income_bridge+0x1C) = income_ui[1];
    /* The module lookup redirect remembers what ProdMenu::Update read. */
    g_income_ui = 0;
    patch_begin("income module mock");
    income_mock_at(0x131B2E0, income_module_mock);
    assert(patch_commit());
    assert(income_module_hook((void *)1, 1) == income_ui[0] && g_income_ui == income_ui[0]);
    assert(!income_module_hook((void *)1, 2) && !g_income_ui);
    puts("income: exact shared income captured from the native division, rounded, matched and rejected as expected");
}

static void income_checks(void)
{
    fixture(); g_income_decimals = 0;
    assert(!module_install(WF_INCOME) && !g_patch_count); income_unchanged();
    for (u32 i = 0; i < sizeof g_income_guards/sizeof g_income_guards[0]; i++) {
        fixture();
        u32 at = g_income_guards[i].at, page = at&~4095u;
        assert(!mprotect((void *)page,4096,PROT_READ|PROT_WRITE));
        *(u8 *)at ^= 1;
        assert(!mprotect((void *)page,4096,PROT_READ|PROT_EXEC));
        g_income_decimals = 1;
        assert(!module_install(WF_INCOME) && !g_income_decimals && !g_patch_count);
        income_unchanged();
    }
    fixture(); fail_protect = 1; g_income_decimals = 1; /* every redirect must install, or none */
    assert(!module_install(WF_INCOME) && !g_income_decimals); income_unchanged();
    fixture(); fail_flush = 1; g_income_decimals = 1;
    assert(!module_install(WF_INCOME) && !g_income_decimals); income_unchanged();
    g_income_decimals = 1;

    fixture();
    for (u32 i = 0; i < sizeof g_income_split_guards/sizeof g_income_split_guards[0]; i++) {
        fixture();
        u32 at = g_income_split_guards[i].at, page = at&~4095u;
        assert(!mprotect((void *)page,4096,PROT_READ|PROT_WRITE));
        *(u8 *)at ^= 1;
        assert(!mprotect((void *)page,4096,PROT_READ|PROT_EXEC));
        patch_begin("income without split"); install_income();
        assert(g_patch_count == 3 && patch_commit());
        for (u32 j = 0; j < 3; j++)
            assert(g_income_calls[j]+5+*(u32 *)(g_income_calls[j]+1) == (u32)income_format);
        assert(!memcmp((void *)INCOME_SPLIT_CALL, executable_image()+INCOME_SPLIT_CALL-WG_IMAGE_BASE, 5));
        assert(!memcmp((void *)INCOME_MODULE_CALL, executable_image()+INCOME_MODULE_CALL-WG_IMAGE_BASE, 5));
    }
    fixture();
    patch_begin("income"); install_income(); assert(g_patch_count == 5 && patch_commit());
    g_income_ui = 0;
    patch_begin("income engine mocks");
    income_mock_at(0x528A20, income_alloc_mock);
    income_mock_at(0x4E6B00, income_string_mock);
    income_mock_at(0x4F9270, income_string_release_mock);
    income_mock_at(0x4F92A0, income_string_release_mock);
    income_mock_at(0x1805FC0, income_free_mock);
    income_mock_at(0x1184CB0, income_fallback_mock);
    assert(patch_commit());
    static const int values[] = {0,7,79,10000,-7,2147483647,(-2147483647-1)};
    static const char *expected[] = {"0.0","7.0","79.0","10000.0","-7.0","2147483647.0","-2147483648.0"};
    for (u32 site = 0; site < 3; site++) for (u32 i = 0; i < sizeof values/sizeof values[0]; i++) {
        income_fn_format fn = (income_fn_format)(g_income_calls[site]+5+*(u32 *)(g_income_calls[site]+1));
        assert(fn == (site == 2 ? income_format_shared : income_format));
        u32 format_string_refs = 1;
        u32 format[4] = {2,0,(u32)&format_string_refs,0}, out[4], held[4];
        int value = values[i];
        assert(fn(out, format, &value) == out);
        u32 *obj = (u32 *)out[3];
        assert(out[0] == 4 && obj[0] == INCOME_VT_TEXT_STRING && obj[1] == 1);
        assert(obj[2] == INCOME_VT_ARG_TEXT && obj[7] == INCOME_VT_ARG_STRING);
        assert(!memcmp(&obj[3],format,sizeof format) && format_string_refs == 2);
        for (int j = 9; j < 17; j++) assert(obj[j] == VT_ARG_NONE);
        assert(!__builtin_strcmp((char *)obj[8]+4,expected[i]));
        /* Retain the result as a widget would, then destroy the caller's text.
         * Real native copy / refcount / deleting destructor routines execute.
         * The formatted argument and copied format must survive until held dies. */
        IncomeTextCopy(held,out);
        TextDtor(out);
        memset(format,0,sizeof format); value = 0;
        assert(obj[1] == 1 && format_string_refs == 2);
        assert(!__builtin_strcmp((char *)obj[8]+4,expected[i]));
        TextDtor(held);
        assert(format_string_refs == 1);
    }
    assert(income_allocations == 21 && income_frees == 21 && income_string_frees == 21);
    income_oom = 1;
    int value = 79; u32 format[4] = {0}, out[4] = {0};
    assert(income_format(out,format,&value) == out && out[0] == 0x1234);
    assert(income_fallbacks == 1 && income_frees == 21);
    income_oom = 0;
    income_split_checks();
    fixture();
    puts("income: all three calls, signed values, retained text ownership, dependency rejection and rollback pass");
}

/* Each [labels] part off leaves vanilla's element and installs none of its hooks; stun stripes need the crit line. */
static void label_option_checks(void)
{
    fixture();
    orig_crit_build = orig_dmg_label = 0; orig_dmg_unit = 0;
    g_label_redesign = g_label_stun_stripes = 1;
    g_label_tiles = g_label_lock_tile = g_label_crit_line = g_label_morale_ring = 0;
    patch_begin("labels"); install_labels(); assert(patch_commit());
    assert(g_label_redesign && !g_label_stun_stripes);
    assert(!orig_crit_build && !orig_dmg_unit && !orig_dmg_label);
    assert(*(u32 *)(LR_FEEDBACK_VT + 8) == LR_FEEDBACK_DRAW && *(u32 *)(LR_AIM_VT + 8) == LR_AIM_DRAW);
    assert(*(u32 *)(LP_ICON_VT + 8) == LP_ICON_DRAW && *(u32 *)(LR_CRITS_VT + 8) == LR_CRITS_DRAW);
    assert(*(u32 *)(LR_TEXT_VT + 8) == LR_TEXT_DRAW);
    assert(!memcmp((void *)DAMAGE_TICK, executable_image() + DAMAGE_TICK - WG_IMAGE_BASE, 6));
    assert(!memcmp((void *)LR_CRIT_BUILD, executable_image() + LR_CRIT_BUILD - WG_IMAGE_BASE, 5));
    assert(*(u32 *)UL_LABEL_VT == (u32)lr_label_dtor && *(u32 *)(UL_LABEL_VT + 0x14) == (u32)lp_update);
    assert(LP_PLATE_CALL1 + 5 + *(u32 *)(LP_PLATE_CALL1 + 1) == (u32)lp_plate_draw);

    /* The crit line alone: its hook, not the stun ones. */
    fixture();
    orig_crit_build = orig_dmg_label = 0; orig_dmg_unit = 0;
    g_label_crit_line = 1;
    patch_begin("labels"); install_labels(); assert(patch_commit());
    assert(orig_crit_build && !orig_dmg_unit && *(u32 *)(LR_CRITS_VT + 8) == (u32)lr_crits_draw);
    assert(*(u32 *)(LR_TEXT_VT + 8) == (u32)lr_text_draw);   /* ROUT and evacuation move to the line */

    g_label_tiles = g_label_lock_tile = g_label_crit_line = g_label_morale_ring = g_label_stun_stripes = 1;
    fixture();
}

static void THISCALL crit_build_stub(void *mod, void *out) { (void)mod; (void)out; }

/* The sim hook's effect class -> word kind, with the Token overrides for Optical failure and Track / transaxial hit. */
static void label_crit_kind_checks(void)
{
    static const struct { u32 vt, lo, hi; float mult; u32 kind; } c[] = {
        {0x019B2660, 0, 0, 0, 3},                           /* LimitVision: BLIND */
        {0x019B26A8, 0x13793342u, 0xD7u, 0, 3},             /* Optical failure: BLIND, not -ID */
        {0x019B26A8, 0xDE4CD0CAu, 0x35C4u, 0, 10},          /* another ReduceIdentification (Radar malfunctioning): -ID */
        {0x019B25D0, 0x13793346u, 0xD7u, 0.5f, 2},          /* Track / transaxial hit: TURRET, not SLOW */
        {0x019B25D0, 0xDE4CD087u, 0x35C4u, 0.5f, 1},        /* helicopter Transaxial hit: SLOW */
        {0x019B25D0, 0x13793348u, 0xD7u, 0, LR_CRIT_IMMOB}, /* Lost track / transaxial broke: IMMOB */
    };
    enum { N = sizeof c / sizeof c[0] };
    u8 *mod = calloc(1, 0x100), *eff = calloc(N, 0x40);
    u32 *list = calloc(N, 8);
    assert(mod && eff && list && heap_ptr(mod) && heap_ptr(eff) && heap_ptr(list));
    for (u32 i = 0; i < N; i++) {
        u8 *e = eff + 0x40 * i;
        *(u32 *)e = c[i].vt; *(u32 *)(e + 0x18) = c[i].lo; *(u32 *)(e + 0x1C) = c[i].hi;
        *(u32 *)(e + 0x20) = 100 + i; memcpy(e + 0x2C, &c[i].mult, 4);
        list[2 * i + 1] = (u32)e;
    }
    *(u32 **)(mod + 0x7C) = list; *(u32 *)(mod + 0x80) = N;
    lr_fn_2 saved = orig_crit_build;
    orig_crit_build = crit_build_stub;
    g_lr_crit_n = 0;
    u32 oe[4 * N], out[2] = {N, (u32)oe};
    for (u32 i = 0; i < N; i++) { oe[4 * i] = 100 + i; oe[4 * i + 1] = 7 + i; }
    lr_crit_build(mod, out);
    for (u32 i = 0; i < N; i++) assert(lr_crit_find(100 + i, 7 + i) == c[i].kind);
    assert(!__builtin_strcmp(lr_crit_word[10], "-ID"));
    orig_crit_build = saved;
    g_lr_crit_n = 0;
    free(mod); free(eff); free(list);
}

/* The crit line's words: evacuation alone in white, else ROUT / STUNROUT first in red, then crit words in red, or
 * orange for those that only hamper the unit. */
static void label_line_checks(void)
{
    static u8 l[0x200];
    static u32 crits[4 * 3];
    char text[LR_LINE_MAX][24];
    u32 col[LR_LINE_MAX];
    memset(l, 0, sizeof l); g_lr_crit_n = 0;
    lr_crit_put(5, 0, 1); lr_crit_put(6, 0, LR_CRIT_IMMOB); lr_crit_put(7, 0, 1);
    u32 e[3][4] = {{5, 0, 0, 0}, {6, 0, 0, 0}, {7, 0, 0, 0}};
    float t = 22.2f; memcpy(&e[0][2], &t, 4); e[0][3] = 1;   /* SLOW, 23 s left */
    memcpy(crits, e, sizeof e);
    *(u32 *)(l + LP_L_CRITS) = 3 | 0x08000000; *(u32 **)(l + LP_L_CRITS + 4) = crits;

    int stripes = g_label_stun_stripes;
    g_label_stun_stripes = 0;   /* without stripes, ROUT / STUNROUT go on the line */
    assert(lr_line_text(l, text, col) == 2 && col[0] == GP_TEXT_3 && col[1] == GP_TEXT_6);   /* SLOW orange, IMMOB red */
    assert(!__builtin_strcmp(text[0], "SLOW 23s") && !__builtin_strcmp(text[1], "IMMOB"));   /* the second SLOW folds into the first */
    l[LR_L_ROUTED] = 1;
    assert(lr_line_text(l, text, col) == 3 && !__builtin_strcmp(text[0], "ROUT") && !__builtin_strcmp(text[1], "SLOW 23s"));
    assert(col[0] == GP_TEXT_6 && col[1] == GP_TEXT_3 && col[2] == GP_TEXT_6);
    l[LR_L_STUNNED] = 1;
    assert(lr_line_text(l, text, col) == 3 && !__builtin_strcmp(text[0], "STUNROUT"));
    *(u32 *)(l + LP_L_CRITS) = 0;
    assert(lr_line_text(l, text, col) == 1 && !__builtin_strcmp(text[0], "STUNROUT"));   /* routed with no crits */
    g_label_stun_stripes = 1;   /* with stripes, rout is on the plate instead */
    assert(lr_line_text(l, text, col) == 0);
    *(u32 *)(l + LP_L_CRITS) = 3 | 0x08000000;
    assert(lr_line_text(l, text, col) == 2 && !__builtin_strcmp(text[0], "SLOW 23s"));
    *(u32 *)(l + LP_L_CRITS) = 0;
    l[LR_L_ROUTED] = l[LR_L_STUNNED] = 0;
    assert(lr_line_text(l, text, col) == 0);

    /* Stripes: stunned white with the timer; ROUT and STUNROUT red at full width. */
    float f; u32 sc;
    assert(!lr_stripes(l, 0.5f, &f, &sc));
    l[LR_L_STUNNED] = 1;
    assert(lr_stripes(l, 0.5f, &f, &sc) && f == 0.5f && sc == GP_BLOCK_21);
    assert(lr_stripes(l, -1, &f, &sc) && f == 1);   /* no stun record yet: full */
    l[LR_L_ROUTED] = 1;
    assert(lr_stripes(l, 0.25f, &f, &sc) && f == 1 && sc == 0xFF54544Bu);
    l[LR_L_STUNNED] = 0;
    assert(lr_stripes(l, -1, &f, &sc) && f == 1 && sc == 0xFF54544Bu);
    g_label_stun_stripes = 0;
    assert(!lr_stripes(l, -1, &f, &sc));
    l[LR_L_ROUTED] = 0;

    static const char *const evac[5] = {0, "BINGO", "WINCHESTER", "CRIT", "EVAC"};
    *(u32 *)(l + LP_L_CRITS) = 3 | 0x08000000; l[LR_L_ROUTED] = 1;
    for (u32 r = 1; r <= 4; r++) {
        *(u32 *)(l + LR_L_EVAC) = r;
        assert(lr_line_text(l, text, col) == 1 && col[0] == GP_TEXT_15 && !__builtin_strcmp(text[0], evac[r]));
    }
    *(u32 *)(l + LR_L_EVAC) = 5;   /* 5 or more: no evacuation */
    assert(lr_line_text(l, text, col) == 3 && col[0] == GP_TEXT_6 && col[1] == GP_TEXT_3);

    /* The status slot with the crit line: evacuation and ROUT always hidden; STUNNED only without stripes. */
    for (g_label_stun_stripes = 0; g_label_stun_stripes < 2; g_label_stun_stripes++) {
        assert(lr_status_hidden(LR_TEXT_EVAC, 1, 0, 0) && lr_status_hidden(LR_TEXT_STATUS, 1, 1, 1));
        assert(lr_status_hidden(LR_TEXT_STATUS, 1, 0, 0));   /* stale text after recovery */
        assert(lr_status_hidden(LR_TEXT_STATUS, 1, 0, 1) == g_label_stun_stripes);
        assert(!lr_status_hidden(LR_TEXT_EVAC, 0, 0, 0));
        assert(lr_status_hidden(LR_TEXT_STATUS, 0, 1, 0) == g_label_stun_stripes);   /* rout: red stripes */
        assert(lr_status_hidden(LR_TEXT_STATUS, 0, 0, 1) == g_label_stun_stripes);
    }
    g_label_stun_stripes = stripes;
    g_lr_crit_n = 0;
}

static void panel_texture_dependency_checks(void)
{
    /* Another way of drawing rectangles: no batch, for anybody. Another rectangle call: nothing of ours on the HUD. */
    fixture(); g_panel_batch = 1;
    assert(module_install(WF_DRAW) && g_panel_batch);
    fixture();
    assert(!mprotect((void *)0x10D7000,4096,PROT_READ|PROT_WRITE)); *(u8 *)0x10D7A10 ^= 1;
    assert(!mprotect((void *)0x10D7000,4096,PROT_READ|PROT_EXEC));
    assert(module_install(WF_DRAW) && !g_panel_batch);
    g_panel_batch = 1;
    /* Reject a different native drawer layout/call before enabling texture submission. */
    const u32 sites[] = {0x11F931A, 0x11F982F, 0x11F98B6};
    fixture(); g_pi_size = 0; g_pi_draw = 0;
    install_panel_textures();
    assert(g_pi_size && g_pi_draw);
    for (u32 i = 0; i < sizeof sites / sizeof sites[0]; i++) {
        fixture(); g_pi_size = 0; g_pi_draw = 0;
        u32 page = sites[i] & ~4095u;
        assert(!mprotect((void *)page,4096,PROT_READ|PROT_WRITE));
        *(u8 *)sites[i] ^= 1;
        assert(!mprotect((void *)page,4096,PROT_READ|PROT_EXEC));
        install_panel_textures();
        assert(!g_pi_size && !g_pi_draw);
    }
    fixture();
    puts("panel textures: native drawer layout and submission dependency rejection pass");
}

static int follow_native_calls, follow_native_consumed;
static short WINAPI follow_held_key(int key)
{ return key == 0xA4 ? (short)0x8000 : 0; }
static void THISCALL follow_native_input(void *root, void *input, u8 *event)
{
    (void)root; (void)input; follow_native_calls++;
    if (follow_native_consumed) event[0x33] = 1;
}

/* A feature switched off in the middle of a match hands back what it replaced. */
static int off_native_draws, off_icon_draws, off_children, off_sounds, off_hq, off_spaces;
static void THISCALL off_main_draw(void *root, void *ctx) { (void)root; (void)ctx; assert(!g_rh_replacing); off_native_draws++; }
static void THISCALL off_children_draw(void *w, void *ctx) { (void)w; (void)ctx; off_children++; }
static void THISCALL off_icon_draw(void *w, void *ctx) { (void)w; (void)ctx; off_icon_draws++; }
static void THISCALL off_sound(void *hud, void *key) { (void)hud; (void)key; off_sounds++; }
static int THISCALL off_hq_mock(void *m, void *a, void *b, void *c, void *d, int e, void *f)
{ (void)m; (void)a; (void)b; (void)c; (void)d; (void)f; assert(e == 5); off_hq++; return 7; }
static void THISCALL off_space(void *history) { (void)history; off_spaces++; }
static void feature_off_checks(void)
{
    fixture();
    patch_begin("feature off mocks");
    income_mock_at(LR_CRITICON_DRAW,off_icon_draw); income_mock_at(0x10C4B90,off_children_draw);
    income_mock_at(0xA954B0,off_hq_mock);
    assert(patch_commit());
    /* Merged labels' stun icon: ours to hide only while the stripes show it. */
    static u8 icon[LR_CRITICON_KIND+4];
    *(u32 *)(icon+LR_CRITICON_KIND) = LR_CRITICON_STUN;
    g_label_redesign = 1; lr_criticon_draw(icon,0); assert(!off_icon_draws);
    g_label_redesign = 0; lr_criticon_draw(icon,0); assert(off_icon_draws == 1);
    /* The game's sounds, HQ speech and Space. */
    events_key_original = off_sound; events_space_original = off_space;
    g_events_active = 1;
    events_silent_key(0,0); events_space(0); assert(!events_no_hq(0,0,0,0,0,5,0));
    assert(!off_sounds && !off_spaces && !off_hq);
    feature_disable(WF_RAIL);   /* the log goes with the rail */
    events_silent_key(0,0); events_space(0); assert(events_no_hq(0,0,0,0,0,5,0) == 7);
    assert(off_sounds == 1 && off_spaces == 1 && off_hq == 1);
    /* The rail: the native draw runs once, and nothing is replaced. */
    fn_panel_draw saved_draw = rh_main_draw; ui_input_fn saved_input = orig_hud_input;
    rh_main_draw = off_main_draw; orig_hud_input = follow_native_input; follow_native_consumed = 0;
    g_feature_off[WF_RAIL] = 1; g_rh_visible = g_rh_pressed = 1;
    rh_draw_main(0,0);
    assert(off_native_draws == 1 && !off_children && !g_rh_visible && !g_rh_pressed);
    /* The bottom panel still gets its input: the mouse for hover, and presses on its weapon cells. */
    u8 event[0x40] = {0};
    *(float *)(event+0x20) = 150; *(float *)(event+0x24) = 60; *(int *)(event+0x38) = 1;
    static u8 panel[P_SHOWN+4]; panel[P_SHOWN] = 1;
    g_wb_actions_enabled = g_pl_hits.shown = 1; g_wb_panel = panel; g_wb_tick = GetTickCount();
    g_wb_ncontrol = 1; memset(&g_wb_control[0],0,sizeof g_wb_control[0]); wd_set(g_wb_control[0].r,100,50,200,70);
    g_ui_mouse_ok = 0;
    handler_add(WH_HUD_INPUT,WF_RAIL,HUD_INPUT_RAIL,(void *)rh_hud_input);
    handler_add(WH_HUD_INPUT,WF_PANEL,HUD_INPUT_PANEL,(void *)wb_controls_input);
    hk_hud_input(0,0,event);
    assert(event[0x33] && g_ui_mouse_ok && g_ui_mouse[0] == 150);
    /* With the panel off as well, nothing of ours takes the press. */
    g_feature_off[WF_PANEL] = 1; event[0x33] = 0; hk_hud_input(0,0,event); assert(!event[0x33]);
    g_feature_off[WF_RAIL] = g_feature_off[WF_PANEL] = 0;
    g_wb_actions_enabled = g_pl_hits.shown = g_wb_ncontrol = 0; g_wb_panel = 0;
    rh_main_draw = saved_draw; orig_hud_input = saved_input;
    fixture();
    puts("features off mid-match: stun icon, sounds, HQ, Space, native HUD and panel input pass");
}

static int gone_calls;
static void gone_heard(void) { gone_calls++; }
static void THISCALL gone_draw(void *root, void *ctx) { (void)root; (void)ctx; }
static void *THISCALL gone_destroy(void *root, int flags) { (void)flags; return root; }

static void los_root_input_checks(void)
{
    /* Click tracking must work with both replacement HUDs disabled. */
    g_hud_root = 0;
    fixture();
    patch_begin("HUD root"); install_hud_root();
    assert(g_patch_count == 3 && patch_commit() && g_hud_root_ok);
    assert(*(u32 *)(HUD_ROOT_VT+12) == (u32)hk_hud_input && *(u32 *)(HUD_ROOT_VT+8) == (u32)hk_hud_draw);
    /* A new HUD in the old one's place, and the end of one: told once each. Another's end is no news. */
    ui_draw_fn saved_draw = orig_hud_draw; hud_destroy_fn saved_destroy = orig_hud_destroy;
    orig_hud_draw = gone_draw; orig_hud_destroy = gone_destroy;
    handler_add(WH_HUD_GONE,WF_LOS,0,(void *)gone_heard);
    int first, second;
    hk_hud_draw(&first,0); hk_hud_draw(&first,0); assert(gone_calls == 1);
    hk_hud_draw(&second,0); assert(gone_calls == 2);
    assert(hk_hud_destroy(&first,1) == &first && gone_calls == 2);
    assert(hk_hud_destroy(&second,1) == &second && gone_calls == 3 && !g_hud_root);
    orig_hud_draw = saved_draw; orig_hud_destroy = saved_destroy;
    g_los_overlay = 1; g_panel_redraw = g_rail_redraw = 0;
    handler_add(WH_HUD_INPUT,WF_LOS,HUD_INPUT_LAST,(void *)los_hud_input);
    ui_input_fn saved_input = orig_hud_input;
    orig_hud_input = follow_native_input;
    g_los_battle = (void *)1;
    g_los_key_state = follow_held_key; g_los_controls = LOS_CONTROL_HELD | LOS_CONTROL_MESH;
    g_rh_visible = g_wb_actions_enabled = 0;
    u8 event[0x40] = {0};
    *(int *)(event+0x38) = 1;
    hk_hud_input(0,0,event);
    assert(follow_native_calls == 1 && (los_controls_raw() & LOS_FOLLOW_CLICK));
    assert(los_controls_raw() & LOS_CONTROL_FOLLOW_MOUSE);
    /* Native UI consumption is observed after forwarding, with no event edits
     * by LoS; a consumed press leaves tracking alone. A release and a right
     * press do not publish a left click. */
    g_los_controls = LOS_CONTROL_HELD | LOS_CONTROL_MESH;
    follow_native_consumed = 1;
    hk_hud_input(0,0,event);
    assert(follow_native_calls == 2 && event[0x33] &&
           !(los_controls_raw() & (LOS_FOLLOW_CLICK | LOS_CONTROL_FOLLOW_MOUSE)));
    *(int *)(event+0x38) = 2; hk_hud_input(0,0,event);
    *(int *)(event+0x38) = 0; *(int *)(event+0x3C) = 1; hk_hud_input(0,0,event);
    assert(follow_native_calls == 4 && !(los_controls_raw() & LOS_FOLLOW_CLICK));
    g_los_controls = 0; orig_hud_input = saved_input;
    fixture();
    puts("LOS root input: standalone hook, native forwarding, UI consumption and mouse transitions pass");
}

/* The options page: its hooks run for real over a made-up page, container and style; the game functions they reach are
 * replaced by the mocks below. */
static u32 st_native_draws, st_native_inputs, st_native_buttons, st_fills;
static void THISCALL st_mock_draw(void *w, void *ctx) { (void)w; assert(ctx); st_native_draws++; }
static void THISCALL st_mock_input(void *w, void *in, u8 *event) { (void)w; (void)in; (void)event; st_native_inputs++; }
static void THISCALL st_mock_button(void *l, void *b, u32 id) { (void)l; (void)b; (void)id; st_native_buttons++; }
static void THISCALL st_mock_fill(void *drawer, void *ctx, const float *r, const u8 *c, int layer)
{ (void)drawer; (void)ctx; (void)r; (void)c; assert(layer == -1); st_fills++; }
static float THISCALL st_mock_scale(void *so) { (void)so; return 1; }

static void divert(u32 at, void *to)
{
    u32 page = at&~4095u;
    assert(!mprotect((void *)page,8192,PROT_READ|PROT_WRITE|PROT_EXEC));
    *(u8 *)at = 0xE9; *(u32 *)(at+1) = (u32)to-at-5;
}

static void st_mouse(u8 *w, const float *r, int phase, int modal)
{
    u8 event[0x40] = {0};
    *(float *)(event+0x20) = (r[0]+r[2])/2+277; *(float *)(event+0x24) = (r[1]+r[3])/2+283;   /* on the screen */
    *(int *)(event+0x38) = phase; event[0x2C] = (u8)modal;
    ((st_input_fn)(*(void ***)w)[3])(w,0,event);
}
static void st_click(u8 *w, const float *r) { st_mouse(w,r,1,0); st_mouse(w,r,2,0); }
/* A move to page coordinates with the button held or not, or the release there; and the wheel over a rectangle. */
static void st_move(u8 *w, float x, float y, int phase, int held)
{
    u8 event[0x40] = {0};
    *(float *)(event+0x20) = x+277; *(float *)(event+0x24) = y+283;
    *(int *)(event+0x38) = phase; event[0x2E] = (u8)held;
    ((st_input_fn)(*(void ***)w)[3])(w,0,event);
}
static int st_turn(u8 *w, const float *r, int wheel)
{
    u8 event[0x40] = {0};
    *(float *)(event+0x20) = (r[0]+r[2])/2+277; *(float *)(event+0x24) = (r[1]+r[3])/2+283; *(int *)(event+0x28) = wheel;
    ((st_input_fn)(*(void ***)w)[3])(w,0,event);
    return *(int *)(event+0x28);
}
static void st_frame(u8 *w) { static u8 ctx[0x80]; ((fn_panel_draw)(*(void ***)w)[2])(w,ctx); }

static void options_page_checks(void)
{
    fixture();
    patch_begin("options page"); install_settings(); assert(g_patch_count == 2*ST_PAGES+1 && patch_commit());
    for (u32 i = 0; i < ST_PAGES; i++)
        assert(*(u32 *)(g_st_pages[i].vt+8) == (u32)st_page_draw && *(u32 *)(g_st_pages[i].vt+12) == (u32)st_page_input);
    assert(*(u32 *)ST_LISTENER_VT == (u32)st_menu_button);
    divert(0x1243220,(void *)st_mock_draw); divert(0x1243410,(void *)st_mock_draw);
    divert(0x10D4780,(void *)st_mock_input); divert(0x10C5290,(void *)st_mock_input);
    divert(ST_LISTENER,(void *)st_mock_button); divert(0x10DF610,(void *)st_mock_fill);
    /* the style's scale object needs a vtable inside the image: borrow an entry of the replaced listener's jump table */
    u32 vt = 0x1238FFC;
    assert(!mprotect((void *)(vt&~4095u),4096,PROT_READ|PROT_WRITE|PROT_EXEC));
    *(u32 *)vt = (u32)st_mock_scale;
    static u8 top[0x100], page[2][0x154], container[0x20], res[0x74], guide[0x14], parts[0x20], drawer[0x10];
    static u32 so, style;
    so = vt; style = (u32)guide;
    *(void **)(guide+0x10) = parts; *(void **)(parts+0x10) = drawer; *(void **)(parts+0x1C) = &so;
    *(void **)(res+0x70) = &style; *(void **)(container+0x1C) = res;
    /* page -> the picture's container -> its place on the screen -> the whole UI, as the game logged them */
    static u8 box[0x100], place[0x100];
    float screen_r[4] = {0,0,1920,1200}, box_r[4] = {0,0,919,725}, place_r[4] = {277,283,1196,1008};
    memcpy(top+0x14,screen_r,16); memcpy(box+0x14,box_r,16); memcpy(place+0x14,place_r,16);
    *(u32 *)box = ST_OFFSCREEN_VT; *(void **)(box+8) = place+0x54; *(void **)(place+8) = top+0x54;
    int batch = g_panel_batch; g_panel_batch = 0;
    g_panel_scale = 125; g_panel_detail_always = 0; g_minimap_compass = 1;
    if (!g_st_count) for (u32 i = 1; i < WF_COUNT; i++) st_add(g_modules[i]->rows,g_modules[i]->row_count);
    panel_font_choose("BOMBARD_.ttf"); g_zone_names_choice = 0; st_remember();
    u32 scale = 0, detail = 0, compass = 0, font = 0, panel = 0, move = 0;
    for (u32 i = 0; i < g_st_count; i++) {
        if (!strcmp(g_st_rows[i].key,"scale")) scale = i;
        if (!strcmp(g_st_rows[i].key,"fire_detail")) detail = i;
        if (!strcmp(g_st_rows[i].key,"compass")) compass = i;
        if (!strcmp(g_st_rows[i].key,"font")) font = i;
        if (g_st_rows[i].main && !strcmp(g_st_rows[i].section,"panel")) panel = i;
        if (!strcmp(g_st_rows[i].key,"move")) move = i;
    }
    for (u32 k = 0; k < ST_PAGES; k++) {
        u8 *w = page[0];
        memset(w,0,sizeof page[0]);
        *(u32 *)w = g_st_pages[k].vt; *(void **)(w+8) = box+0x54; *(void **)(w+g_st_pages[k].container) = container;
        float r[4] = {0,0,919,725}; memcpy(w+0x14,r,sizeof r);
        memset(&g_st,0,sizeof g_st);
        st_native_draws = st_native_inputs = st_native_buttons = st_fills = 0;
        st_frame(w); assert(st_native_draws == 1 && st_fills && g_st.drawn && !g_st.open);
        assert(g_st.at[0] == 277 && g_st.at[1] == 283 && g_st.l.tab[0] > 28 && g_st.l.tab[1] >= 28 && g_st.l.tab[2] <= 891);
        st_mouse(w,r,0,0); assert(st_native_inputs == 1);            /* closed: the page works as before */
        st_mouse(w,g_st.l.tab,1,1); st_mouse(w,g_st.l.tab,2,1);      /* a modal window has the mouse */
        assert(!g_st.open);
        u32 inputs = st_native_inputs;
        st_click(w,g_st.l.tab); assert(g_st.open && st_native_inputs == inputs);
        st_mouse(w,r,1,0); assert(st_native_inputs == inputs);       /* open, not drawn yet: nothing gets through */
        st_frame(w); assert(st_native_draws == 1 && g_st.drawn && g_st.l.open);
        assert(g_st.l.body[0] >= 28 && g_st.l.body[1] >= 28 && g_st.l.body[2] <= 891 && g_st.l.body[3] <= 697);
        /* the page on the screen itself: no offset, no frame around it */
        float seen[4], at[2];
        *(void **)(w+8) = top+0x54; assert(st_visible(w,1,seen,at) && !at[0] && !at[1] && seen[2] == 1920 && seen[3] == 1200);
        *(void **)(w+8) = box+0x54;
        /* a slider: nothing changes until it is let go, wherever that is; touch events in between do not move it */
        assert(g_st.l.s > 1.4f && g_st.l.scrolls > 0 && g_st.l.shown == ST_START);
        for (int n = 0; n < 9; n++) st_turn(w,g_st.l.body,-120);
        const float *slide = g_st.l.track[scale];
        saved[1][0] = 0;
        st_mouse(w,slide,1,0); assert(g_st.drag == ST_TRACK0+(int)scale);
        st_move(w,slide[2]+300,slide[1],0,1); assert(g_st.drag_step == 25 && g_panel_scale == 125 && !saved[1][0] && g_st.row == (int)scale);
        st_move(w,0,0,0,0); assert(g_st.drag_step == 25);
        st_frame(w); st_move(w,slide[2]+300,900,2,0); assert(!g_st.drag && g_panel_scale == 200 && !strcmp(saved[1],"scale") && !strcmp(saved[2],"200"));
        st_mouse(w,slide,1,0); st_move(w,-50,0,2,0); assert(g_panel_scale == 75 && !strcmp(saved[2],"75"));
        g_panel_scale = 125;
        /* a modal window ends a drag without a change */
        st_mouse(w,slide,1,0); st_mouse(w,slide,0,1); assert(!g_st.drag && g_panel_scale == 125);
        st_click(w,g_st.l.up[scale]); assert(g_panel_scale == 130 && !strcmp(saved[0],"panel") && !strcmp(saved[1],"scale") && !strcmp(saved[2],"130"));
        st_click(w,g_st.l.down[scale]); assert(g_panel_scale == 125 && !strcmp(saved[2],"125") && !g_st.unsaved);
        st_mouse(w,g_st.l.up[scale],1,0); st_mouse(w,g_st.l.down[scale],2,0); assert(g_panel_scale == 125);   /* dragged off */
        st_click(w,g_st.l.down[font]); assert(!strcmp(saved[1],"font") && !saved[2][0]);
        st_click(w,g_st.l.up[font]); assert(!strcmp(saved[2],"BOMBARD_.ttf"));
        /* the wheel: three rows a notch, cleared, and only over our page; fine wheels add up */
        st_click(w,g_st.l.sub[ST_COLORS]); st_frame(w); assert(g_st.l.shown == ST_COLORS && g_st.l.row[move][2] > 0);
        assert(!g_st.l.scroll && !st_turn(w,g_st.l.body,-120) && g_st.l.scroll == 3 && !g_st.l.row[move][2]);
        st_turn(w,g_st.l.body,-20); assert(g_st.l.scroll == 3); st_turn(w,g_st.l.body,-20); assert(g_st.l.scroll == 4);
        assert(st_turn(w,(float[4]){-90,-90,-80,-80},120) == 120 && g_st.l.scroll == 4);
        for (int n = 0; n < 9; n++) st_turn(w,g_st.l.body,-120);
        assert(g_st.l.scroll == g_st.l.scrolls); st_frame(w); assert(g_st.l.scroll == g_st.l.scrolls);
        st_turn(w,g_st.l.body,120); assert(g_st.l.scroll == g_st.l.scrolls-3);
        /* the bar: dragged to both ends */
        st_mouse(w,g_st.l.thumb,1,0); assert(g_st.drag == ST_SCROLL);
        st_move(w,0,5000,0,1); assert(g_st.l.scroll == g_st.l.scrolls);
        st_move(w,0,-5000,2,0); assert(!g_st.drag && !g_st.l.scroll);
        assert(st_native_inputs == inputs);
        /* START: a main switch works there, and its name leads to its sub-tab; nothing gets through before that is drawn */
        st_click(w,g_st.l.sub[ST_START]); st_frame(w);
        for (int n = 0; n < 9; n++) st_turn(w,g_st.l.body,120);
        st_click(w,g_st.l.up[panel]); assert(!strcmp(saved[0],"panel") && !strcmp(saved[1],"redraw") && st_pending(panel) && g_st.sub == ST_START);
        st_click(w,g_st.l.up[panel]); assert(!st_pending(panel));
        const float *q = g_st.l.row[panel], name[4] = {q[0],q[1],q[0]+40,q[3]};
        st_click(w,name); assert(g_st.open && g_st.sub == ST_PANELS && g_st.l.shown == ST_START);
        st_mouse(w,r,1,0); assert(st_native_inputs == inputs);
        st_frame(w); assert(g_st.l.shown == ST_PANELS && g_st.l.row[panel][2] > 0 && !g_st.l.up[scale][2]);
        save_works = 0; st_click(w,g_st.l.up[detail]); assert(g_panel_detail_always == 1 && !strcmp(saved[1],"fire_detail") && g_st.unsaved);
        save_works = 1; st_click(w,g_st.l.up[detail]); assert(!g_panel_detail_always && !g_st.unsaved);
        /* for the next start: saved, and what runs is left alone */
        for (int n = 0; n < 40 && !g_st.l.row[compass][2]; n++) st_turn(w,g_st.l.body,-40);
        st_click(w,g_st.l.up[compass]); assert(g_minimap_compass == 1 && !strcmp(saved[1],"compass") && !strcmp(saved[2],"0") && st_pending(compass));
        st_click(w,g_st.l.up[compass]); assert(!strcmp(saved[2],"1") && !st_pending(compass));
        assert(st_native_inputs == inputs);
        void *button_vt = *(void **)ST_LISTENER_VT;
        ((st_listener_fn)button_vt)(0,0,8); assert(g_st.open && st_native_buttons == 1);
        ((st_listener_fn)button_vt)(0,0,2); assert(!g_st.open && st_native_buttons == 2);
        st_frame(w); assert(st_native_draws == 2);
        st_click(w,g_st.l.tab); st_frame(w); st_click(w,g_st.l.tab); assert(!g_st.open);
        st_frame(w); assert(st_native_draws == 3);
        /* another page starts closed */
        st_click(w,g_st.l.tab); assert(g_st.open);
        memcpy(page[1],w,sizeof page[1]); st_frame(page[1]); assert(!g_st.open && st_native_draws == 4);
        /* without a style there is no tab, and an open page falls back to the native one */
        st_click(page[1],g_st.l.tab); assert(g_st.open);
        *(void **)(page[1]+g_st_pages[k].container) = 0;
        st_frame(page[1]); assert(!g_st.open && !g_st.drawn);
        st_frame(page[1]); assert(st_native_draws == 5);
        st_mouse(page[1],r,1,0); assert(st_native_inputs == inputs+1);
    }
    g_panel_batch = batch;
    static const u32 broken[] = {0x122C3E0,0x1238C80,0x1243410};
    for (u32 i = 0; i < 3; i++) {
        fixture();
        assert(!mprotect((void *)(broken[i]&~4095u),4096,PROT_READ|PROT_WRITE));
        *(u8 *)broken[i] ^= 1;
        assert(!module_install(WF_SETTINGS) && !g_patch_count);
    }
    fixture();
    puts("options page: five pages, clicks, saving, native tabs, fallbacks and dependency rejection pass");
}

/* The left block's column as the game builds it (0x11C9820, 0x11C6660): every item in a cell of its own. And the holder
 * of the game's strip for a mixed selection, whose children are left out only while the panel stands in for them. */
static u32 sl_updates, sl_children, sl_inputs;
static void THISCALL sl_mock_update(void *w) { (void)w; sl_updates++; }
static void THISCALL sl_mock_children(void *w, void *ctx) { (void)w; (void)ctx; sl_children++; }
static void THISCALL sl_mock_input(void *w, void *in, u8 *event) { (void)w; (void)in; (void)event; sl_inputs++; }
static void selection_checks(void)
{
    fixture(); g_selection = 1;
    static u8 column[0x100], cell[5][0x90], item[5][0x100];
    void **last = (void **)(column+0x5C);
    for (int i = 0; i < 5; i++) {
        *(u32 *)cell[i] = SL_CELL_VT;
        *(void **)(cell[i]+8) = column+0x54; *last = cell[i]+8; last = (void **)(cell[i]+0x10);
        *(void **)(item[i]+8) = cell[i]+0x54; *(void **)(cell[i]+0x5C) = item[i]+8; *(void **)(item[i]+0x10) = cell[i]+0x54;
    }
    *last = column+0x54;
    for (int i = 0; i < 5; i++) assert(sl_next_item(column,item[i]) == (i < 4 ? item[i+1] : 0));
    assert(sl_child(sl_child(column)) == item[0]);
    assert(!sl_sibling(column,item[2]) || sl_sibling(column,item[2]) != item[3]);   /* what the panel once went by */
    *(u32 *)cell[2] = 0; assert(!sl_next_item(column,item[2])); *(u32 *)cell[2] = SL_CELL_VT;

    divert(0x11F8CE0,(void *)sl_mock_update); divert(0x10C4B90,(void *)sl_mock_children); divert(0x10C5290,(void *)sl_mock_input);
    static u8 holder[0x100], event[0x40];
    g_sl_tick = 0; g_sl_strip_off = 0;
    *(void **)(holder+SL_H_STRIP) = item[0];
    sl_holder_draw(holder,event); sl_holder_input(holder,0,event);          /* the panel is not up: the strip stays */
    assert(sl_updates == 1 && sl_children == 1 && sl_inputs == 1 && !g_sl_strip_off);
    g_sl_strip_off = holder; sl_holder_input(holder,0,event); assert(sl_inputs == 1);
    *(void **)(holder+SL_H_STRIP) = 0; sl_holder_input(holder,0,event); assert(sl_inputs == 2);   /* the unit panel's turn */
    g_sl_strip_off = 0;
    fixture();
    puts("selection panel: list cells, and the game's strip kept or hidden pass");
}

/* The 3D view's list, moved by the game's own code: SetRect alone makes it forget the rectangle, sl_move_list does not. */
static void selection_view_checks(void)
{
    static u8 list[0x200], cell[0x200];
    static const float to[4] = {1500,200,1800,400};
    for (int fixed = 0; fixed < 2; fixed++) {
        memset(list,0,sizeof list); memset(cell,0,sizeof cell);
        *(u32 *)list = 0x19EA3B0; *(u32 *)cell = 0x19EA854;
        list[0x26] = cell[0x26] = 0xB;
        *(void **)(list+0x54) = list+0x54; *(void **)(list+0x58) = *(void **)(list+0x5C) = cell+8;   /* its one child */
        *(void **)(cell+8) = *(void **)(cell+0xC) = list+0x54;
        *(void **)(cell+0x54) = *(void **)(cell+0x58) = *(void **)(cell+0x5C) = cell+0x54;
        if (fixed) sl_move_list(list,to); else NW_SET_RECT(list,to);
        assert(!memcmp(list+0x14,to,16) && !(cell[0x26] & 8));          /* the cell will lay itself out at the new place */
        assert(!!(list[0x26] & 8) == fixed && !(list[0x26] & 0x10));
    }
    puts("selection panel: a moved 3D view keeps its rectangle");
}

/* A key press through the game's own Tab handler (0x9AB920, hooked) and its own bulk select (0x993030), with three units
 * in two stacks. That one links an exception record into fs:[0], so the process gets an fs segment to keep it in. */
static u32 sl_t_teb[64];
static void sl_t_fs(void)
{
    struct user_desc d = {.entry_number = ~0u, .base_addr = (unsigned long)sl_t_teb, .limit = 0xFFFFF, .seg_32bit = 1, .limit_in_pages = 1, .useable = 1};
    assert(!syscall(SYS_set_thread_area,&d));
    unsigned short selector = (unsigned short)(d.entry_number*8+3);
    __asm__ volatile("movw %0, %%fs" : : "r"(selector));
}
static void *THISCALL sl_mock_alloc(void *array, u32 n) { (void)array; return malloc(n*4); }
static void sl_mock_free(void *zero, void *p) { (void)zero; free(p); }
static u8 sl_t_proxy[3][0x20], sl_t_team[0x20], sl_t_company[3][0x20], sl_t_map[0x40];
static u32 sl_t_loaded;                                                                  /* id of a unit out of reach */
static void *THISCALL sl_mock_find(void *m, u32 id) { (void)m; return id >= 0x11 && id < 0x14 ? sl_t_proxy[id-0x11] : 0; }
static void *THISCALL sl_mock_module(void *unit, u32 key)
{
    u32 i = (u32)((u8 *)unit-sl_t_proxy[0])/sizeof sl_t_proxy[0];
    return key == SL_KEY_TEAM ? sl_t_team : key == SL_KEY_COMPANY ? sl_t_company[i] : 0;
}
static u8 THISCALL sl_mock_selectable(void *h, void *unit) { (void)h; return unit != sl_t_proxy[sl_t_loaded-0x11]; }
static void THISCALL sl_mock_key_base(void *h, void *e, u8 *used) { (void)h; (void)e; (void)used; }
static void *THISCALL sl_mock_logic(void *holder);
static u8 sl_t_logic[0x40];
static void *THISCALL sl_mock_logic(void *holder) { (void)holder; return sl_t_logic; }
static void sl_t_press(u8 *handler, u32 key, int shift, int down, u8 *used)
{
    u8 event[0x10] = {0};
    event[2] = (u8)shift; *(u32 *)(event+4) = key; event[8] = (u8)down;
    *used = 0;
    ((sl_key_fn)(*(void ***)handler)[3])(handler,event,used);
}
/* A moving unit's tile, from the sim's modules to the card: its state engine follows the stack's Move. */
static struct { u32 vt, key; } sl_t_collection[4];
static u32 sl_t_modules[4][256], sl_t_collection_vt[0x11], sl_t_tables[0x202], sl_t_tokens[0x40];
static void THISCALL sl_mock_spans(void *self, module_span *a, module_span *b)
{ a->p = (u32)sl_t_modules[((u32 *)self)[1]]; a->n = 256; b->p = b->n = 0; }
static u8 *sl_t_put(u32 key, u32 id, u32 vtable)
{
    u8 *m = calloc(1,0x200);
    *(u32 *)m = vtable; *(u32 *)(m+8) = id; sl_t_modules[key][id & 0xFF] = (u32)m;
    return m;
}
static void selection_key_checks(void)
{
    fixture(); g_selection = 1; sl_t_fs();
    patch_begin("selection key"); install_selection(); assert(patch_commit()); assert(g_selection && orig_sl_key);
    divert(0x131B350,(void *)sl_mock_find); divert(0x131B2E0,(void *)sl_mock_module);
    divert(0x99E780,(void *)sl_mock_selectable); divert(0x99A090,(void *)sl_mock_key_base);
    divert(0x51F2E0,(void *)sl_mock_alloc); divert(0x528B40,(void *)sl_mock_free);
    static u8 handler[0x200], res[0x100], map48[0x100], bound[0x20], keys[0x200], local[0x20];
    static u32 committed[3] = {0x11,0x12,0x13};
    static void *logic_vt[2]; static void *holder[1]; static void **holder_p;
    logic_vt[1] = (void *)sl_mock_logic; holder[0] = logic_vt; holder_p = holder;
    *(u32 *)handler = SL_HANDLER_VT; *(void **)(handler+HANDLER_HOLDER) = holder_p;
    *(void **)(handler+0x160) = res; *(void **)(res+0x48) = map48; *(void **)(map48+0x68) = bound; *(u32 *)(bound+0xC) = 9;
#define pending (*(u32 **)(handler+0x54))      /* the game allocates it on the first select */
    *(u32 **)(handler+0x84) = committed; *(u32 *)(handler+0x88) = 3;
    *(void **)(sl_t_logic+LOGIC_MAP) = sl_t_map; *(void **)(sl_t_logic+0x28) = local; *(u32 *)(local+8) = 7;
    *(u32 *)(sl_t_team+0x18) = 7;
    for (u32 i = 0; i < 0x200; i += 4) *(u32 *)(keys+i) = i;
    *(u32 *)(sl_t_company[0]+0x18) = 0x50; *(u32 *)(sl_t_company[1]+0x18) = 0x50; *(u32 *)(sl_t_company[2]+0x18) = 0x51;
    sl_t_loaded = 0x11+3;
    assert(!mprotect((void *)WG_IMAGE_BASE,WG_IMAGE_SIZE,PROT_READ|PROT_WRITE|PROT_EXEC));
    *(void **)SEL_HANDLER = handler; *(void **)UNIT_KEYS = keys;

    sl_game g;
    assert(sl_open(&g));
    sl_follow(&g);
    assert(g_sl.n == 3);
    /* the 3D view: only for one stack, whoever's it is */
    assert(!sl_one_stack(&g));
    *(u32 *)(handler+0x88) = 2; assert(sl_one_stack(&g));
    *(u32 *)(sl_t_team+0x18) = 8; assert(sl_one_stack(&g)); *(u32 *)(sl_t_team+0x18) = 7;
    *(u32 *)(handler+0x88) = 0; assert(!sl_one_stack(&g));
    *(u32 *)(handler+0x88) = 3;
    sl_action(SL_3D,0); assert(g_sl_view_on); sl_reset(0); assert(g_sl_view_on); sl_action(SL_3D,0); assert(!g_sl_view_on);
    sl_follow(&g); assert(g_sl.n == 3);
    sl_model *m = &g_sl_model;
    m->cards = 2; m->card[0].stack = 0x50; m->card[1].stack = 0x51; m->card[0].on = m->card[1].on = 1;
    g_sl_active = 1; g_sl_tick = GetTickCount();
    u8 used;
    sl_t_press(handler,'A',0,1,&used); assert(!used && !*(u32 *)(handler+0x58));
    sl_t_press(handler,9,0,1,&used);                                   /* the whole is picked: the first stack */
    assert(used && *(u32 *)(handler+0x58) == 2 && pending[0] == 0x11 && pending[1] == 0x12);
    sl_t_press(handler,9,0,0,&used);                                   /* letting go of the key */
    memcpy(committed,pending,8); *(u32 *)(handler+0x88) = 2; sl_follow(&g);
    assert(g_sl.n == 3);
    sl_t_press(handler,9,0,1,&used); assert(used && *(u32 *)(handler+0x58) == 1 && pending[0] == 0x13);
    sl_t_press(handler,9,1,1,&used); assert(used && *(u32 *)(handler+0x58) == 2 && pending[0] == 0x11);
    m->cards = 1;                                                      /* one stack: Tab stays the game's */
    u8 tab[0x10] = {0}; *(u32 *)(tab+4) = 9; tab[8] = 1;
    g_sl_todo.select = 0;
    assert(!sl_tab(handler,tab) && !g_sl_todo.select && *(u32 *)(handler+0x58) == 2);
    m->cards = 2; assert(sl_tab(handler,tab) && g_sl_todo.select == handler);

    /* The same from the key table alone, once per press, and not twice when the hook reports it as well. */
    static u8 adapter[0x18+1+256];
    static u8 *adapter_p = adapter;
    u8 *const *game_adapter = g_input_adapter;
    g_input_adapter = &adapter_p;
#define frame(ms) (test_ms += (ms), g_sl_tick = test_ms, g_sl_todo.select = 0, sl_tab_poll(), g_sl_todo.select == handler)
    assert(!frame(10));                                                /* not pressed */
    adapter[0x18+1+9] = 1; assert(!frame(10) && !frame(10));           /* the hook gets its chance first */
    int first = m->card[0].on;
    assert(frame(SL_TAB_MS) && m->card[0].on != first && !frame(500));
    g_sl_todo.select = 0; assert(sl_tab(handler,tab) && !g_sl_todo.select);
    adapter[0x18+1+9] = 0; assert(!frame(10));
    adapter[0x18+1+9] = 1; assert(sl_tab(handler,tab) && g_sl_todo.select == handler && !frame(10) && !frame(SL_TAB_MS));
    adapter[0x18+1+9] = 0; assert(!frame(10));
    adapter[0x18+1+9] = adapter[0x18+1+0xA4] = 1; assert(!frame(10) && !frame(SL_TAB_MS));   /* Alt+Tab */
    assert(!sl_shift()); adapter[0x18+1+0xA1] = 1; assert(sl_shift());
#undef frame
    g_input_adapter = game_adapter;

    static const float block[4] = {16,1088,442,1184}, row[4] = {16,1134,442,1184};      /* as measured in the game */
    float o[4];
    sl_bar_rect(block,row,1,o);
    assert(o[0] == 26 && o[1] == 1138 && o[2] == 432 && o[3] == 1180);
#undef pending

    enum { ENGINE = 1, QUEUE, GROUP };
    static u8 mkeys[0x200], clock[0xD8];
    static u32 front[1] = {0x10020};
    static void *mkeys_p = mkeys;
    memset(mkeys,0xFF,sizeof mkeys);
    *(u32 *)(mkeys+0xC8) = ENGINE; *(u32 *)(mkeys+0x80) = QUEUE; *(u32 *)(mkeys+0x88) = GROUP;
    sl_t_collection_vt[0x10] = 0x401000; divert(0x401000,(void *)sl_mock_spans);
    memcpy((void *)0x402000,sl_t_collection_vt,sizeof sl_t_collection_vt);
    for (u32 k = 1; k < 4; k++) { sl_t_collection[k].vt = 0x402000; sl_t_collection[k].key = k; }
    sl_t_tables[ENGINE] = (u32)&sl_t_collection[ENGINE]; sl_t_tables[QUEUE] = (u32)&sl_t_collection[QUEUE];
    sl_t_tables[0x101+GROUP] = (u32)&sl_t_collection[GROUP];
    g_module_keys = &mkeys_p; g_module_tables = sl_t_tables;
    for (u32 i = 0; i < 0x40; i++) sl_t_tokens[i] = i-3;
    static u32 tokens_p; tokens_p = (u32)sl_t_tokens; g_uo_tokens = &tokens_p;
    u8 *engine[3];
    for (u32 i = 0; i < 6; i++) {
        /* the sim's ids are not the UI's: units 11..13 are 21..23 there, and its 11..13 are other, idle units */
        u32 id = i < 3 ? 0x21+i : 0x11+i-3, shown = i < 3 ? 0x11+i : 0x31+i;
        u8 *se = sl_t_put(ENGINE,id,UO_VT_STATE_ENGINE), *bridge = calloc(1,0x24), *data = calloc(1,0x1C);
        *(u32 *)(se+0x10) = 2; *(void **)(se+0xC) = bridge;
        *(u32 *)bridge = SL_STATE_BRIDGE_VT; *(void **)(bridge+0x1C) = data;
        *(u32 *)data = SL_STATE_DATA_VT; *(u32 *)(data+0x14) = shown;
        if (i >= 3) continue;
        engine[i] = se;
        u8 *q = sl_t_put(QUEUE,id,UO_VT_GROUPABLE); *(void **)(q+0x1C) = front; *(u32 *)(q+0x20) = 1;
    }
    u8 *group = sl_t_put(GROUP,front[0],UO_VT_GROUP);
    *(u32 *)(group+0x88) = 3; *(u32 *)(group+0x8C) = 4; group[UO_GROUP_OPTIONS+1] = 1;
    *(void **)SIM_CLOCK = clock; *(int *)(clock+0xD0) = 500;
    sl_watch();
    static const struct { u32 token, order; u8 fast; int state; } move[] = {
        {2,9,1,SL_IDLE}, {2,3,1,SL_MOVE}, {2,3,0,SL_FAST}, {8,3,1,SL_MOVE}, {8,3,0,SL_FAST}, {8,0x13,1,SL_REVERSE}, {8,0x10,1,SL_HUNT}, {3,3,1,SL_MOVE}, {3,3,0,SL_FAST}};
    for (u32 i = 0; i < sizeof move/sizeof move[0]; i++) {
        for (u32 k = 0; k < 3; k++) *(u32 *)(engine[k]+0x10) = move[i].token;
        *(u32 *)(group+0x88) = move[i].order; group[UO_GROUP_OPTIONS+1] = move[i].fast;
        test_ms += SL_ORDERS_MS;
        sl_order_tick(0,0,0);
        sl_order_rec r;
        assert(record_get(&g_sl_orders,sl_key(0x13),&r));
        assert(sl_move_state(&r) == move[i].state);
        sl_card card; sl_memory mem; sl_sim_rec engaged; float supply = -1;
        memset(&card,0,sizeof card); memset(&mem,0,sizeof mem); engaged.d.target = UT_NO_TARGET;
        sl_card_unit(&g,&card,&mem,&engaged,&supply,sl_own(&g,0x13),0x13,sim_now());
        assert(card.status.state == move[i].state);
    }
    /* a unit whose sim id went to another one is looked up again */
    assert(g_sl_link[2].shown == 0x13 && g_sl_link[2].sim == 0x23);
    sl_t_modules[ENGINE][0x23] = 0; *(u32 *)(engine[2]+8) = 0x25; sl_t_modules[ENGINE][0x25] = (u32)engine[2];
    test_ms += SL_ORDERS_MS; sl_order_tick(0,0,0);
    assert(g_sl_link[2].sim == 0x25 && g_sl_link[0].sim == 0x21);
    puts("selection panel: a unit's order, followed or its stack's, becomes its movement icon");
    fixture();
    puts("selection panel: Tab through the game's handler picks one stack after the other");
}

/* Every patched site, in the order written, for tests/check-patches.py: once with every feature on, once with each
 * one off and once with each group's fingerprints broken, so a restructuring can show that it changes none of it. */
static void patch_list_commit(void)
{
    for (u32 i = 0; i < g_patch_count; i++) {
        const wg_patch *p = &g_patches[g_patch_total+i];
        printf("patch|%s|%08X|",g_patch_name,p->at);
        for (u32 j = 0; j < p->n; j++) printf("%02X",p->after[j]);
        puts("");
    }
}

/* Handlers that joined a chain behind another one: they write nothing of their own. */
static void patch_list_links(void)
{
    for (u32 i = 0; i < g_link_total; i++) {
        const wg_patch *p = &g_patches[g_links[i].patch];
        if (g_links[i].owner != p->owner) printf("link|%s|%08X|%08X\n",g_links[i].owner,p->at,g_links[i].to);
    }
}

static void patch_list(void)
{
    static const struct { const char *name; int *flag; int off; u32 broken; } runs[] = {
        {"everything on",0,0,0},
        {"income off",&g_income_decimals,0,0}, {"airport off",&g_countdown,0,0},
        {"weapon icons off",&g_weapon_icons,0,0}, {"los off",&g_los_overlay,0,0}, {"orders off",&g_orders,0,0},
        {"artillery off",&g_artillery,0,0}, {"panel off",&g_panel_redraw,0,0}, {"minimap off",&g_minimap_compass,0,0},
        {"objective names off",&g_zone_names_fixed,0,0}, {"rail off",&g_rail_redraw,0,0},
        {"events off",&g_events_enabled,0,0}, {"labels off",&g_label_redesign,0,0}, {"selection off",&g_selection,0,0},
        {"HUD drawing broken",0,0,0x10DF610}, {"HUD root broken",0,0,0x10D4F00}, {"battlefield broken",0,0,0xBDE0D0}, {"ground marks broken",0,0,0xB71550}, {"los broken",0,0,0xB3B860}, {"panel broken",0,0,0xBFEA80}, {"rail broken",0,0,0x11DE2A0},
        {"events broken",0,0,0xBFEDE0},
        {"labels broken",0,0,0x11B5B8E}, {"minimap broken",0,0,0x1210100}, {"objective names broken",0,0,0xCBBA30},
        {"panel destructor broken",0,0,0x11D6C50},
    };
    for (u32 i = 0; i < sizeof runs/sizeof runs[0]; i++) {
        fflush(stdout);
        pid_t child = fork();   /* each run starts from the untouched globals */
        assert(child >= 0);
        if (!child) {
            fixture();
            g_income_decimals = g_countdown = g_weapon_icons = g_los_overlay = g_orders = g_artillery = 1;
            g_panel_redraw = g_minimap_compass = g_rail_redraw = g_rail_timer = g_events_enabled = 1;
            g_label_redesign = g_selection = 1;
            g_zone_names = 0; g_zone_names_fixed = 1;
            if (runs[i].flag) *runs[i].flag = runs[i].off;
            if (runs[i].broken) {
                void *page = (void *)(runs[i].broken&~4095u);
                assert(!mprotect(page,4096,PROT_READ|PROT_WRITE));
                *(u8 *)runs[i].broken ^= 1;
                assert(!mprotect(page,4096,PROT_READ|PROT_EXEC));
            }
            list_patches = 1;
            printf("run|%s\n",runs[i].name);
            install_game_features();
            patch_list_links();
            printf("state|income=%d airport=%d weapon_icons=%d los=%d orders=%d artillery=%d incoming=%d camera=%d panel=%d "
                   "panel_clicks=%d panel_dtor=%d minimap=%d rail=%d events=%d root_input=%d labels=%d selection=%d\n",
                   g_income_decimals != 0,g_countdown != 0,g_weapon_icons != 0,g_los_overlay != 0,g_orders != 0,
                   g_artillery != 0,g_in_ok != 0,g_view_camera_ok != 0,g_panel_redraw != 0,g_wb_actions_enabled != 0,
                   g_panel_dtor_ok != 0,g_minimap_compass != 0,g_rail_redraw != 0,g_events_active != 0,g_hud_root_ok != 0,
                   g_label_redesign != 0,g_selection != 0);
            fflush(stdout);
            _exit(0);
        }
        int status;
        assert(waitpid(child,&status,0) == child && status == 0);
    }
}

/* The list the core walks: every entry complete, needs listed above what needs them, and disabling goes along them. */
static void module_checks(void)
{
    pid_t child = fork();       /* leaves every switch off */
    assert(child >= 0);
    if (!child) {
        modules_config("dui.ini");
        u32 rows = 0;
        for (u32 i = 1; i < WF_COUNT; i++) rows += g_modules[i]->row_count;
        assert(rows && g_st_count == rows && g_label_redesign && g_los_overlay && g_rail_redraw && g_zone_names_fixed && !g_zone_names && !g_weapon_icons);
        for (u32 i = 1; i < WF_COUNT; i++) {
            assert(g_modules[i] && g_feature_name[i][0] && !(g_modules[i]->needs >> i));
            assert(!g_modules[i]->needs || g_modules[i]->on || g_modules[i]->disable);
            assert(!(g_modules[i]->uses >> i));
            for (u32 j = 1; j < i; j++) if (g_modules[i]->service) assert(g_modules[j]->service);
            for (u32 j = 1; j < i; j++) assert(strcmp(g_feature_name[i],g_feature_name[j]));
        }
        g_events_active = 1;
        feature_disable(WF_ORDERS); assert(!g_orders && g_los_overlay && g_artillery);
        g_orders = 1;
        feature_disable(WF_LOS); assert(!g_los_overlay && g_orders && g_artillery && g_rail_redraw && g_events_active);
        feature_disable(WF_WORLD); assert(!g_orders && !g_artillery && g_rail_redraw);
        /* Services: only for what is on, and through one another. */
        g_orders = 1;
        u32 wanted = modules_wanted();
        assert((wanted & (WG_NEEDS(WORLD)|WG_NEEDS(CAMERA)|WG_NEEDS(HUD))) == (WG_NEEDS(WORLD)|WG_NEEDS(CAMERA)|WG_NEEDS(HUD)));
        g_orders = g_selection = 0; assert(!(modules_wanted() & (WG_NEEDS(WORLD)|WG_NEEDS(CAMERA))));
        g_panel_redraw = g_rail_redraw = 0; assert(!(modules_wanted() & WG_NEEDS(HUD)));
        g_panel_redraw = g_rail_redraw = 1;
        feature_disable(WF_RAIL); assert(!g_rail_redraw && !g_events_active && !g_events_enabled && g_panel_redraw);
        feature_disable(WF_NONE); feature_disable(WF_COUNT);
        _exit(0);
    }
    int status;
    assert(waitpid(child,&status,0) == child && status == 0);
    puts("modules: list, settings and disabling pass");
}

int main(int argc, char **argv)
{
    assert(sizeof(void *) == 4);
    assert(mmap((void *)WG_IMAGE_BASE,WG_IMAGE_SIZE,PROT_READ|PROT_WRITE,
                MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0) == (void *)WG_IMAGE_BASE);
    if (argc > 1 && !strcmp(argv[1],"patches")) { patch_list(); return 0; }
    module_checks(); image_checks(); patch_checks(); registry_checks(); label_checks(); panel_damage_checks(); feature_dependency_checks(); minimap_checks();
    panel_destroy_checks(); handler_checks(); root_input_dependency_checks(); library_version_checks(); executable_checks(); label_option_checks(); label_crit_kind_checks(); label_line_checks();
    panel_damage_snapshot_checks(); income_checks(); rail_editor_focus_checks(); los_root_input_checks();
    panel_texture_dependency_checks(); options_page_checks(); selection_checks(); selection_view_checks(); selection_key_checks(); zone_name_checks(); feature_off_checks();
    puts("startup: image rejection, atomic patches, rollback, feature dependencies and all panel destructor paths pass");
    return 0;
}
