/* The selection panel in the game: UNITS / GROUPS / AIRPORT tabs where the airport panel is (selection_layout.h draws
 * them), picking stacks out of the selection without losing it, Tab, and the unit's 3D view.
 * How the game's parts below were found: tools/re/selection-notes.md.
 *
 * The game has one selection, the units that take orders. The panel remembers the whole one and hands the game the part
 * picked in it; selection_track.h tells the player's own selecting on the battlefield from what the panel handed over.
 *
 * Threads: everything here is the UI thread's, except selection_sim.h, which publishes what the sim says of the units the
 * panel watches as values. */
#ifndef WGMOD_SELECTION_H
#define WGMOD_SELECTION_H

#include "lib/keys.h"
#include "selection_layout.h"
#include "selection_track.h"
#include "selection_sim.h"

#define SL_LEFT_VT      0x019FFE84u   /* TUIWargame2InGameHUDLeftCubeAction */
#define SL_LEFT_DRAW    0x011D0A30u
#define SL_LEFT_INPUT   0x011D0D00u
#define SL_TAB_KEY      0x009AB920u   /* (handler, key event, byte *consumed): Tab moves the focus between types */
#define SL_HANDLER_VT   0x01987E84u   /* TSelectionHandlerInGame */
#define SL_GROUPS_VT    0x019B4608u
#define SL_LAYOUT       ((fn_void)0x010C4250)
#define SL_LEFT_UPDATE  ((fn_void)0x011CFD90)
#define SL_CONTAINER_INPUT ((ui_input_fn)0x010C5290)
#define SL_SELECT       ((sl_select_fn)0x00993030)   /* what a control group's recall ends in: mode 0 replaces */
#define SL_KEY_BASE     ((sl_key_fn)0x0099A090)   /* what the Tab handler hands every key on to */
#define SL_RECALL       ((sl_recall_fn)0x00ACA6C0)
#define SL_SET_CHECKED  ((fn_void_int)0x01169490) /* a toggle's state, without telling its listener */
#define SL_OPEN_AIRPORT ((fn_void)0x011C5550)
#define SL_EMPTY_LIST   ((fn_void)0x010D0480)
typedef void (THISCALL *sl_key_fn)(void *, void *, u8 *);
typedef void (THISCALL *sl_recall_fn)(void *, int, int);
typedef struct { u32 room, unused; const u32 *id; u32 n; } sl_ids;   /* the engine's array: capacity, -, data, count */
typedef void (THISCALL *sl_select_fn)(void *handler, const u32 *mode, const sl_ids *ids);

/* The left HUD block L */
#define SL_L_SIZE    0xF0
#define SL_L_MANAGER 0xC0     /* +14 its resources (+44 drawer style), +B0 control groups */
#define SL_L_COLUMN  0xC4     /* the vertical list of: view header, 3D view, airport, title, button bar; each in a cell */
#define SL_L_AIRPORT 0xC8
#define SL_L_VIEW    0xCC
#define SL_L_BUTTON  0xE0     /* the airport toggle; +5 checked */
#define SL_L_VIEW_ON 0xEC     /* the 3D view is wanted */
#define SL_L_PLANES  0xEE     /* the player has an airport */
#define SL_LIST_COUNT 0xC8
#define SL_CELL_VT    0x019EA854u     /* what a list wraps every item in (0x10C70A0): the item is its only child */

/* TUIWargame2InGameHUDSelectionPanel, bottom centre: holds the selected-unit panel, or for a mixed selection the game's
 * strip of unit labels (TUIWargame2InGameHUDMultiSelectionPanel), which this panel replaces. */
#define SL_HOLDER_VT     0x01A0185Cu
#define SL_HOLDER_UPDATE ((fn_void)0x011F8CE0)   /* its draw (0x11F9E90) is this, then the children */
#define SL_H_STRIP       0xB8

/* Selection handler: committed ids +84, count +88. Module keys (offsets in the table at UNIT_KEYS). */
#define SL_KEY_TEAM    0x088
#define SL_KEY_COMPANY 0x138
#define SL_KEY_LABEL   0x174

#define SL_WAIT_MS   1000             /* longest a handed over selection may take to be the game's */
#define SL_SUPPLY_MS 3000
#define SL_GROUPS_MS 250

/* ---- UI thread: state ---- */

typedef struct { const void *map; char name[64]; u32 nato, rts; int plane; } sl_known;   /* a unit type */
typedef struct { u32 stack, seen, supply_ms; float supply; int size; ut_aim_mem aim; } sl_memory;   /* a card's, between frames */

static u8 *g_sl_left;                  /* the block this state belongs to: one per match */
static sl_track g_sl;                  /* the whole selection and what of it is picked */
static const void *g_sl_order[SL_CARDS];             /* the types in the order they first showed */
static u32 g_sl_order_n;
static sl_known g_sl_known[128];
static u32 g_sl_known_n;
static sl_memory g_sl_memory[SL_CARDS*2];
static sl_model g_sl_model;
static sl_layout g_sl_layout;
static int g_sl_tab, g_sl_active, g_sl_pressed, g_sl_hover, g_sl_planes;
static int g_sl_view_on, g_sl_view_seen;   /* the 3D button; the block's flag as last set. The button outlives the match */
static u32 g_sl_tick, g_sl_drawn_events, g_sl_groups_tick;
static u32 g_sl_noted, g_sl_shown;     /* dui.log lines written for this block, and statuses named there */
static const void *g_sl_strip_off;     /* the holder whose strip is hidden; compared, never followed */
static float g_sl_bar_top;             /* the tab bar's top: the block takes the clicks from there down */
static u32 g_sl_since;                 /* when the current whole was selected; 0 once its records were looked at */

static void sl_watch_clear(void)
{
    for (u32 i = 0; i < g_sl_watched_n; i++) g_sl_watch[(g_sl_watched[i] & 0xFFFF) >> 3] = 0;
    g_sl_watched_n = 0;
}
static void sl_watch(void)
{
    sl_watch_clear();
    for (u32 i = 0; i < g_sl.n; i++) {
        u32 id = g_sl.unit[i].id;
        g_sl_watched[i] = id;
        g_sl_watch[(id & 0xFFFF) >> 3] |= (u8)(1u << (id & 7));
    }
    g_sl_watched_n = g_sl.n;
}

static void sl_whole_clear(void) { g_sl.n = g_sl_order_n = 0; sl_watch_clear(); }

static void sl_reset(u8 *left)
{
    sl_whole_clear();
    g_sl_left = left;
    memset(&g_sl,0,sizeof g_sl);
    g_sl_known_n = 0;
    g_sl_tab = SL_UNITS_TAB;
    g_sl_active = g_sl_pressed = g_sl_hover = g_sl_planes = 0;
    g_sl_view_seen = -1;
    g_sl_groups_tick = g_sl_noted = g_sl_shown = 0;
    memset(&g_sl_model,0,sizeof g_sl_model);
    memset(&g_sl_layout,0,sizeof g_sl_layout);
    memset(g_sl_memory,0,sizeof g_sl_memory);
    g_sl_since = 0;
}

/* What this frame reads the game through; 0 when a match's objects are not all there. */
typedef struct { u8 *handler, *logic; void *map; const u8 *keys; u32 team; } sl_game;
static int sl_open(sl_game *g)
{
    g->handler = *(u8 **)SEL_HANDLER;
    if (!readable(g->handler,0x164) || *(u32 *)g->handler != SL_HANDLER_VT) return 0;
    void **holder = *(void ***)(g->handler+HANDLER_HOLDER);
    if (!readable(holder,4) || !readable(*(void **)holder,8)) return 0;
    g->logic = ((fn_ptr)(*(void ***)holder)[1])(holder);
    if (!readable(g->logic,0x30)) return 0;
    g->map = *(void **)(g->logic+LOGIC_MAP);
    g->keys = *(const u8 *const *)UNIT_KEYS;
    const u8 *local = *(const u8 *const *)(g->logic+0x28);
    if (!readable(g->map,4) || !readable(g->keys,0x1B0) || !readable(local,0xC)) return 0;
    g->team = *(const u32 *)(local+8);
    return 1;
}

static const u8 *sl_module(const sl_game *g, void *unit, u32 key, u32 size)
{
    const u8 *m = ProxyModule(unit,*(const u32 *)(g->keys+key));
    return readable(m,size) ? m : 0;
}

/* The proxy of unit id if it is the player's own. */
static void *sl_own(const sl_game *g, u32 id)
{
    if (id == 0xFFFFFFFFu) return 0;
    void *unit = UnitMapFind(g->map,id);
    if (!readable(unit,8)) return 0;
    const u8 *link = sl_module(g,unit,SL_KEY_TEAM,0x1C);
    return link && *(const u32 *)(link+0x18) == g->team ? unit : 0;
}

/* Whether the game would let the player select it: not one that is loaded, dead or evacuated. */
static int sl_selectable(const sl_game *g, void *unit)
{
    typedef u8 (THISCALL *fn)(void *, void *);
    return unit && ((fn)(*(void ***)g->handler)[0x40/4])(g->handler,unit);
}

/* The game's own selection, sorted. An enemy's or an ally's unit is not the panel's business: none then. One that has
 * just died may still be listed, without its proxy or team: left out, so it reads as gone and not as deselected. */
static u32 sl_committed(const sl_game *g, u32 *out)
{
    const u32 *id = *(const u32 *const *)(g->handler+0x84);
    u32 n = *(const u32 *)(g->handler+0x88) & 0x7FFFFFF;
    if (!n || n > SL_UNITS || !readable(id,n*4)) return 0;
    u32 k = 0;
    for (u32 i = 0; i < n; i++) {
        void *unit = id[i] != 0xFFFFFFFFu ? UnitMapFind(g->map,id[i]) : 0;
        const u8 *link = readable(unit,8) ? sl_module(g,unit,SL_KEY_TEAM,0x1C) : 0;
        if (!link) continue;
        if (*(const u32 *)(link+0x18) != g->team) return 0;
        out[k++] = id[i];
    }
    sl_sort(out,k);
    return k;
}

/* What a click or a key leaves for the game's own code, which runs outside the guard. */
static struct { int airport, group; void *groups, *select; } g_sl_todo;

/* Hands the picked units to the game, whose next tick makes them its selection. The mouse's own way in, one id at a time
 * (0x991C00), is no good for this: it leaves out, without a word, any unit that has no shape or label registered. */
static void sl_apply(const sl_game *g)
{
    static u32 now[SL_UNITS];
    if (sl_track_send(&g_sl,now,sl_committed(g,now),GetTickCount())) g_sl_todo.select = g->handler;
}
static void sl_apply_native(void)
{
    void *handler = g_sl_todo.select;
    g_sl_todo.select = 0;
    if (!handler || !g_sl.sent_n) return;
    u32 replace = 0;
    sl_ids ids = {g_sl.sent_n,0,g_sl.sent,g_sl.sent_n};
    SL_SELECT(handler,&replace,&ids);
}

static const u8 *sl_groups(void)   /* the control groups; group n's ids at +2C+16n, their count at +30+16n */
{
    const u8 *m = readable(g_sl_left,SL_L_SIZE) ? *(const u8 *const *)(g_sl_left+SL_L_MANAGER) : 0;
    const u8 *r = readable(m,0xB4) ? *(const u8 *const *)(m+0xB0) : 0;
    return readable(r,0x2C+16*SL_GROUPS) && *(const u32 *)r == SL_GROUPS_VT ? r : 0;
}

/* The player's own units of control group n that can be selected, sorted. */
static u32 sl_group_units(const sl_game *g, const u8 *groups, int n, u32 *out)
{
    const u32 *id = *(const u32 *const *)(groups+0x2C+16*n);
    u32 count = *(const u32 *)(groups+0x30+16*n) & 0x7FFFFFF, k = 0;
    if (!count || count > SL_UNITS || !readable(id,count*4)) return 0;
    for (u32 i = 0; i < count; i++) if (sl_selectable(g,sl_own(g,id[i])) && !sl_has(out,k,id[i])) out[k++] = id[i];
    sl_sort(out,k);
    return k;
}

static int sl_is_group(const void *g, const u32 *id, u32 n)
{
    const u8 *groups = sl_groups();
    static u32 units[SL_UNITS];
    for (int i = 0; groups && i < SL_GROUPS; i++) if (sl_same(id,n,units,sl_group_units(g,groups,i,units))) return 1;
    return 0;
}

static int sl_alive(const void *g, u32 id) { return sl_selectable(g,sl_own(g,id)); }
static void sl_follow(const sl_game *g)
{
    static u32 now[SL_UNITS];
    u32 n = sl_committed(g,now);
    int what = sl_track_follow(&g_sl,now,n,sl_alive,sl_is_group,g,GetTickCount());
    if (what == SL_NEW) { g_sl_order_n = 0; g_sl_since = GetTickCount() | 1; }
    if (what || g_sl_watched_n != g_sl.n) sl_watch();
}

/* ---- UI thread: the model ---- */

/* One dui.log line per kind and block. */
enum { SL_SAY_ICON = 8, SL_SAY_STATES, SL_SAY_NO_STATES, SL_SAY_TAB, SL_SAY_NO_TAB, SL_SAY_TAB_SEEN, SL_SAY_TAB_POLLED };
static void sl_say(u32 kind, const char *what, const char *name, int n)
{
    if (!first_time(&g_sl_noted,kind)) return;
    sbuf b = SBUF(200);
    sb_s(&b,"dui: selection panel: "); sb_s(&b,what); sb_s(&b,name);
    if (n >= 0) sb_i(&b,n);
    sb_log(&b);
}

static const sl_known *sl_type_of(const sl_game *g, void *unit)
{
    void *map = *(void **)((u8 *)unit+4);
    for (u32 i = 0; i < g_sl_known_n; i++) if (g_sl_known[i].map == map) return &g_sl_known[i];
    if (!readable(map,0x34)) return 0;
    if (g_sl_known_n == sizeof g_sl_known/sizeof g_sl_known[0]) g_sl_known_n = 0;
    sl_known *k = &g_sl_known[g_sl_known_n];
    memset(k,0,sizeof *k);
    static unit_name_text_cache cache;
    cache.tok[0] = cache.tok[1] = ~0u;
    unit_name_text(map,g->keys,k->name,sizeof k->name,&cache);
    strip_tags(k->name);
    wd_up(k->name,sizeof k->name,k->name);
    /* The label's settings, symbols among them, belong to the stack's descriptor, not the unit's (as 0x11EC9B0). */
    u32 stack_key = *(const u32 *)(g->keys+SL_KEY_COMPANY), key = *(const u32 *)(g->keys+SL_KEY_LABEL);
    const u8 *link = DescFind(map,&stack_key);
    void *stack = readable(link,0x1C) ? *(void *const *)(link+0x18) : 0;
    const u8 *e = readable(stack,0x34) ? DescFind(stack,&key) : 0;
    if (readable(e,0x40)) {
        k->plane = e[0x21] != 0;
        k->nato = *(const u32 *)(e+0x38); k->rts = *(const u32 *)(e+0x3C);
        if (!readable((void *)k->nato,0x30)) k->nato = 0;
        if (!readable((void *)k->rts,0x30)) k->rts = 0;
    }
    if (!k->nato && !k->rts) sl_say(SL_SAY_ICON,"no symbol for ",k->name,-1);
    k->map = map;
    g_sl_known_n++;
    return k;
}

/* The symbol the player has the battlefield labels show (g_ul_icon_style, labels.h). */
static u32 sl_icon(const sl_known *k)
{ return g_ul_icon_style == 1 ? (k->rts ? k->rts : k->nato) : (k->nato ? k->nato : k->rts); }

/* Health as the unit panel shows it (pm_unit_read). */
static int sl_health(const sl_game *g, void *unit, float *hp, float *max)
{
    const u8 *dm = sl_module(g,unit,UNIT_KEY_DAMAGE,0x24);
    if (!dm) return 0;
    float top = float_at(dm,0x18), f = top > 0 ? (top-float_at(dm,0x1C))/top : -1;
    if (!(top > 0)) return 0;
    int shown = 0;
    void *map = *(void **)((u8 *)unit+4);
    if (readable(map,0x34)) {
        u32 key = *(const u32 *)(g->keys+UNIT_KEY_HPDESC);
        const u8 *e = DescFind(map,&key), *d = readable(e,0x1C) ? *(const u8 *const *)(e+0x18) : 0;
        if (readable(d,0x10)) shown = *(const int *)(d+0xC);
    }
    if (shown <= 0 || shown > 100) shown = (int)(top+0.5f);
    *max = (float)shown;
    *hp = (f < 0 ? 0 : f > 1 ? 1 : f)*shown;
    return 1;
}

static sl_memory *sl_remember(u32 stack, u32 tick)
{
    sl_memory *old = &g_sl_memory[0];
    for (u32 i = 0; i < sizeof g_sl_memory/sizeof g_sl_memory[0]; i++) {
        sl_memory *m = &g_sl_memory[i];
        if (m->seen && m->stack == stack) { m->seen = tick | 1; return m; }
        if (!m->seen || (old->seen && tick-m->seen > tick-old->seen)) old = m;
    }
    memset(old,0,sizeof *old);
    old->stack = stack; old->seen = tick | 1; old->supply = -1;
    return old;
}

static int sl_first(int a, int b) { return !a ? b : !b ? a : a < b ? a : b; }   /* of two states, the higher one */

/* What the label of the unit's stack says (labels.h, applied values): refills, and what is below 25 %. */
static int sl_label_state(const u8 *l, int *ammo)
{
    if (!readable(l,0x1B8) || *(const u32 *)l != UL_LABEL_VT) return SL_IDLE;
    int state = SL_IDLE;
    static const u8 tile[3] = {4,5,3};                       /* fractions: missiles, shells, bullets */
    static const unsigned short refill[3] = {0x160,0x162,0x15E};
    float fuel_max = float_at(l,0x60), fuel = float_at(l,0x64), max = float_at(l,0x98);
    if (fuel_max > 0 && fuel <= 0) state = SL_NO_FUEL;
    if (l[0xC8]) state = sl_first(state,SL_REPAIR);
    for (int i = 0; i < 3; i++) if (l[refill[i]]) { state = sl_first(state,SL_REARM); if (state == SL_REARM) *ammo = tile[i]; }
    if (l[0x8C]) state = sl_first(state,SL_REFUEL);
    if (max > 0 && max-float_at(l,0x94) < max*0.25f) state = sl_first(state,SL_LOW_HEALTH);
    if (fuel_max > 0 && fuel < fuel_max*0.25f) state = sl_first(state,SL_LOW_FUEL);
    for (int i = 0; i < 3; i++) {
        float f = float_at(l,UL_LABEL_AMMO+4*i);
        if (f >= 0 && f < 0.25f) { state = sl_first(state,SL_LOW_AMMO); if (state == SL_LOW_AMMO) *ammo = tile[i]; }
    }
    return state;
}

static int sl_move_state(const sl_order_rec *r)
{
    if (r->heli) {
        int up = !r->known || r->height > 4;
        if (r->style == UO_ALTITUDE) return up ? SL_LANDING : SL_LANDED;
        if ((r->style == UO_NONE || r->style == UO_OTHER || r->style == UO_UNLOAD) && !r->moving)
            return !r->known ? SL_IDLE : up ? SL_HOVER : SL_LANDED;
    }
    switch (r->style) {
    case UO_HUNT: return SL_HUNT;
    case UO_QUICK_MOVE: return SL_FAST;
    case UO_REVERSE: return SL_REVERSE;
    case UO_MOVE: case UO_ATTACK: case UO_UNLOAD: case UO_LOAD: case UO_EVACUATE: case UO_SUPPLY: return SL_MOVE;
    default: return SL_IDLE;
    }
}

/* Whether what the sim published at `written` still holds. */
static int sl_recent(float written, float now) { return now >= 0 && now-written <= 2 && now+1 >= written; }
enum { SL_SEEN_ORDER = 1, SL_SEEN_SIM = 2, SL_SEEN_LABEL = 4 };
static u32 g_sl_seen;                  /* which sources of unit states this frame's cards had */

/* The label of a stack as the UI knows it: the label module of the stack's own proxy, +48 (native 0x9B5081). */
static const u8 *sl_stack_label(const sl_game *g, u32 stack)
{
    void *proxy = UnitMapFind(g->map,stack);
    const u8 *m = readable(proxy,8) ? sl_module(g,proxy,SL_KEY_LABEL,0x4C) : 0;
    const u8 *l = m ? *(const u8 *const *)(m+0x48) : 0;
    return readable(l,0x1B8) && *(const u32 *)l == UL_LABEL_VT ? l : 0;
}

/* What the stack's label says, with or without the sim's record: refills, low levels, the engaged target. */
static void sl_card_label(const sl_game *g, sl_card *c, sl_sim_rec *engaged, float now)
{
    const u8 *l = sl_stack_label(g,c->stack);
    if (!l) return;
    g_sl_seen |= SL_SEEN_LABEL;
    int ammo = 3, state = sl_label_state(l,&ammo);
    ul_wpn_rec w;
    if (engaged->d.target == UT_NO_TARGET && record_get(&g_lr_wpn,l,&w) && sl_recent(w.written,now) &&
        w.d.target != UT_NO_TARGET && c->status.state != SL_SMOKE) { engaged->d = w.d; state = sl_first(state,SL_COMBAT); }
    if (sl_first(state,c->status.state) != c->status.state) { c->status.state = state; c->status.ammo = ammo; }
}

/* Adds unit id to its card: the worst health of the stack, the highest state. */
static void sl_card_unit(const sl_game *g, sl_card *c, sl_memory *mem, sl_sim_rec *engaged, float *supply, void *unit,
                         u32 id, float now)
{
    float hp, max;
    if (sl_health(g,unit,&hp,&max) && (!(c->hp_max > 0) || hp*c->hp_max < c->hp*max)) { c->hp = hp; c->hp_max = max; }
    const u8 *load = sl_module(g,unit,UNIT_KEY_SUPPLY,0x24);
    if (load) *supply = (*supply > 0 ? *supply : 0)+float_at(load,0x20);
    sl_sim_rec r;
    sl_order_rec order;
    int state = SL_IDLE, ammo = 3;
    if (record_get(&g_sl_orders,sl_key(id),&order) && sl_recent(order.written,now)) {
        state = sl_move_state(&order);
        g_sl_seen |= SL_SEEN_ORDER;
    }
    c->status.state = sl_first(c->status.state,state);
    if (!record_get(&g_sl_sim,sl_key(id),&r) || !sl_recent(r.written,now)) return;
    g_sl_seen |= SL_SEEN_SIM;
    state = sl_label_state((const u8 *)r.label,&ammo);
    if (r.d.target != UT_NO_TARGET) {
        state = sl_first(state,r.smoke ? SL_SMOKE : SL_COMBAT);
        if (!r.smoke && (engaged->d.target == UT_NO_TARGET || r.d.turret == mem->aim.turret)) *engaged = r;
    }
    if (sl_first(state,c->status.state) != c->status.state) { c->status.state = state; c->status.ammo = ammo; }
}

/* The whole selection as cards: one per stack, the types in the order they first showed. */
static void sl_collect(const sl_game *g, sl_model *m)
{
    static struct { u32 stack; const sl_known *type; int order; u32 n, on; } stack[SL_UNITS];
    static u32 of[SL_UNITS];
    u32 stacks = 0, tick = GetTickCount();
    int order = -1;
    float now = sim_now();
    m->cards = m->size = m->partial = m->more = m->types = 0;
    g_sl_seen = 0;
    for (u32 i = 0; i < g_sl.n; i++) {
        void *unit = sl_own(g,g_sl.unit[i].id);
        of[i] = ~0u;
        const sl_known *type = unit ? sl_type_of(g,unit) : 0;
        if (!type) continue;
        const u8 *company = sl_module(g,unit,SL_KEY_COMPANY,0x1C);
        u32 id = company && *(const u32 *)(company+0x18) != ~0u ? *(const u32 *)(company+0x18) : g_sl.unit[i].id, k = 0;
        while (k < stacks && stack[k].stack != id) k++;
        if (k == stacks) {
            u32 t = 0;
            while (t < g_sl_order_n && g_sl_order[t] != type->map) t++;
            if (t == g_sl_order_n && t < SL_CARDS) g_sl_order[g_sl_order_n++] = type->map;
            stack[k].stack = id; stack[k].type = type; stack[k].order = (int)t; stack[k].n = stack[k].on = 0;
            stacks++;
        }
        of[i] = k; stack[k].n++; stack[k].on += g_sl.unit[i].on != 0;
        m->size++;
    }
    static u8 used[SL_UNITS];
    memset(used,0,stacks);
    for (u32 done = 0; done < stacks; done++) {
        u32 best = ~0u;
        for (u32 k = 0; k < stacks; k++)
            if (!used[k] && (best == ~0u || stack[k].order < stack[best].order ||
                             (stack[k].order == stack[best].order && stack[k].stack < stack[best].stack))) best = k;
        used[best] = 1;
        if (m->cards == SL_CARDS) {
            m->more = (int)(stacks-done); used[best] = 0;
            for (u32 k = 0; k < stacks; k++) m->partial |= !used[k] && !stack[k].on;
            break;
        }
        const sl_known *type = stack[best].type;
        if (!m->types || stack[best].order != order) {
            sl_type *t = &m->type[m->types++];
            memset(t,0,sizeof *t);
            memcpy(t->name,type->name,sizeof t->name);
            t->icon = sl_icon(type); t->first = m->cards; t->on = 1;
            order = stack[best].order;
        }
        sl_type *t = &m->type[m->types-1];
        sl_card *c = &m->card[m->cards];
        memset(c,0,sizeof *c);
        c->stack = stack[best].stack; c->type = m->types-1; c->size = (int)stack[best].n; c->on = stack[best].on != 0;
        t->cards++; t->size += c->size; t->on &= c->on; t->any |= c->on; m->partial |= !c->on;
        sl_memory *mem = sl_remember(c->stack,tick);
        sl_sim_rec engaged;
        engaged.d.target = UT_NO_TARGET;
        float supply = -1;
        for (u32 i = 0; i < g_sl.n; i++)
            if (of[i] == best) sl_card_unit(g,c,mem,&engaged,&supply,sl_own(g,g_sl.unit[i].id),g_sl.unit[i].id,now);
        sl_card_label(g,c,&engaged,now);
        /* handing out supply: the stack's load went down a moment ago, with as many trucks as before */
        if (supply >= 0 && supply < mem->supply && c->size == mem->size) mem->supply_ms = tick | 1;
        mem->supply = supply; mem->size = c->size;
        if (mem->supply_ms && tick-mem->supply_ms < SL_SUPPLY_MS) c->status.state = sl_first(c->status.state,SL_SUPPLY);
        ut_aim_in in;
        memset(&in,0,sizeof in);
        in.now = now; in.ms = tick;
        if (engaged.d.target != UT_NO_TARGET) {
            in.rec = 1; in.target = engaged.d.target; in.turret = engaged.d.turret; in.tstate = engaged.d.tstate;
            in.rounds = engaged.d.rounds; in.aim_start = engaged.d.aim_start; in.aim_end = engaged.d.aim_end;
        }
        ut_aim_out o = ut_aim_step(&mem->aim,&in);
        c->status.aim = o.p; c->status.flashing = o.flashing; c->status.dimmed = o.dimmed;
        m->cards++;
    }
}

/* The first time a status shows in a match, by name: dui.log then says whether an icon that was not seen was drawn. */
static void sl_say_status(const sl_model *m)
{
    static const char *const name[SL_STATES] = {"none","combat","smoke","out of fuel","repair","rearm","refuel","supply","hunt",
        "fast move","landing","move","reverse","hover","landed","low health","low fuel","low ammunition"};
    for (int i = 0; i < m->cards; i++) {
        int state = m->card[i].status.state;
        if (state <= SL_IDLE || state >= SL_STATES || !first_time(&g_sl_shown,(u32)state)) continue;
        sbuf b = SBUF(160);
        sb_s(&b,"dui: selection panel: status icon shown: "); sb_s(&b,name[state]);
        sb_s(&b,", stack "); sb_x(&b,m->card[i].stack); sb_log(&b);
    }
}

/* One line a second after the first selection, and again if it was bad: whether the units' states arrive. */
static void sl_check_states(const sl_model *m)
{
    if (!g_sl_since || !m->cards || GetTickCount()-g_sl_since < 1000) return;
    g_sl_since = 0;
    sl_say(g_sl_seen == 7 ? SL_SAY_STATES : SL_SAY_NO_STATES,"unit states: orders 1, turrets 2, labels 4; there: ","",(int)g_sl_seen);
}

static void sl_collect_groups(const sl_game *g, sl_model *m)
{
    static u32 id[SL_UNITS];
    const u8 *groups = sl_groups();
    memset(m->group,0,sizeof m->group);
    for (int i = 0; groups && i < SL_GROUPS; i++) {
        sl_group *o = &m->group[i];
        const sl_known *type[SL_GTYPES];
        u32 n = sl_group_units(g,groups,(i+1)%10,id);
        for (u32 k = 0; k < n; k++) {
            const sl_known *t = sl_type_of(g,sl_own(g,id[k]));
            if (!t) continue;
            int at = 0;
            while (at < o->types && type[at] != t) at++;
            o->size++;
            if (at == SL_GTYPES) continue;      /* counted in the group's total only */
            if (at == o->types) {
                type[o->types++] = t;
                memcpy(o->type[at].name,t->name,sizeof t->name);
                o->type[at].icon = sl_icon(t); o->type[at].size = 0;
            }
            o->type[at].size++;
        }
        o->active = n && !m->partial && sl_same(id,n,g_sl.sent,g_sl.sent_n);
    }
}

/* Whether every unit of control group n is a plane: its place is the airport tab. */
static int sl_group_flies(const sl_game *g, const u8 *groups, int n)
{
    static u32 id[SL_UNITS];
    u32 count = sl_group_units(g,groups,n,id);
    for (u32 i = 0; i < count; i++) {
        const sl_known *t = sl_type_of(g,sl_own(g,id[i]));
        if (!t || !t->plane) return 0;
    }
    return count != 0;
}

/* ---- UI thread: the left HUD block ---- */

/* Child widgets: the list's end at w+54, first [w+5C]; a child's node is at child+8, the next node at [node+8]. */
static u8 *sl_child(const u8 *w)
{ u8 *node = readable(w,0x60) ? *(u8 **)(w+0x5C) : 0; return node && node != w+0x54 && readable(node-8,0x28) ? node-8 : 0; }
static u8 *sl_sibling(const u8 *w, const u8 *child)
{ u8 *node = readable(child,0x14) ? *(u8 **)(child+0x10) : 0; return node && node != w+0x54 && readable(node-8,0x28) ? node-8 : 0; }

/* The next item of a list after one of its items: they are not each other's siblings, their cells are. */
static u8 *sl_next_item(const u8 *list, const u8 *item)
{
    const u8 *up = readable(item,0x28) ? *(const u8 *const *)(item+8) : 0, *cell = up ? up-0x54 : 0;
    if (!readable(cell,0x60) || *(const u32 *)cell != SL_CELL_VT || *(const u8 *const *)(cell+8) != list+0x54) return 0;
    u8 *next = sl_sibling(list,cell);
    return next && *(const u32 *)next == SL_CELL_VT ? sl_child(next) : 0;
}

/* One line per block and kind: what the panel stands on, or why it is not there. */
static void sl_note(u32 kind, const char *what, const float *r, const float *r2, float s)
{
    if (!first_time(&g_sl_noted,kind)) return;
    sbuf b = SBUF(240);
    sb_s(&b,"dui: selection panel: "); sb_s(&b,what);
    for (int k = 0; k < 2; k++) {
        const float *q = k ? r2 : r;
        if (!q) continue;
        sb_s(&b,k ? "; " : " ");
        for (int i = 0; i < 4; i++) { if (i) sb_s(&b,","); sb_f(&b,q[i],1); }
    }
    sb_s(&b,", scale "); sb_f(&b,s,2);
    sb_log(&b);
}

static int sl_left(const u8 *l)
{
    return readable(l,SL_L_SIZE) && *(const u32 *)l == SL_LEFT_VT && readable(*(u8 *const *)(l+SL_L_MANAGER),0xB4) &&
        readable(*(u8 *const *)(l+SL_L_COLUMN),0x60) && readable(*(u8 *const *)(l+SL_L_AIRPORT),0xCC) &&
        readable(*(u8 *const *)(l+SL_L_VIEW),0xCC) && readable(*(u8 *const *)(l+SL_L_BUTTON),8);
}
static int sl_airport_open(const u8 *l)
{ return (*(const u32 *)(*(const u8 *const *)(l+SL_L_AIRPORT)+SL_LIST_COUNT) & 0x7FFFFFF) != 0; }

/* Whether what the game has selected, anyone's, is one stack. */
static int sl_one_stack(const sl_game *g)
{
    const u32 *id = *(const u32 *const *)(g->handler+0x84);
    u32 n = *(const u32 *)(g->handler+0x88) & 0x7FFFFFF, stack = 0;
    if (!n || n > SL_UNITS || !readable(id,n*4)) return 0;
    int found = 0;
    for (u32 i = 0; i < n; i++) {
        void *unit = id[i] != ~0u ? UnitMapFind(g->map,id[i]) : 0;
        if (!readable(unit,8)) continue;
        const u8 *company = sl_module(g,unit,SL_KEY_COMPANY,0x1C);
        u32 its = company && *(const u32 *)(company+0x18) != ~0u ? *(const u32 *)(company+0x18) : id[i];
        if (found && its != stack) return 0;
        stack = its; found = 1;
    }
    return found;
}

/* The list with the 3D view, and its size; 0 while the game has not put the view into it. */
static u8 *sl_view(const u8 *l, float *w, float *h)
{
    *w = *h = 0;
    u8 *list = *(u8 *const *)(l+SL_L_VIEW);
    if (!(*(u32 *)(list+SL_LIST_COUNT) & 0x7FFFFFF)) return 0;
    const float *r = (const float *)(list+0x14);
    if (!(r[2]-r[0] > 20 && r[2]-r[0] < 2000 && r[3]-r[1] > 20 && r[3]-r[1] < 2000)) return 0;
    *w = r[2]-r[0]; *h = r[3]-r[1];
    return list;
}

/* What the guarded steps of one draw leave for the native calls between them. */
static struct { u8 *hide, *view; int close; pdraw d; int draw; } g_sl_frame;

/* Moves a list (vtable 0x19EA3B0) and everything in it. SetRect alone does not last: it tells the children to lay
 * themselves out again, a child outside a layout pass tells its parent, and the list's answer (0x10D4730) is to give up
 * the rectangle it was just given, so the next draw puts it back where the game had it. During its own layout a list is
 * not told (flags +26 bit 4), so it is moved as if in one. One that waits to be laid out is, first: its cells need it. */
static void sl_move_list(void *list, const float *to)
{
    u8 *flags = (u8 *)list+0x26;
    if (!(*flags & 8)) WbLayout(list);
    else if (!memcmp((u8 *)list+0x14,to,16)) return;
    *flags |= 0x10;
    NW_SET_RECT(list,to);
    *flags &= (u8)~0x10u;
}

/* The parts of the block the panel stands in for: the 3D view's title and button, "GAME PANEL" and its three
 * buttons. "Hidden by its parent" (+27) keeps a widget from being drawn and from taking the mouse. */
static void sl_native_parts(u8 *l, int hidden)
{
    u8 *column = *(u8 **)(l+SL_L_COLUMN), *airport = *(u8 **)(l+SL_L_AIRPORT), *head = sl_child(column);
    u8 *title = sl_next_item(column,airport), *part[3] = {head,title,title ? sl_next_item(column,title) : 0};
    if (head && (sl_child(head) == *(u8 **)(l+SL_L_VIEW) || sl_child(head) == airport)) part[0] = 0;
    for (int i = 0; i < 3; i++) if (part[i]) part[i][0x27] = (u8)((part[i][0x27] & ~1u) | (hidden ? 1u : 0u));
}

/* Where the game has its three buttons, from their row: measured on 2026-12-27, the same as the order buttons on the
 * right. Not asked of the buttons themselves, which are not laid out any more once hidden. s: the interface's scale. */
static void sl_bar_rect(const float *at, const float *row, float s, float *o)
{
    o[0] = at[0]+SL_TAB_INSET*s; o[1] = row[1]+SL_TAB_TOP*s;
    o[2] = at[2]-SL_TAB_INSET*s; o[3] = o[1]+SL_TAB_H*s;
}

/* Off again: what the panel hid comes back. */
static void sl_draw_undo(u8 *l)
{
    g_sl_active = 0;
    if (sl_left(l)) sl_native_parts(l,0);
}

/* Once the game has updated the block: the tab against the airport's own button. */
static void sl_draw_before(u8 *l)
{
    if (g_sl_left != l) sl_reset(l);
    g_sl_active = 0;
    if (!sl_left(l)) { sl_note(0,"off, unexpected left block",0,0,0); return; }
    int planes = l[SL_L_PLANES] != 0, open = sl_airport_open(l);
    /* The game opens the airport by itself when the first plane can come: the player opens the tab instead. */
    if (planes && !g_sl_planes && open && g_sl_tab != SL_AIRPORT_TAB) g_sl_frame.close = 1;
    else if (open && g_sl_tab != SL_AIRPORT_TAB) g_sl_tab = SL_AIRPORT_TAB;
    else if (!open && g_sl_tab == SL_AIRPORT_TAB) g_sl_tab = SL_UNITS_TAB;
    g_sl_planes = planes;
    g_sl_active = 1;
}

/* Then, laid out: where the panel goes, what it shows. */
static void sl_draw_place(u8 *l, void *ctx)
{
    u8 *column = *(u8 **)(l+SL_L_COLUMN), *airport = *(u8 **)(l+SL_L_AIRPORT), *manager = *(u8 **)(l+SL_L_MANAGER);
    const float *at = (const float *)(l+0x14);
    u8 *title = sl_next_item(column,airport), *bar = title ? sl_next_item(column,title) : 0;
    u8 *resources = *(u8 **)(manager+0x14);
    void *textures;
    float s;
    void *drawer = pd_drawer(readable(resources,0x48) ? *(u8 **)(resources+0x44) : 0,&s,&textures);
    if (!drawer || !(s > 0 && s <= 8) || !bar) {
        sl_note(1,!bar ? "off, no title and buttons under the airport's place" : "off, no drawer",at,0,s);
        sl_draw_undo(l); return;
    }
    float k = (at[2]-at[0])/SL_WIDTH, place[4];
    if (!(k > 0.5f*s && k < 2*s)) k = s;
    sl_bar_rect(at,(const float *)(bar+0x14),s,place);
    if (!(place[1] > 200*s && place[1] < 20000)) {
        sl_note(2,"off, buttons out of place: block, buttons",at,place,s);
        sl_draw_undo(l); return;
    }
    sl_native_parts(l,1);
    g_sl_bar_top = place[1];

    sl_game g;
    sl_model *m = &g_sl_model;
    m->tab = g_sl_tab; m->airport = g_sl_planes;
    m->airport_top = sl_airport_open(l) ? ((const float *)(airport+0x14))[1] : 0;
    int one = 0;
    if (sl_open(&g)) {
        one = sl_one_stack(&g);
        sl_follow(&g);
        sl_collect(&g,m);
        sl_check_states(m);
        if (m->tab == SL_UNITS_TAB && sl_choice(m)) sl_say_status(m);
        u32 tick = GetTickCount();
        if (g_sl_tab == SL_GROUPS_TAB && (!g_sl_groups_tick || tick-g_sl_groups_tick >= SL_GROUPS_MS)) {
            g_sl_groups_tick = tick | 1;
            sl_collect_groups(&g,m);
        }
    } else { m->cards = m->types = m->size = m->partial = m->more = 0; memset(m->group,0,sizeof m->group); }

    /* The block's flag, should the game change it, works the button; the game's next update puts the view into its list or
     * takes it out. */
    int seen = l[SL_L_VIEW_ON] != 0;
    if (g_sl_view_seen >= 0 && seen != g_sl_view_seen) g_sl_view_on = seen;
    m->view = g_sl_view_on;
    l[SL_L_VIEW_ON] = (u8)(g_sl_view_seen = g_sl_view_on && one && sl_view_room(m));
    m->view_w = m->view_h = 0;
    if (g_sl_view_seen) g_sl_frame.view = sl_view(l,&m->view_w,&m->view_h);

    sl_layout next;
    sl_arrange(&next,at[0],place,k,m);
    if (next.tab != g_sl_layout.tab || next.shown != g_sl_layout.shown || memcmp(next.tabs,g_sl_layout.tabs,sizeof next.tabs))
        g_sl_pressed = g_sl_hover = 0;
    g_sl_layout = next;
    sl_note(3,"on: block, buttons",at,place,k);
    if (g_sl_frame.view) sl_note(5,"3D view",g_sl_layout.view_at,0,k);
    if (sl_airport_open(l)) sl_note(4,"airport's own place",(const float *)(airport+0x14),0,k);
    u8 *view = *(u8 **)(l+SL_L_VIEW);
    if (view[0x26] & 1) g_sl_frame.hide = view;   /* drawn over the panel, at its place there */
    pf_load_once();
    g_sl_frame.d = (pdraw){drawer,ctx,k,0,textures};
    g_sl_frame.draw = 1;
    g_sl_tick = GetTickCount(); g_sl_drawn_events = g_ui_events;
}

static void sl_draw_panel(void)
{
    pdraw *d = &g_sl_frame.d;
    g_pb_n = 0; g_pi_n = 0;
    sl_draw(d,&g_sl_layout,&g_sl_model,g_sl_hover);
    if (pd_submit(d,"selection panel")) { g_pi_n = 0; sl_draw(d,&g_sl_layout,&g_sl_model,g_sl_hover); }
    pi_flush(d);
}

static void sl_tab_poll(void);

/* What the four places had before. The two draws repeat the game's own step by step, so they never call theirs. */
static fn_panel_draw orig_sl_left_draw, orig_sl_holder_draw;
static ui_input_fn orig_sl_left_input = (ui_input_fn)SL_LEFT_INPUT, orig_sl_holder_input = SL_CONTAINER_INPUT;

/* The game's draw of the block (0x11D0A30) step by step, ours between them; the native calls stay out of the guards. */
static void THISCALL sl_left_draw(void *l, void *ctx)
{
    static int was_on;
    memset(&g_sl_frame,0,sizeof g_sl_frame);
    int on = g_selection && !WG_FEATURE_OFF(WF_SELECTION);
    if (!on && was_on) { was_on = 0; if (readable(l,SL_L_SIZE)) sl_draw_undo(l); }
    if (!(((u8 *)l)[0x26] & 8)) SL_LAYOUT(l);
    SL_LEFT_UPDATE(l);
    if (on) { was_on = 1; WG_GUARD(WF_SELECTION) { sl_draw_before(l); } }
    if (g_sl_frame.close) {
        SL_SET_CHECKED(*(void **)((u8 *)l+SL_L_BUTTON),0);
        SL_EMPTY_LIST(*(void **)((u8 *)l+SL_L_AIRPORT));
        NW_INVALIDATE(l,0);
    }
    if (on && g_sl_active) {
        if (!(((u8 *)l)[0x26] & 8)) SL_LAYOUT(l);
        WG_GUARD(WF_SELECTION) { sl_draw_place(l,ctx); }
    }
    u8 *hide = g_sl_frame.hide;
    if (hide) hide[0x26] &= (u8)~1u;
    NW_CHILDREN(l,ctx);
    if (hide) hide[0x26] |= 1;
    if (g_sl_frame.draw) {
        WG_GUARD(WF_SELECTION) { sl_draw_panel(); }
        if (g_sl_frame.view) {
            sl_move_list(g_sl_frame.view,g_sl_layout.view_at);
            ((fn_panel_draw)(*(void ***)g_sl_frame.view)[2])(g_sl_frame.view,ctx);
        }
        g_sl_todo.select = 0;
        WG_GUARD(WF_SELECTION) { sl_tab_poll(); }
        sl_apply_native();
    }
}

/* ---- UI thread: the game's own strip for a mixed selection ---- */

/* Whether the panel shows this selection. Read from the game and not from what the panel last drew: the strip must not
 * flash on the first frame of a new selection. Someone else's units are not the panel's, so theirs stays. */
static int sl_strip_replaced(const u8 *holder)
{
    static u32 id[SL_UNITS];
    sl_game g;
    return readable(holder,SL_H_STRIP+4) && *(void *const *)(holder+SL_H_STRIP) && g_sl_tick &&
        ui_fresh(g_sl_tick,g_sl_drawn_events) && sl_left(g_sl_left) && sl_open(&g) && sl_committed(&g,id);
}

/* The holder's draw (0x11F9E90), without its children while the strip is one of them. The update always runs: it is what
 * swaps the strip for the selected-unit panel. */
static void THISCALL sl_holder_draw(void *holder, void *ctx)
{
    volatile int hide = 0;
    SL_HOLDER_UPDATE(holder);
    if (g_selection && !WG_FEATURE_OFF(WF_SELECTION)) { WG_GUARD(WF_SELECTION) { hide = sl_strip_replaced(holder); } }
    g_sl_strip_off = hide ? holder : 0;
    if (!hide) NW_CHILDREN(holder,ctx);
}

/* Nor does the hidden strip take the mouse: the battlefield is under it now. */
static void THISCALL sl_holder_input(void *holder, void *input, u8 *event)
{
    if (holder == g_sl_strip_off && *(void **)((u8 *)holder+SL_H_STRIP) && !WG_FEATURE_OFF(WF_SELECTION)) return;
    orig_sl_holder_input(holder,input,event);
}

/* ---- UI thread: clicks and Tab ---- */

static void sl_airport_set(u8 *l, int open)
{
    if (open == sl_airport_open(l)) return;
    SL_SET_CHECKED(*(void **)(l+SL_L_BUTTON),open);
    if (open) SL_OPEN_AIRPORT(l); else { SL_EMPTY_LIST(*(void **)(l+SL_L_AIRPORT)); NW_INVALIDATE(l,0); }
    g_sl_tab = open ? SL_AIRPORT_TAB : g_sl_tab == SL_AIRPORT_TAB ? SL_UNITS_TAB : g_sl_tab;
}

/* The cards the model shows picked become the units that are. keep: stacks past the cards stay as they are. */
static void sl_take(const sl_game *g, int keep)
{
    const sl_model *m = &g_sl_model;
    for (u32 i = 0; i < g_sl.n; i++) {
        void *unit = sl_own(g,g_sl.unit[i].id);
        const u8 *company = unit ? sl_module(g,unit,SL_KEY_COMPANY,0x1C) : 0;
        u32 id = company && *(const u32 *)(company+0x18) != ~0u ? *(const u32 *)(company+0x18) : g_sl.unit[i].id;
        if (!keep) g_sl.unit[i].on = 0;
        for (int c = 0; c < m->cards; c++) if (m->card[c].stack == id) g_sl.unit[i].on = m->card[c].on;
    }
    sl_apply(g);
}

static void sl_all(const sl_game *g)
{
    for (u32 i = 0; i < g_sl.n; i++) g_sl.unit[i].on = 1;
    sl_apply(g);
}

/* What a click does; handing over a selection, the airport's opening or closing and a control group's recall run the
 * game's code, so they are only noted here (g_sl_todo) and done outside the guard. */
static void sl_action(int hit, int add)
{
    sl_game g;
    if (hit == SL_3D) { g_sl_view_on = !g_sl_view_on; return; }
    if (!sl_open(&g)) return;
    if (hit >= SL_TAB0 && hit < SL_ALL) {
        int tab = hit-SL_TAB0;
        if (tab == SL_UNITS_TAB && g_sl_tab == SL_UNITS_TAB) { if (g_sl_model.partial) sl_all(&g); return; }
        if (tab == g_sl_tab) tab = SL_UNITS_TAB;
        g_sl_todo.airport = tab == SL_AIRPORT_TAB ? 1 : -1;
        if (tab != SL_AIRPORT_TAB) g_sl_tab = tab;
        g_sl_groups_tick = 0;
    } else if (hit == SL_ALL) sl_all(&g);
    else if (hit >= SL_CARD0 && hit < SL_GROUP0) { sl_pick(&g_sl_model,hit,add); sl_take(&g,add); }
    else if (hit >= SL_GROUP0 && hit < SL_HITS) {
        const u8 *groups = sl_groups();
        int n = (hit-SL_GROUP0+1)%10;
        if (!groups) return;
        g_sl_todo.groups = (void *)groups; g_sl_todo.group = n;
        sl_whole_clear(); g_sl.sent_n = 0;   /* the group is the whole, even if it is just what was picked */
        if (sl_group_flies(&g,groups,n) && g_sl_planes) g_sl_todo.airport = 1;
        else g_sl_tab = SL_UNITS_TAB;
    }
}

static int sl_shift(void) { return key_down(0xA0) || key_down(0xA1); }

static void sl_input_ours(u8 *l, u8 *event)
{
    if (l != g_sl_left || !g_sl_active || !ui_fresh(g_sl_tick,g_sl_drawn_events) || !readable(event,0x40)) {
        g_sl_pressed = g_sl_hover = 0; return; }
    u32 owner = *(u32 *)(event+0x34);
    int blocked = event[0x2C] || ((event[0x33] || owner) && owner != 2), left = *(int *)(event+0x38);
    float x = *(float *)(event+0x20), y = *(float *)(event+0x24);
    int hit = sl_hit(&g_sl_layout,&g_sl_model,x,y), over = sl_over(&g_sl_layout,x,y);
    g_sl_hover = blocked ? SL_NONE : hit;
    int action = wd_click(&g_sl_pressed,hit,left,blocked);
    if (action) sl_action(action,sl_shift());
    /* Every picked unit died: a click on the battlefield drops the rest of the whole too. */
    if (!blocked && !over && left == 1 && !g_sl.sent_n) sl_whole_clear();
    /* As the game's block, a click on it goes no further; but not on the room the 3D view has in it. */
    const float *r = (const float *)(l+0x14), *a = (const float *)(*(u8 **)(l+SL_L_AIRPORT)+0x14);
    over |= wd_contains(r,x,y) && y >= g_sl_bar_top;
    over |= sl_airport_open(l) && wd_contains(a,x,y);
    if (!event[0x2C] && over) { event[0x33] = 1; *(u32 *)(event+0x34) = 0; }
}

static void THISCALL sl_left_input(void *l, void *input, u8 *event)
{
    if (!g_selection || WG_FEATURE_OFF(WF_SELECTION) || !g_sl_active || l != g_sl_left) {
        orig_sl_left_input(l,input,event); return; }
    SL_CONTAINER_INPUT(l,input,event);
    g_sl_todo.airport = 0; g_sl_todo.groups = g_sl_todo.select = 0;
    WG_GUARD(WF_SELECTION) { sl_input_ours(l,event); }
    sl_apply_native();
    if (g_sl_todo.groups) SL_RECALL(g_sl_todo.groups,g_sl_todo.group,1);
    if (g_sl_todo.airport) sl_airport_set(l,g_sl_todo.airport > 0);
}

/* Tab: the next stack down, Shift+Tab the next one up. Two ways lead here. The game's own handler for the key
 * (0x9AB920), hooked. And the game's key table, looked at once a frame: in the test of 2026-12-27 Tab did nothing and
 * the hook left no line in dui.log, for a reason not found, so a press it does not report within SL_TAB_MS counts too. */
#define SL_TAB_VK 9u
#define SL_TAB_MS 50
enum { SL_TAB_UP, SL_TAB_DOWN, SL_TAB_HOOKED, SL_TAB_POLLED };
static int g_sl_press;                 /* the key's state, and who has answered the press */
static u32 g_sl_press_tick;

/* The player's key for moving the focus through a mixed selection (HK_ChangeFocusFilter); Tab when it is unreadable. */
static u32 sl_tab_key(const u8 *handler)
{
    const u8 *keys = readable(handler,0x164) ? *(const u8 *const *)(handler+0x160) : 0;
    for (int i = 0; i < 2; i++) keys = readable(keys,0x6C) ? *(const u8 *const *)(keys+(i ? 0x68 : 0x48)) : 0;
    u32 key = readable(keys,0x10) ? *(const u32 *)(keys+0xC) : 0;
    return key && key < 256 ? key : SL_TAB_VK;
}

/* Picks the next stack; 0 when there is nothing for the panel to do. */
static int sl_tab_step(const u8 *handler, int back)
{
    sl_game g;
    int next = -1;
    const char *why = !g_sl_active ? "the panel is off" : !ui_fresh(g_sl_tick,g_sl_drawn_events) ? "the panel is not drawn" :
        !sl_choice(&g_sl_model) ? "fewer than two stacks" : !sl_open(&g) || g.handler != handler ? "no match" :
        (next = sl_next_card(&g_sl_model,back ? -1 : 1)) < 0 ? "no stacks" : 0;
    if (why) { sl_say(SL_SAY_NO_TAB,"Tab left to the game: ",why,-1); return 0; }
    sl_say(SL_SAY_TAB,"Tab picks stacks; how many there are: ","",g_sl_model.cards);
    sl_pick(&g_sl_model,SL_CARD0+next,0);
    sl_take(&g,0);
    return 1;
}

/* From the hook. 1 when the press was ours. */
static int sl_tab(const u8 *handler, const u8 *event)
{
    if (!readable(event,9)) return 0;
    u32 key = *(const u32 *)(event+4), bound = sl_tab_key(handler);
    if (key != bound) return 0;
    if (!event[8]) { g_sl_press = SL_TAB_UP; return 0; }
    sl_say(SL_SAY_TAB_SEEN,"Tab reached the game's handler; the key it is bound to: ","",(int)bound);
    if (g_sl_press == SL_TAB_POLLED) return 1;   /* late: this press has been answered */
    g_sl_press = SL_TAB_HOOKED;
    return sl_tab_step(handler,event[2]);
}

/* Once a frame, from the key table. Alt+Tab is Windows'. */
static void sl_tab_poll(void)
{
    const u8 *handler = *(const u8 *const *)SEL_HANDLER;
    u32 now = GetTickCount();
    if (!key_down(sl_tab_key(handler))) { g_sl_press = SL_TAB_UP; return; }
    if (g_sl_press == SL_TAB_UP) { g_sl_press = SL_TAB_DOWN; g_sl_press_tick = now; return; }
    if (g_sl_press != SL_TAB_DOWN || now-g_sl_press_tick < SL_TAB_MS) return;
    g_sl_press = SL_TAB_POLLED;
    if (key_down(0xA4) || key_down(0xA5)) return;
    sl_say(SL_SAY_TAB_POLLED,"Tab seen in the key table only; the key it is bound to: ","",(int)sl_tab_key(handler));
    sl_tab_step(handler,sl_shift());
}
static sl_key_fn orig_sl_key;
static void THISCALL sl_key_event(void *handler, void *event, u8 *consumed)
{
    volatile int ours = 0;
    g_sl_todo.select = 0;
    if (g_selection) { WG_GUARD(WF_SELECTION) { ours = sl_tab(handler,event); } }
    if (!ours) { orig_sl_key(handler,event,consumed); return; }
    sl_apply_native();
    *consumed = 1;
    SL_KEY_BASE(handler,event,consumed);
}

static void install_selection(void)
{
    if (!g_selection) { if (!WG_FEATURE_OFF(WF_SELECTION)) log_s("dui: selection panel off in dui.ini\n"); return; }
    static const u8 b_key[7] = {0x53,0x8B,0x5C,0x24,0x08,0x56,0x57};   /* push ebx; mov ebx,[esp+8]; push esi; push edi */
    static const wg_fingerprint guards[] = {
        /* generated from the shipped build; see tests/check-selection.py */
        /* The left block: vtable, constructor offsets of its parts, draw, update, input, airport open / toggle / availability. */
        {0x19FFE84,0x18,0x4F458B3Bu}, {0x11D0A30,0x24,0xDFE704B5u}, {0x11CFD90,0x200,0x68BB49A8u}, {0x11D0D00,0x44,0xAF60C026u},
        {0x11C5550,0x80,0x02CA730Au}, {0x11C4F50,0xA1,0xE03447BEu}, {0x11CB0C0,0xC0,0x054ABA74u}, {0x11CC850,0xD,0x9AD2DD66u},
        {0x1169490,0x16,0x275F312Au}, {0x10D0480,0x27,0x9FC12EE0u}, {0x10C4250,0x60,0x31D9389Eu}, {0x10C5290,0xC8,0x4DA4FCEDu},
        {0x10C4B90,0x100,0x51AB6AA0u}, {0x10C3D20,0x32,0x544093D1u}, {0x10C11A0,0x58,0x80D3281Au},
        /* A list wraps each item in a cell; the column's items in the order its constructors add them. */
        {0x10CB2E0,0xE8,0x27685D97u}, {0x10C70A0,0x9D,0xBAD23E1Fu}, {0x19EA854,0x3C,0x01E5204Bu},
        {0x11C9C46,0xC,0xEDDEF534u}, {0x11C9CFC,0x11,0x1CC5DE3Au}, {0x11C9DB7,0x11,0x97D548C9u}, {0x11C6744,0xE,0x9B534DADu}, {0x11C7044,0xC,0x86B2B9A2u},
        /* A list's vtable, its answer to a child that wants laying out, and its layout (sl_move_list). */
        {0x19EA3B0,0x3C,0x60C46627u}, {0x10D4730,0x16,0x2DBC3B94u}, {0x10D5400,0x7B,0xA980BA01u}, {0x10C1120,0x7A,0xBA9BDE56u}, {0x10C4E60,0x54,0x5C0917DBu},
        /* Where a stack's symbols are, and its label from the UI's side. */
        {0x11EC9B0,0x53,0xAF254492u}, {0xB11010,0x12,0x4563F16Eu}, {0x9B5064,0x31,0xFE7A8523u}, {0xB17290,0x12,0x8F0B2712u},
        /* The holder of the selected-unit panel and the multi-selection strip: vtable, draw, update; the parent lookup. */
        {0x1A0185C,0x3C,0xEEEA0E00u}, {0x11F9E90,0x17,0xDBDE3EB3u}, {0x11F8CE0,0x414,0x10818EA7u}, {0x10C1EC0,0x4,0x15B675A2u},
        /* Selection handler: vtable (selectable test in slot 16), select (and its use in the recall), commit, Tab and what it forwards to. */
        {0x1987E84,0x4C,0x59E7FEF2u}, {0x993030,0x2F3,0xC0DA3966u}, {0x98CB50,0x130,0x9D811E76u}, {0x975FC0,0x91,0xAB329D9Au}, {0x9A5BEF,0xE,0x02234981u}, {0x996EC0,0x60,0xAF1AE1F6u},
        {0x99E4B0,0x31,0x0905A4D4u}, {0x9AB920,0x68,0x949E8FA6u}, {0x586670,0x4,0x6148CE64u}, {0x99A090,0x20,0xDACBAFA0u},
        /* Control groups: vtable, key handler (digit -> group, ids at +2C + 16n), recall. */
        {0x19B4608,0xC,0xAC1C1B54u}, {0xAC9C80,0x1F0,0x1D9393B8u}, {0xACA6C0,0x33,0x13214B78u},
        /* Module keys: link team, company, label; the helicopter handler's vtable and IsMoving. */
        {0x1317CC0,0x45,0xF1923037u}, {0xB172D0,0x12,0xCAC9B90Bu}, {0x19BA3FC,0x70,0x77971CDDu}, {0xCE1E60,0x20,0xF5D52B1Fu},
        /* The label's per-unit loop, which runs the two turret hooks. */
        {0xC02C20,0x100,0x1A5F390Du},
        /* The state engine's bridge and the UI's unit id in what it carries. */
        {0x19A2764,0x34,0xEDE427FAu}, {0xB6CD60,0x130,0xC979EF13u}, {0x131A680,0x77,0x31659298u}, {0xAF87F0,0x69,0x9A9D0B91u}, {0x1A12268,0x4,0xF6AFAB25u}
    };
    if (!images_match(guards,sizeof guards/sizeof guards[0]) || !keys_match() || !unit_data_match()) {
        log_s("dui: selection panel disabled (expected WarGame3.exe build 131544)\n");
        g_selection = 0; return;
    }
    if (!g_pi_size) install_panel_textures();
    if (g_unit_labels_ok) {
        handler_add(WH_LABEL_UNIT,WF_SELECTION,0,(void *)sl_sim_unit);
        handler_add(WH_LABEL_TICK,WF_SELECTION,0,(void *)sl_sim_label);
    } else log_s("dui: selection panel: no unit states\n");
    hook_slot_replace(SL_LEFT_VT+8,0x11D0A30,(void *)sl_left_draw,&orig_sl_left_draw);
    hook_slot_replace(SL_LEFT_VT+12,SL_LEFT_INPUT,(void *)sl_left_input,&orig_sl_left_input);
    hook_slot_replace(SL_HOLDER_VT+8,0x11F9E90,(void *)sl_holder_draw,&orig_sl_holder_draw);
    hook_slot_replace(SL_HOLDER_VT+12,0x10C5290,(void *)sl_holder_input,&orig_sl_holder_input);
    hook_replace(SL_TAB_KEY,b_key,7,(void *)sl_key_event,&orig_sl_key);
    if (g_battlefield_ok && unit_orders_match()) handler_add(WH_WORLD_TICK,WF_SELECTION,WORLD_TICK_UNITS,(void *)sl_order_tick);
    else log_s("dui: selection panel: no movement states\n");
    log_s("dui: selection panel on\n");
}

#endif
