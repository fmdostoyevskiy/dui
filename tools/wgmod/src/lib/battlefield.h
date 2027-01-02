/* Service: work on the battlefield. Two hooks on the cursor of the IA give modules a turn on the thread that owns the
 * simulation's objects (WH_WORLD_TICK), and a render task of our own, one per tactical-feedback proxy, a turn to draw on
 * the ground (WH_WORLD_DRAW, with world_draw.h). Registration and removal of the task happen in the same UI lifecycle as
 * the game's original line task. It owns no IA object, resource, renderer or gfx pointer; +40 is its owning UI proxy. */
#ifndef WGMOD_BATTLEFIELD_H
#define WGMOD_BATTLEFIELD_H

#include "lib/handlers.h"
#include "lib/world_draw.h"

/* feedback: of the selected units, at position (or 0); else the shared input, and the mouse is at cursor+0C. */
typedef void (*world_tick_fn)(void *cursor, void *position, int feedback);
typedef void (*world_draw_fn)(void *batch);
/* Where the handlers stand. What is drawn first lies under the rest. */
enum { WORLD_TICK_LOS = 0, WORLD_TICK_UNITS = 10, WORLD_TICK_ORDERS = 20 };
enum { WORLD_DRAW_ORDERS = 0, WORLD_DRAW_LOS = 10 };

static int g_battlefield_ok;
static volatile u32 g_world_tick_busy;      /* one tick at a time; nested and competing calls only forward */
enum { BF_DIAG_RENDER, BF_DIAG_BATCH, BF_DIAG_PROXY, BF_DIAG_MANAGER, BF_DIAG_RESOURCE, BF_DIAG_TASK, BF_DIAG_TASK_FAILED };
static volatile u32 g_bf_diagnostics;
static void bf_log_once(u32 stage, const char *message) { if (first_time(&g_bf_diagnostics,stage)) log_s(message); }

/* ---- the simulation's thread ---- */

typedef void (THISCALL *fn_cursor_feedback)(void *, u32, void *, void *, int);
typedef u32 (THISCALL *fn_cursor_input)(void *, const float *, void *, void *, int, int);
static fn_cursor_feedback orig_cursor_feedback;
static fn_cursor_input orig_cursor_input;

static void THISCALL hk_cursor_feedback(void *cursor, u32 event, void *order, void *position, int flag)
{
    int ours = __sync_bool_compare_and_swap(&g_world_tick_busy,0,1);
    orig_cursor_feedback(cursor,event,order,position,flag);
    if (!ours) return;
    HANDLERS_CALL(WH_WORLD_TICK,world_tick_fn,(cursor,position,1));
    __sync_lock_release(&g_world_tick_busy);
}

static u32 THISCALL hk_cursor_input(void *cursor, const float *position, void *units,
                                   void *targets, int flag, int feedback)
{
    int ours = __sync_bool_compare_and_swap(&g_world_tick_busy,0,1);
    u32 result = orig_cursor_input(cursor,position,units,targets,flag,feedback);
    if (!ours) return result;
    /* BE00B9..BE00D4 dispatches empty input through vtable+38 instead of
     * vtable+34, bypassing BE0130 and therefore BDE0D0. The shared input
     * has already copied/clamped the mouse's world XYZ into cursor+0C. */
    HANDLERS_CALL(WH_WORLD_TICK,world_tick_fn,(cursor,0,0));
    __sync_lock_release(&g_world_tick_busy);
    return result;
}

/* ---- the render thread ---- */

typedef void (THISCALL *fn_los_proxy_update)(void *);
typedef void *(THISCALL *fn_los_proxy_destroy)(void *, u32);
typedef void *(__attribute__((cdecl)) *fn_los_task_allocate)(u32);
typedef void *(THISCALL *fn_los_task_construct)(void *);
typedef void (THISCALL *fn_los_task_register)(void *, void *, int);
typedef void (THISCALL *fn_los_task_reschedule)(void *, u32);
typedef void *(THISCALL *fn_los_task_destroy)(void *, u32);
static fn_los_proxy_update orig_world_proxy_update;
static fn_los_proxy_destroy orig_world_proxy_destroy;
static fn_los_task_allocate g_render_task_allocate = (fn_los_task_allocate)0x1304F50;
static fn_los_task_construct g_render_task_construct = (fn_los_task_construct)0x588D00;
static fn_los_task_register g_render_task_register = (fn_los_task_register)0x58D630;
static fn_los_task_reschedule g_render_task_reschedule = (fn_los_task_reschedule)0x58E490;
static fn_los_task_destroy g_render_task_destroy = (fn_los_task_destroy)0x1305390;
static void **g_render_task_manager = (void **)0x2044658;
typedef struct { void *proxy, *task; } owned_task;
static owned_task g_owned_tasks[4];
static u32 g_render_task_vtable[3];

static void THISCALL battlefield_task_render(void *task)
{
    /* Registration queues one execution. Match 1308B2E..1308B37: reschedule
     * for the next frame BEFORE any early return. */
    g_render_task_reschedule(task,1);
    bf_log_once(BF_DIAG_RENDER,"dui: battlefield: render callback reached\n");
    u8 *proxy = (u8 *)*(u32 *)((u8 *)task+0x40);
    /* Like the original renderer, resources are borrowed only within the owner's
     * callback. The owner's deleting destructor removes this task before teardown. */
    u8 *resources = (u8 *)*(u32 *)(proxy+0x98);
    u8 *resource = resources ? (u8 *)*(u32 *)(resources+0x10) : 0;
    void *batch = resource ? (void *)*(u32 *)(resource+0x2C) : 0;
    if (!batch) { bf_log_once(BF_DIAG_BATCH,"dui: battlefield: waiting: render resource has no mesh batch\n"); return; }
    /* Each draw takes the render-busy flag inside (a registered lock word: a fault releases it). */
    HANDLERS_CALL(WH_WORLD_DRAW,world_draw_fn,(batch));
}

static void THISCALL hk_world_proxy_update(void *proxy)
{
    orig_world_proxy_update(proxy);
    if (!g_battlefield_ok) return;
    bf_log_once(BF_DIAG_PROXY,"dui: battlefield: tactical proxy update reached\n");
    if (!*g_render_task_manager) {
        bf_log_once(BF_DIAG_MANAGER,"dui: battlefield: waiting: task manager unavailable\n"); return;
    }
    u8 *resources = (u8 *)*(u32 *)((u8 *)proxy+0x98);   /* lint: ok the proxy being updated owns its line resource */
    if (!resources || !*(u32 *)(resources+0x10)) {
        bf_log_once(BF_DIAG_RESOURCE,"dui: battlefield: waiting: tactical proxy has no line resource\n"); return;
    }
    owned_task *slot = 0;
    for (u32 i = 0; i < 4; i++) {
        if (g_owned_tasks[i].proxy == proxy) return;
        if (!g_owned_tasks[i].proxy && !slot) slot = &g_owned_tasks[i];
    }
    if (!slot) {
        bf_log_once(BF_DIAG_TASK_FAILED,"dui: battlefield: waiting: no free render task slot\n"); return;
    }
    void *task = g_render_task_allocate(0x48);
    if (!task) {
        bf_log_once(BF_DIAG_TASK_FAILED,"dui: battlefield: waiting: render task allocation failed\n"); return;
    }
    g_render_task_construct(task);
    *(u32 *)task = (u32)g_render_task_vtable;
    *(u32 *)((u8 *)task+0x40) = (u32)proxy;
    slot->proxy = proxy; slot->task = task;
    g_render_task_register(task,*g_render_task_manager,1);
    bf_log_once(BF_DIAG_TASK,"dui: battlefield: render task registered\n");
}

static void *THISCALL hk_world_proxy_destroy(void *proxy, u32 flags)
{
    for (u32 i = 0; i < 4; i++) if (g_owned_tasks[i].proxy == proxy) {
        void *task = g_owned_tasks[i].task;
        g_owned_tasks[i].proxy = g_owned_tasks[i].task = 0;
        g_render_task_destroy(task,1); /* Original deleting dtor unregisters, then frees 48. */
    }
    return orig_world_proxy_destroy(proxy,flags);
}

/* Hooks for the cursor and the render task: for LoS, orders, artillery and the selection's unit states. */
static void install_battlefield(void)
{
    static const wg_fingerprint guards[] = {
        /* The cursor: shared input (raw world XYZ storage, empty-selection dispatch), the selected unit's feedback and its
         * caller (world XYZ is the third argument). */
        {0xBDE0D0,0x24D,0x70079FADu}, {0xBDFEF0,0x240,0x2C5CD5D0u},
        {0xBE0787,0x19,0xC23BBCB0u},
        /* Distances, the ground's height and the map's border. */
        {0xB91FC2,0x10,0xF02D4954u}, {0xBD7607,0x20,0x3286B4CAu},
        {0xBAED80,0xD1,0x399755F7u}, {0x6B2930,0x56,0x8B1DD760u},
        /* The tactical proxy, its line resource and batch, and the render tasks. */
        {0x1308E30,0x2D9,0xAF79F7A2u}, {0x130AA30,0x1AB,0x00B144DDu},
        {0x1305750,0xFD,0x3714CD2Bu}, {0x1308160,0x20E,0x2F8D8EC7u},
        {0x588D00,0x40,0x2C7A2E40u}, {0x58D630,0x40,0xDE56FAF9u},
        {0x1305390,0x34,0x9A6AB12Au}, {0x58E490,0x49,0x45A7C8F6u},
        {0x1304F50,0x24,0x0A4313E8u}, {0x1304F80,0x40,0xE893B81Au}
    };
    if (!images_match(guards,sizeof guards/sizeof guards[0])) {
        log_s("dui: battlefield drawing off (query/task helper fingerprint mismatch)\n"); patch_refuse(); return;
    }
    if (g_clock_frequency <= 0) { log_s("dui: battlefield drawing off (timer unavailable)\n"); patch_refuse(); return; }
    static const u8 prologue[5] = {0x55,0x8B,0xEC,0x6A,0xFF};
    hook(0xBDE0D0,prologue,5,(void *)hk_cursor_feedback,&orig_cursor_feedback);
    hook(0xBDFEF0,prologue,5,(void *)hk_cursor_input,&orig_cursor_input);
    /* These two hooks preserve original ownership, even when nothing is ever drawn. */
    static const u8 update[6] = {0x83,0xEC,0x08,0x56,0x8B,0xF1};
    static const u8 destroy[5] = {0x55,0x8B,0xEC,0x6A,0xFF};
    g_render_task_vtable[0] = 0x1305390;
    g_render_task_vtable[1] = 0x51BC20;
    g_render_task_vtable[2] = (u32)battlefield_task_render;
    hook(0x1305750,destroy,5,(void *)hk_world_proxy_destroy,&orig_world_proxy_destroy);
    hook(0x130AA30,update,6,(void *)hk_world_proxy_update,&orig_world_proxy_update);
    g_battlefield_ok = 1;
}

#endif
