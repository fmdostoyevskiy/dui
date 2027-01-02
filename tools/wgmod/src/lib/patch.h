/* Startup-only patch transactions and the hook registry. DllMain installs one module at a time,
 * before game callbacks can run. No code/vtable write happens until every
 * trampoline and page protection in that module has been prepared.
 *
 * Any number of modules may hook the same function or vtable slot. Each passes a "next" pointer and calls through it;
 * the registry keeps those pointers right:
 *
 *     static fn_void next_update;
 *     static void THISCALL my_update(void *w) { next_update(w); ... }
 *     hook(0x11E0040, prologue, 5, (void *)my_update, &next_update);
 *
 * Handlers run in the order their modules are installed: the first one called is the outermost. A handler that does not
 * always call next is installed with hook_replace / hook_slot_replace. It goes last, so the others still see every call,
 * and there can be only one. A second one, or two modules patching the same bytes in any other way, is a conflict: the
 * module installed later stays off and the log names both.
 *
 * Checks (bytes_match, image_matches, original_u32) see the game as it was before this DLL patched it, so a module may
 * fingerprint a function another one has hooked. When a transaction fails, the next pointers it set are put back. */
#ifndef WGMOD_PATCH_H
#define WGMOD_PATCH_H

#define WG_IMAGE_BASE 0x00400000u
#define WG_IMAGE_SIZE 0x01E68000u
typedef struct {
    u32 base, allocation_base, allocation_protect, size, state, protect, type;
} wg_memory_info; /* MEMORY_BASIC_INFORMATION, 32-bit */
_Static_assert(sizeof(wg_memory_info) == 28, "VirtualQuery ABI");
IMPORT u32 WINAPI VirtualQuery(const void *, wg_memory_info *, u32);

static u32 g_game_image_end;
static int mapped_readable(u32 at, u32 n)
{
    if (!n || at > ~0u-n) return 0;
    u32 end = at+n;
    while (at < end) {
        wg_memory_info m;
        if (VirtualQuery((const void *)at,&m,sizeof m) != sizeof m ||
            m.state != 0x1000 || (m.protect & 0x100) ||
            !(m.protect & (2|4|8|0x20|0x40|0x80)) || !m.size ||
            m.base > at || m.base > ~0u-m.size || m.base+m.size <= at) return 0;
        at = m.base+m.size;
    }
    return 1;
}

static int validate_game_image(void)
{
    g_game_image_end = 0;
    u32 base = (u32)GetModuleHandleA(0);
    if (base != WG_IMAGE_BASE || !mapped_readable(base,0x40) || *(const unsigned short *)base != 0x5A4D) return 0;
    u32 off = *(const u32 *)(base+0x3C);
    if (off > WG_IMAGE_SIZE-0x78 || !mapped_readable(base+off,0x78)) return 0;
    const u8 *nt = (const u8 *)(base+off);
    if (*(const u32 *)nt != 0x4550 || *(const unsigned short *)(nt+4) != 0x14C ||
        *(const unsigned short *)(nt+20) < 0x60 || *(const unsigned short *)(nt+24) != 0x10B ||
        *(const u32 *)(nt+24+28) != base || *(const u32 *)(nt+24+56) != WG_IMAGE_SIZE ||
        !mapped_readable(base,WG_IMAGE_SIZE)) return 0;
    g_game_image_end = base+WG_IMAGE_SIZE;
    return 1;
}

static int game_image_range(u32 at, u32 n)
{ return at >= WG_IMAGE_BASE && at < g_game_image_end && n <= g_game_image_end-at && mapped_readable(at,n); }

typedef struct wg_fingerprint { u32 at, n, hash; } wg_fingerprint;

/* A patched place. A chain is a function prologue or a vtable slot with handlers; the last of them calls `original`. */
#define PATCH_MAX   512
#define TRAMP_BYTES 16384
#define TRAMP_ONE   32
enum { PATCH_BYTES, PATCH_FUNCTION, PATCH_SLOT };
typedef struct { u32 at, n; u8 before[16], after[16]; u32 kind, original, rewrites; const char *owner; } wg_patch;
typedef struct { u32 patch, to; void *next; u32 prior; int replaces; const char *owner; } wg_link;
typedef struct { u32 at, old; } wg_patch_page;
static u8 *g_tramp_mem;
static u32 g_tramp_used;
static wg_patch g_patches[PATCH_MAX];       /* installed ones, then those of the open transaction */
static wg_link g_links[PATCH_MAX];          /* the same, in the order installed */
static wg_patch_page g_patch_pages[PATCH_MAX*2];
static u32 g_patch_total, g_patch_count;    /* installed, staged */
static u32 g_link_total, g_link_count;
static u32 g_patch_start;
static int g_patch_active, g_patch_failed;
static const char *g_patch_name;

/* A byte of the game as it was before this DLL patched it. */
static u8 original_byte(u32 at)
{
    for (u32 i = 0; i < g_patch_total; i++)
        if (at-g_patches[i].at < g_patches[i].n) return g_patches[i].before[at-g_patches[i].at];
    return *(const u8 *)at;
}
static u32 original_u32(u32 at)
{ return original_byte(at) | (u32)original_byte(at+1)<<8 | (u32)original_byte(at+2)<<16 | (u32)original_byte(at+3)<<24; }

static int image_matches(const wg_fingerprint *guard)
{
    if (!game_image_range(guard->at,guard->n)) return 0;
    int patched = 0;
    for (u32 i = 0; i < g_patch_total && !patched; i++)
        patched = g_patches[i].at < guard->at+guard->n && guard->at < g_patches[i].at+g_patches[i].n;
    u32 hash = 2166136261u;
    for (u32 i = 0; i < guard->n; i++)
        hash = (hash ^ (patched ? original_byte(guard->at+i) : ((const u8 *)guard->at)[i])) * 16777619u;
    if (hash == guard->hash) return 1;
    log_hex("dui: game dependency mismatch at ",guard->at);
    return 0;
}

/* Every fingerprint of a table; stops at (and logs) the first that differs. */
static int images_match(const wg_fingerprint *guards, u32 n)
{
    for (u32 i = 0; i < n; i++) if (!image_matches(&guards[i])) return 0;
    return 1;
}

static int bytes_match(u32 at, const u8 *expect, u32 len)
{
    if (!game_image_range(at,len)) return 0;
    for (u32 i = 0; i < len; i++) if (original_byte(at+i) != expect[i]) {
        log_hex("dui: game build mismatch at ",at); return 0;
    }
    return 1;
}

static void patch_begin(const char *name)
{
    g_patch_name = name;
    g_patch_count = g_link_count = 0; g_patch_start = g_tramp_used;
    g_patch_failed = 0; g_patch_active = 1;
}

/* The installer cannot go on: nothing it staged goes in, and the module is disabled. */
static void patch_refuse(void) { g_patch_failed = 1; }

static void patch_conflict(u32 at, const char *owner)
{
    sbuf b = SBUF(200);
    sb_s(&b,"dui: "); sb_s(&b,g_patch_name); sb_s(&b," and "); sb_s(&b,owner);
    sb_s(&b," both change the game at "); sb_x(&b,at); sb_s(&b,"; "); sb_s(&b,g_patch_name); sb_s(&b," stays off");
    sb_log(&b);
    g_patch_failed = 1;
}

/* The patch that touches any of these bytes, installed or staged; 0 for none. */
static wg_patch *patch_at(u32 at, u32 n)
{
    for (u32 i = 0; i < g_patch_total+g_patch_count; i++)
        if (g_patches[i].at < at+n && at < g_patches[i].at+g_patches[i].n) return &g_patches[i];
    return 0;
}

#define PATCH_NONE 0xFFFFFFFFu
static wg_patch *patch_stage(u32 at, const u8 *bytes, u32 n, u32 rewrites)
{
    if (!g_patch_active || g_patch_failed || !n || n > 16 || g_patch_total+g_patch_count == PATCH_MAX ||
        !game_image_range(at,n)) { g_patch_failed = 1; return 0; }
    wg_patch *p = &g_patches[g_patch_total+g_patch_count++];
    memset(p,0,sizeof *p);
    p->at = at; p->n = n; p->rewrites = rewrites; p->owner = g_patch_name;
    memcpy(p->before,(const void *)at,n); memcpy(p->after,bytes,n);
    return p;
}

/* Changes bytes that are this module's alone. */
static void patch_bytes(u32 at, const u8 *bytes, u32 n)
{
    const wg_patch *other = g_patch_active && !g_patch_failed && n <= 16 ? patch_at(at,n) : 0;
    if (other) { patch_conflict(at,other->owner); return; }
    patch_stage(at,bytes,n,PATCH_NONE);
}

static void patch_u32(u32 at, u32 value) { patch_bytes(at,(const u8 *)&value,4); }

/* Points the 5-byte call at `at` (E8, checked by the caller's fingerprints) at another function. */
static void patch_call(u32 at, void *to) { patch_u32(at+1,(u32)to-at-5); }

/* The handlers of a chain in the order they run: staged ones included or not, the replacing one last. */
static u32 chain_order(u32 patch, int staged, wg_link **out)
{
    u32 n = 0;
    for (int replaces = 0; replaces < 2; replaces++)
        for (u32 i = 0; i < g_link_total+(staged ? g_link_count : 0); i++)
            if (g_links[i].patch == patch && g_links[i].replaces == replaces) out[n++] = &g_links[i];
    return n;
}

static void patch_jump(u8 *out, u32 at, u32 n, u32 to)
{ memset(out,0x90,n); out[0] = 0xE9; to -= at+5; memcpy(out+1,&to,4); }

#define CHAIN_MAX 32
static int chain_join(wg_patch *p, void *to, void *next, int replaces)
{
    wg_link *order[CHAIN_MAX];
    u32 patch = (u32)(p-g_patches), n = chain_order(patch,1,order);
    /* One handler per module and place: a module that wants two things done does both in its own. */
    for (u32 i = 0; i < n; i++)
        if ((replaces && order[i]->replaces) || order[i] >= &g_links[g_link_total]) { patch_conflict(p->at,order[i]->owner); return 0; }
    if (n == CHAIN_MAX || g_link_total+g_link_count == PATCH_MAX) { g_patch_failed = 1; return 0; }
    wg_link *l = &g_links[g_link_total+g_link_count++];
    l->patch = patch; l->to = (u32)to; l->next = next; l->replaces = replaces; l->owner = g_patch_name;
    memcpy(&l->prior,next,4);
    u32 after = n && order[n-1]->replaces ? order[n-1]->to : p->original;
    memcpy(next,&after,4);
    n = chain_order(patch,1,order);
    if (patch >= g_patch_total || order[0] != l) return 1;
    /* Ahead of every handler there: the game has to come here first. */
    u8 bytes[16];
    if (p->kind == PATCH_SLOT) memcpy(bytes,&l->to,4);
    else patch_jump(bytes,p->at,p->n,l->to);
    return patch_stage(p->at,bytes,p->n,patch) != 0;
}

/* Writes the next pointers of a chain, the last one the game's own function. */
static void chain_link(u32 patch)
{
    wg_link *order[CHAIN_MAX];
    u32 n = chain_order(patch,0,order);
    for (u32 i = 0; i < n; i++) {
        u32 after = i+1 < n ? order[i+1]->to : g_patches[patch].original;
        memcpy(order[i]->next,&after,4);
    }
}

/* Whole position-independent instructions only, len 5..16. A failed hook
 * poisons the transaction so callers cannot accidentally install half a group. */
static int hook_function(u32 at, const u8 *expect, u32 len, void *to, void *next, int replaces)
{
    memset(next,0,4);      /* 0 after a failure: callers may ask it instead of the result */
    if (!g_patch_active || g_patch_failed || len < 5 || len > 16 || !bytes_match(at,expect,len)) goto fail;
    wg_patch *p = patch_at(at,len);
    if (p && (p->kind != PATCH_FUNCTION || p->at != at)) { patch_conflict(at,p->owner); return 0; }
    if (!p) {
        if (!g_tramp_mem) g_tramp_mem = VirtualAlloc(0,TRAMP_BYTES,0x3000,0x40);
        if (!g_tramp_mem || g_tramp_used > TRAMP_BYTES-TRAMP_ONE) goto fail;
        u8 *t = g_tramp_mem+g_tramp_used, jump[16];
        memcpy(t,(const void *)at,len);
        patch_jump(t+len,(u32)(t+len),5,at+len);
        patch_jump(jump,at,len,(u32)to);
        p = patch_stage(at,jump,len,PATCH_NONE);
        if (!p) goto fail;
        p->kind = PATCH_FUNCTION; p->original = (u32)t;
        g_tramp_used += TRAMP_ONE;
    }
    if (chain_join(p,to,next,replaces)) return 1;
fail:
    g_patch_failed = 1;
    return 0;
}

/* next: the address of the function pointer the handler calls through. The place must hold `native` in this build. */
static int hook_slot_function(u32 at, u32 native, void *to, void *next, int replaces)
{
    if (!g_patch_active || g_patch_failed || !game_image_range(at,4)) goto fail;
    if (original_u32(at) != native) { log_hex("dui: game build mismatch at ",at); goto fail; }
    wg_patch *p = patch_at(at,4);
    if (p && (p->kind != PATCH_SLOT || p->at != at)) { patch_conflict(at,p->owner); return 0; }
    if (!p) {
        p = patch_stage(at,(const u8 *)&to,4,PATCH_NONE);
        if (!p) goto fail;
        p->kind = PATCH_SLOT; p->original = native;
    }
    if (chain_join(p,to,next,replaces)) return 1;
fail:
    g_patch_failed = 1;
    return 0;
}

static int hook(u32 at, const u8 *expect, u32 len, void *to, void *next) { return hook_function(at,expect,len,to,next,0); }
static int hook_replace(u32 at, const u8 *expect, u32 len, void *to, void *next) { return hook_function(at,expect,len,to,next,1); }
static int hook_slot(u32 at, u32 native, void *to, void *next) { return hook_slot_function(at,native,to,next,0); }
static int hook_slot_replace(u32 at, u32 native, void *to, void *next) { return hook_slot_function(at,native,to,next,1); }

/* Whether n more functions can be hooked, for a part of a transaction that may be left out. */
static int hook_room(u32 n)
{
    if (!g_tramp_mem) g_tramp_mem = VirtualAlloc(0,TRAMP_BYTES,0x3000,0x40);
    return g_tramp_mem && g_tramp_used+n*TRAMP_ONE <= TRAMP_BYTES;
}

static void patch_restore_pages(u32 count)
{
    while (count) {
        wg_patch_page *p = &g_patch_pages[--count];
        u32 ignored;
        if (!VirtualProtect((void *)p->at,4096,p->old,&ignored))
            log_hex("dui: could not restore page protection at ",p->at);
    }
}

/* The staged patches are in the game: they join the installed ones, and the chains they extend are linked up. */
static void patch_keep(void)
{
    u32 kept = g_patch_total;
    for (u32 i = 0; i < g_patch_count; i++) {
        wg_patch p = g_patches[g_patch_total+i];
        if (p.rewrites != PATCH_NONE) { memcpy(g_patches[p.rewrites].after,p.after,p.n); continue; }
        /* Links made in this transaction follow a patch that moves down over a rewrite. */
        for (u32 j = 0; j < g_link_count; j++)
            if (g_links[g_link_total+j].patch == g_patch_total+i) g_links[g_link_total+j].patch = kept;
        g_patches[kept++] = p;
    }
    u32 first = g_link_total;
    g_patch_total = kept; g_link_total += g_link_count;
    g_patch_count = g_link_count = 0;
    for (u32 i = first; i < g_link_total; i++) chain_link(g_links[i].patch);
}

static int patch_commit(void)
{
    u32 pages = 0;
    wg_patch *staged = &g_patches[g_patch_total];
    if (!g_patch_active) return 0;
    g_patch_active = 0;
    if (g_patch_failed) goto abort;
    if (g_tramp_used != g_patch_start &&
        !FlushInstructionCache(GetCurrentProcess(),g_tramp_mem+g_patch_start,g_tramp_used-g_patch_start)) goto abort;
    for (u32 i = 0; i < g_patch_count; i++) {
        const wg_patch *p = &staged[i];
        /* Check again before any write, including concurrent third-party changes. */
        if (!mapped_readable(p->at,p->n) || memcmp((const void *)p->at,p->before,p->n)) {
            log_hex("dui: the game changed while it was being patched, at ",p->at); goto abort;
        }
        u32 last = (p->at+p->n-1)&~4095u;
        for (u32 at = p->at&~4095u; at <= last; at += 4096) {
            u32 j = 0;
            while (j < pages && g_patch_pages[j].at != at) j++;
            if (j < pages) continue;
            wg_patch_page *page = &g_patch_pages[pages];
            page->at = at;
            if (!VirtualProtect((void *)at,4096,0x40,&page->old)) {
                log_hex("dui: could not make patch page writable at ",at); goto abort;
            }
            pages++;
        }
    }
    for (u32 i = 0; i < g_patch_count; i++)
        memcpy((void *)staged[i].at,staged[i].after,staged[i].n);
    if (g_patch_count && !FlushInstructionCache(GetCurrentProcess(),0,0)) {
        /* Pages are still writable. Restore the original code before disabling
         * the feature; never report disabled with live detours left behind. */
        for (u32 i = g_patch_count; i; i--)
            memcpy((void *)staged[i-1].at,staged[i-1].before,staged[i-1].n);
        if (!FlushInstructionCache(GetCurrentProcess(),0,0))
            log_s("dui: instruction cache flush failed after patch rollback\n");
        goto abort;
    }
    patch_restore_pages(pages);
    if (g_patch_count || g_link_count) { log_s("dui: installed "); log_s(g_patch_name); log_s(" patches\n"); }
    patch_keep();
    return 1;
abort:
    patch_restore_pages(pages);
    g_tramp_used = g_patch_start;
    for (u32 i = g_link_count; i; i--) {      /* nothing may take a hook that is not there for installed */
        const wg_link *l = &g_links[g_link_total+i-1];
        memcpy(l->next,&l->prior,4);
    }
    g_patch_count = g_link_count = 0;
    log_s("dui: disabled "); log_s(g_patch_name);
    log_s(": patch transaction aborted; game code unchanged\n");
    return 0;
}

#endif
