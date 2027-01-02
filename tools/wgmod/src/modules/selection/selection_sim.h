/* What the sim says of the units the selection panel shows (selection.h): the order each carries out, its engaged
 * turret, and how high a helicopter is. sl_sim_* run on the sim thread, from the label hooks in labels.h; sl_order_update
 * on the orders' thread (orders.h), where the terrain can be asked. Values are published only for watched units, by the id
 * the UI has for them.
 *
 * That id is not the sim's: the UI's 0xC000002F is another number altogether in the sim (2026-12-27 log). Every sim module
 * with a UI copy carries the UI's id in it (sl_shown_id); the state engine is the one every unit has. */
#ifndef WGMOD_SELECTION_SIM_H
#define WGMOD_SELECTION_SIM_H

#include "lib/battlefield.h"
#include "lib/unit_labels.h"
#include "lib/unit_orders.h"

#define SL_HELI_VT   0x019BA3FCu    /* TMouvementHandlerHelicopter: state +160 */

typedef struct { u32 label; ul_wpn_data d; u8 smoke; float written; } sl_sim_rec;
/* style: an order look (orders.h). height: metres above the ground, known when there is a ground there. */
typedef struct { u8 style, heli, moving, known; float height, written; } sl_order_rec;
RECORD_TABLE(g_sl_sim, sl_sim_rec, 1024);
RECORD_TABLE(g_sl_orders, sl_order_rec, 1024);
static volatile u8 g_sl_watch[8192];   /* bit per id's low half */
static u32 g_sl_watched[SL_UNITS];     /* UI thread: the bits to clear; g_sl_watched_n of them */
static volatile u32 g_sl_watched_n;

static const void *sl_key(u32 id) { return (const void *)(__SIZE_TYPE__)((id << 4) | 1); }   /* a UI id: all share the top bits */
static int sl_watched(u32 id) { return g_sl_watch[(id & 0xFFFF) >> 3] >> (id & 7) & 1; }

/* The UI's id of the unit with state engine se, or ~0. Its bridge (+0C) has the sim's copy of what the UI is told at +1C,
 * made with the id the UI's unit is filed under (0xAF86E0 makes both from one). */
#define SL_STATE_BRIDGE_VT 0x019A2764u
#define SL_STATE_DATA_VT   0x01A12268u
static u32 sl_shown_id(const u8 *se)
{
    const u8 *bridge = mapped_ptr(se,0x1C) ? *(const u8 *const *)(se+0xC) : 0;
    if (!mapped_ptr(bridge,0x24) || *(const u32 *)bridge != SL_STATE_BRIDGE_VT) return ~0u;
    const u8 *data = *(const u8 *const *)(bridge+0x1C);
    return mapped_ptr(data,0x1C) && *(const u32 *)data == SL_STATE_DATA_VT ? *(const u32 *)(data+0x14) : ~0u;
}

/* The orders' thread: the sim's ids of the watched units. All state engines are gone through only when one is missing. */
static struct { u32 shown, sim; } g_sl_link[SL_UNITS];
static void sl_link(u32 n)
{
    u32 missing = 0;
    for (u32 i = 0; i < n; i++) {
        u32 shown = g_sl_watched[i];
        if (g_sl_link[i].shown == shown && g_sl_link[i].sim != ~0u &&
            sl_shown_id(sim_module(0,0xC8,g_sl_link[i].sim,UO_VT_STATE_ENGINE)) == shown) continue;
        g_sl_link[i].shown = shown; g_sl_link[i].sim = ~0u;
        missing++;
    }
    module_span spans[2];
    if (!missing || !module_spans(module_collection(0,0xC8),spans)) return;
    for (u32 s = 0; s < 2; s++)
        for (u32 k = 0; missing && k < spans[s].n && k < 65536; k++) {
            const u8 *se = module_slot(&spans[s],k);
            if (!mapped_ptr(se,0x1C) || *(const u32 *)se != UO_VT_STATE_ENGINE) continue;
            u32 shown = sl_shown_id(se);
            if (shown == ~0u || !sl_watched(shown)) continue;
            for (u32 i = 0; i < n; i++)
                if (g_sl_link[i].shown == shown && g_sl_link[i].sim == ~0u) { g_sl_link[i].sim = *(const u32 *)(se+8); missing--; }
        }
    static int said;
    if (!missing || said) return;
    said = 1;
    sbuf b = SBUF(160);
    sb_s(&b,"dui: selection panel: units without a state engine in the sim: "); sb_i(&b,(int)missing);
    sb_s(&b," of "); sb_i(&b,(int)n);
    sb_log(&b);
}

/* Each distinct pair of a unit's own state and its stack's order once, with what becomes of it. */
static void sl_order_say(u32 id, u32 state, u32 order, u32 style)
{
    static struct { u32 state, order, style; } seen[24];
    static u32 n;
    for (u32 i = 0; i < n; i++) if (seen[i].state == state && seen[i].order == order && seen[i].style == style) return;
    if (n == sizeof seen/sizeof seen[0]) return;
    seen[n].state = state; seen[n].order = order; seen[n++].style = style;
    sbuf b = SBUF(200);
    sb_s(&b,"dui: selection panel: unit "); sb_x(&b,id); sb_s(&b,", state "); sb_x(&b,state);
    sb_s(&b,", its stack's order "); sb_x(&b,order); sb_s(&b,": ");
    sb_s(&b,g_uo_style_names[style < UO_STYLES ? style : UO_OTHER]);
    sb_log(&b);
}

/* The look (orders.h) of the order unit id carries out: a stack's follower has its stack's, and so has a unit that says
 * it does nothing while its stack's queue still holds an order to go somewhere (2026-12-27 log: a Move at the front of
 * the queue, state DoNothing). */
static u32 sl_order(u32 id)
{
    const u8 *se = sim_module(0,0xC8,id,UO_VT_STATE_ENGINE);
    if (!mapped_ptr(se,0x1C)) se = 0;
    u32 stack;
    const u8 *queue = uo_queue_find(id,&stack);
    const u32 *group = mapped_ptr(queue,0x24) && *(const u32 *)(queue+0x20) ? (const u32 *)*(const u32 *)(queue+0x1C) : 0;
    const u8 *front = mapped_ptr(group,4) ? sim_module(1,0x88,group[0],UO_VT_GROUP) : 0;
    if (!mapped_ptr(front,UO_GROUP_OPTIONS+2)) front = 0;
    u32 token = se ? *(const u32 *)(se+0x10) : ~0u, order = front ? uo_group_token(front) : ~0u, offset = 0, front_offset = 0;
    const char *name;
    u32 style = se ? uo_style(token,&offset,&name) : UO_NONE;
    u32 look = front ? uo_style(order,&front_offset,&name) : UO_NONE;
    int goes = look == UO_MOVE || look == UO_REVERSE || look == UO_HUNT || look == UO_SUPPLY || look == UO_UNLOAD;
    if (offset == UO_TOKEN_FOLLOW && goes) style = look;
    if (style == UO_NONE && (goes || look == UO_LOAD || look == UO_EVACUATE || look == UO_ALTITUDE)) { style = look; offset = front_offset; }
    if (offset == 0x44) style = UO_MOVE;     /* climbing */
    if (style == UO_MOVE && front && !front[UO_GROUP_OPTIONS+1]) style = UO_QUICK_MOVE;   /* as od_unit draws it */
    sl_order_say(id,token,order,style);
    return style;
}

/* The engaged turret that fires next, and whether its weapon in use lays smoke. */
static void sl_turret(const u32 *units, const void *id, sl_sim_rec *r)
{
    const u8 *m = ul_unit_module(units,id);
    if (!mapped_ptr(m,0x28)) return;
    u8 *const *tur = *(u8 *const *const *)(m+0x20);
    u32 n = *(const u32 *)(m+0x24);
    if (n > 16 || !mapped_ptr(tur,n*4)) return;
    for (u32 t = 0; t < n; t++) {
        u8 *T = tur[t];
        if (!mapped_ptr(T,TURRET_UI+0x18)) continue;
        const u8 *ui = T+TURRET_UI;
        if (*(const int *)(ui+4) == -1 || (signed char)ui[0x14] >= 0) continue;   /* as ul_wpn_unit_note */
        ul_wpn_turret(T,&r->d);
        u32 active = *(const u32 *)(T+0x80);
        const u8 *w = *(const u8 *const *)(T+TURRET_WEAPONS)+active*TURRET_WEAPON_SIZE;
        const u8 *holder = active < 16 && mapped_ptr(w,TURRET_WEAPON_SIZE) ? *(const u8 *const *)(w+0x14) : 0;
        const u8 *ammo = mapped_ptr(holder,0x10) ? *(const u8 *const *)(holder+0xC) : 0;
        r->smoke = mapped_ptr(ammo,0x110) && *(const u32 *)(ammo+0x10C) != 0;
        return;
    }
}

/* Sim thread, per unit of a label and then once for the label: 0xC02C20 runs the pair for each label in turn. */
static struct { const void *rec; u32 n; u32 id[8]; sl_sim_rec r[8]; } g_sl_acc;
static void sl_sim_unit(const u32 *units, const void *id, const void *rec)
{
    if (g_sl_acc.rec != rec) { g_sl_acc.rec = rec; g_sl_acc.n = 0; }
    if (!g_sl_watched_n || g_sl_acc.n == 8) return;
    u32 unit = sl_shown_id(sim_module(0,0xC8,*(const u32 *)id,UO_VT_STATE_ENGINE));
    if (unit == ~0u || !sl_watched(unit)) return;
    sl_sim_rec *r = &g_sl_acc.r[g_sl_acc.n];
    memset(r,0,sizeof *r);
    r->d.target = UT_NO_TARGET; r->d.rounds = -1;
    sl_turret(units,id,r);
    g_sl_acc.id[g_sl_acc.n++] = unit;
}
static void sl_sim_label(const void *l, const void *rec)
{
    u32 n = g_sl_acc.rec == rec ? g_sl_acc.n : 0;
    float now = ul_sim_clock();
    g_sl_acc.rec = 0; g_sl_acc.n = 0;
    if (now < 0) return;
    for (u32 i = 0; i < n && i < 8; i++) {
        sl_sim_rec *r = &g_sl_acc.r[i];
        r->label = (u32)l; r->written = now;
        record_store(&g_sl_sim,sl_key(g_sl_acc.id[i]),0,r);
    }
}

/* The orders' thread: what the watched units are told to do, and how high the helicopters are. */
#define SL_ORDERS_MS 100
static void sl_order_update(void)
{
    static u32 last;
    u32 tick = GetTickCount();
    int ticks = sim_ticks();
    if (!g_selection || tick-last < SL_ORDERS_MS || ticks < 0) return;
    last = tick;
    float metre = world_units_per_metre();
    u32 n = g_sl_watched_n;
    if (n > SL_UNITS) n = SL_UNITS;
    sl_link(n);
    for (u32 i = 0; i < n; i++) {
        u32 id = g_sl_link[i].sim;
        if (id == ~0u) continue;
        sl_order_rec r = {(u8)sl_order(id),0,0,0,0,(float)ticks*0.2f};
        const u8 *h = sim_module(0,0xA8,id,SL_HELI_VT);
        if (mapped_ptr(h,0x164)) {
            u32 state = *(const u32 *)(h+0x160);
            float at[3], ground;
            r.heli = 1;
            r.moving = !(state == 2 || state == 3 || state == 10 || state == 17);   /* its own IsMoving, 0xCE1E60 */
            if (metre > 0 && uo_unit_position(uo_object(id),id,at) && world_ground_height(at[0],at[1],&ground)) {
                r.known = 1; r.height = (at[2]-ground)/metre;
            }
        }
        record_store(&g_sl_orders,sl_key(g_sl_link[i].shown),0,&r);
    }
}
static void sl_order_tick(void *cursor, void *position, int feedback)
{ (void)cursor; (void)position; (void)feedback; sl_order_update(); }

#endif
