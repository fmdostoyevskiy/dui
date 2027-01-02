/* Right-side HUD replacement, WarGame3.exe build 131544.
 * Keep the three native Draw routines' updates/layout, replace only their DrawChildren calls.
 * Render at the end of the in-game main container, even with no unit selected.
 * All pointers below belong to this UI callback; none crosses to the IA/LoS thread.
 * See tools/re/rail-notes.md for recovered layouts and fingerprint coverage. */
#ifndef WGMOD_RAIL_H
#define WGMOD_RAIL_H

#include "rail_layout.h"

#define RH_MAIN_VT    0x01A024D8u
#define RH_SCORE_VT   0x01A00D70u
#define RH_FLARE_VT   0x01A00514u
#define RH_SPEED_VT   0x01A02BC0u
#define RH_MINIMAP_VT 0x01A02AF8u
#define RH_ORDER_VT   0x019FFEECu
#define RH_CHILDREN ((fn_panel_draw)0x010C4B90)
typedef void (THISCALL *rh_input_fn)(void *, void *, u8 *);
typedef void (THISCALL *rh_marker_fn)(void *, void *, int);
typedef void (THISCALL *rh_speed_fn)(void *, void *, int, void *);
typedef void (THISCALL *rh_rect_fn)(void *, const float *);
#define RH_SET_RECT   ((rh_rect_fn)0x010C3D20)   /* SetRect(w, r): +0x14 = r, laid out, children re-laid out */
#define RH_INVALIDATE ((fn_void_int)0x010C11A0)  /* Invalidate(w, 0): lay w out again before its next draw */
#define RH_FLARE_STATE ((fn_void_int)0x011DE2A0) /* SetState(flare, 0..3 marker / 4 none) */
#define RH_RELEASE_FOCUS ((fn_void)0x010C1D00) /* Release(node): clear request, ask its owner to drop it */
static fn_panel_draw rh_main_draw = (fn_panel_draw)0x011FA310;
static rh_input_fn rh_main_input = (rh_input_fn)0x010D4F00;
static fn_dtor rh_main_dtor = (fn_dtor)0x011EBA30;
static rh_input_fn rh_score_input = (rh_input_fn)0x010C5290, rh_flare_input = (rh_input_fn)0x011D0D00,
                   rh_speed_input = (rh_input_fn)0x010D4F00;
static u8 *g_rh_root, *g_rh_score, *g_rh_flare, *g_rh_speed, *g_rh_minimap, *g_rh_orders;
static int g_rh_replacing, g_rh_visible, g_rh_open, g_rh_pressed, g_rh_hover, g_rh_custom_placing, g_rh_timer_view;
static int g_rh_los_open;   /* the LoS tool was open on the last frame */
static u32 g_rh_tick, g_rh_drawn_events, g_rh_nodes;
static int g_rh_clock_ran;
static eq_queue g_rh_events;
static u32 g_rh_event_press;
static rh_model g_rh_model;
static rh_layout g_rh_layout;
static rh_roster g_rh_roster;   /* who has left; per main container, i.e. per match */

static int rh_widget(u8 *w, u32 vt, u32 size)
{ return readable(w,size) && *(u32 *)w == vt; }

/* Game clock. The base game rules object (TWargameTacticalGameRules and its four subclasses) is created at match
 * setup, 0xAAA26A, by the start-of-match stream reader 0xAAA0E0. That reader runs on the world itself ([201D318]:
 * 0xB5BE4A loads it into ecx for 0xAB3D40 -> 0xAAA0E0) and 0xAAA271 is the only store of a rules pointer into
 * world+0x3C (the world ctor and dtors zero it), so the rail reads it from there every frame instead of capturing
 * it. Its UI-visible state, read as is (no engine call) from the UI thread like the world's clock in events.h:
 *   +0x08 float seconds, counted down (timer mode 1) or up (mode 2) by the base tick 0xAB4BC0 on every sim tick
 *   +0x64 timer-mode object (the virtual getter at vtable+4 returns it); its +0x08 int is that mode
 *   +0x4C/+0x50 vector of 8-byte (minutes, seconds) pairs: [0] half time, [1] quarter time (see rh_clock_derive)
 * The tick 0xC1D240 consumes the same fields. The pointer is only trusted while its vtable is one of the five rules
 * classes. A campaign map (game types 3..5) builds TWargameStrategicGameRules (0xC0B370) instead, which has no
 * match clock. */
enum { RH_CLOCK_SHOWN, RH_CLOCK_OFF, RH_CLOCK_NO_WORLD, RH_CLOCK_NO_RULES, RH_CLOCK_CLASS, RH_CLOCK_NO_MODE,
       RH_CLOCK_VALUE };

/* Logs why the clock is hidden (or the raw reading once it shows) whenever that changes, so one match in the game
 * says which step failed. Each state is logged once per rules object (once per match). */
static void rh_clock_note(int why, u32 key, u32 a, u32 b, u32 c)
{
    static int last = -1;
    static u32 last_key;
    if (why == last && key == last_key) return;
    last = why; last_key = key;
    switch (why) {
    case RH_CLOCK_NO_WORLD: log_s("dui: game clock hidden: no world\n"); break;
    case RH_CLOCK_NO_RULES: log_hex("dui: game clock hidden: no rules object in world ",a); break;
    case RH_CLOCK_CLASS:    log_hex("dui: game clock hidden: rules class not a tactical one, vtable ",a); break;
    case RH_CLOCK_NO_MODE:  log_hex("dui: game clock hidden: unreadable timer-mode object in rules ",a); break;
    case RH_CLOCK_VALUE:
        log_hex("dui: game clock hidden: timer mode (1 down, 2 up) = ",a);
        log_hex("dui: game clock hidden: seconds = ",b);
        break;
    case RH_CLOCK_SHOWN:
        log_hex("dui: game clock mode (1 down, 2 up) = ",a);
        log_hex("dui: game clock seconds = ",b);
        log_hex("dui: game clock half-time seconds = ",c);
        break;
    }
}

static void rh_clock_read(rh_model *m)
{
    static const u32 vts[5] = {0x19AEF88,0x19AEFFC,0x19AF070,0x19AF0E4,0x19AF158};
    m->has_left = m->has_spent = 0;
    m->timer_view = g_rh_timer_view;
    if (!g_rail_timer) return;
    u8 *world = *(u8 **)0x201D318;
    if (!readable(world,0x40)) { rh_clock_note(RH_CLOCK_NO_WORLD,0,0,0,0); return; }
    u8 *r = *(u8 **)(world+0x3C);
    if (!readable(r,0x68)) { rh_clock_note(RH_CLOCK_NO_RULES,(u32)world,(u32)world,0,0); return; }
    int known = 0;
    for (int i = 0; i < 5; i++) known |= *(u32 *)r == vts[i];
    if (!known) { rh_clock_note(RH_CLOCK_CLASS,(u32)r,*(u32 *)r,0,0); return; }
    u8 *mode = *(u8 **)(r+0x64);
    if (!readable(mode,0xC)) { rh_clock_note(RH_CLOCK_NO_MODE,(u32)r,(u32)r,0,0); return; }
    int pairs = 0, ms[4] = {0,0,0,0};
    u8 *list = *(u8 **)(r+0x4C);
    u32 n = *(u32 *)(r+0x50) & 0x7FFFFFF;
    if (n > 16) n = 0;
    if (n > 2) n = 2;
    if (n && readable(list,n*8)) {
        pairs = (int)n;
        for (u32 i = 0; i < n*2; i++) ms[i] = *(int *)(list+i*4);
        if (ms[0] < 0 || ms[1] < 0 || ms[2] < 0 || ms[3] < 0 || ms[0] > 100000 || ms[2] > 100000) pairs = 0;
    }
    int timer_mode = *(int *)(mode+8);
    float seconds = rh_clock_floor(&g_rh_clock_ran,timer_mode,*(float *)(r+8));
    rh_clock_derive(m,timer_mode,seconds,pairs,ms);
    if (m->has_left || m->has_spent)
        rh_clock_note(RH_CLOCK_SHOWN,(u32)r,(u32)timer_mode,(u32)(int)seconds,pairs ? (u32)(ms[0]*60+ms[1]) : 0);
    else rh_clock_note(RH_CLOCK_VALUE,(u32)r,(u32)timer_mode,*(u32 *)(r+8),0);   /* raw float bits: NaN/inf show as such */
}

/* The LoS tool is open, so the rail shows and serves its buttons. */
static int rh_los_active(void) { return g_los_overlay && g_los_key_state && los_input_active(); }

/* The stock manager computes +A6 before creating/attaching its speed dropdown
 * (1206F9D..1206FC4, 120A3EA..120A412). Respect that capability AND the native
 * widget's visibility; a speed-table resource alone does not permit speed controls. */
static int rh_speed_available(void)
{
    if (!rh_widget(g_rh_speed,RH_SPEED_VT,0xC5) || !widget_shown(g_rh_speed)) return 0;
    u8 *manager = *(u8 **)(g_rh_speed+0xB4);
    return readable(manager,0xA7) && manager[0xA6] && *(u8 **)(manager+0x5C) == g_rh_speed;
}

static int rh_container(u8 *w)
{
    if (!readable(w,0x60) || !vt_ptr(*(void **)w)) return 0;
    u32 method = (*(u32 **)w)[10];
    return method == WB_VT_KIDS || method == 0x118D9C0 || method == 0x11E4910;
}

static void rh_find(u8 *w, int depth, int visible)
{
    if (++g_rh_nodes > 1024 || depth > 12 || !readable(w,0x60)) return;
    u32 vt = *(u32 *)w;
    visible = visible && widget_shown(w);
    if (visible) {
        if (vt == RH_SCORE_VT) g_rh_score = w;
        if (vt == RH_FLARE_VT) g_rh_flare = w;
        if (vt == RH_SPEED_VT) g_rh_speed = w;
        if (vt == RH_MINIMAP_VT) g_rh_minimap = w;
        if (vt == RH_ORDER_VT) g_rh_orders = w;
    }
    if (!rh_container(w)) return;
    u8 *end = w+0x54, *node = *(u8 **)(w+0x5C);
    for (u32 n = 0; node != end && n < 256 && readable(node,12); n++) {
        rh_find(node-8,depth+1,visible);
        node = *(u8 **)(node+8);
    }
}

static void rh_resolve(void *text, char *out, u32 cap)
{
    out[0] = 0;
    if (!readable(text,16)) return;
    u32 handle = 0;
    TextResolve(text,&handle);
    if (handle) { pm_wstr(handle,out,cap); StrRelease(&handle); }
}

/* A roster row's TTeam state (+0x13C), or -1. The chain, all read on this UI callback:
 *  - score+0xD0: the native id -> row map (count in the low 27 bits, +0xD4 a dense array of (id, row) pairs; filled by
 *    0x11E2020, read by the ping listener 0x11DD090, which is the score's interface at +0xB0);
 *  - 0x131B290(&id, [[score+0xB4]+0x2C]), cdecl: the player record the row was built from; +0x20 is the player index
 *    (0..19) that the ping code hands to 0x90FDC0;
 *  - the IA world [0x201D31C] keeps the teams (one per player) at +0x40, count +0x44; a team's +0x5C is its number
 *    (TTeam.InitWithTeamNumAndAllianceNum, 0xB7A7A0), the same index the disconnect listener matches (0xC18E1E).
 * States: 0xA playing (ctor 0xB76092), 3 surrendered / 7 left (TTeam.ApplySurrender 0xB785D0 -> 0xB7F1D0). */
#define RH_IA_WORLD    ((u8 *const *)0x0201D31Cu)
#define RH_TEAM_VT     0x019A5C04u
#define RH_SIP_TEAM_VT 0x01993D9Cu   /* the teams are created from Python, as the sip subclass */
typedef void *(*rh_record_fn)(const u32 *, void *);
#define RH_PLAYER_RECORD ((rh_record_fn)0x0131B290)
static int g_rh_team_seen[20];   /* last state logged per team number; -2 = none yet */

static int rh_team_state(u8 *score, const u8 *item, int *number)
{
    *number = -1;
    u32 n = *(u32 *)(score+0xD0) & 0x7FFFFFF;
    const u32 *pair = *(const u32 *const *)(score+0xD4);
    u8 *data = *(u8 **)(score+0xB4);
    if (!n || n > 64 || !readable(pair,n*8) || !readable(data,0x30)) return -1;
    void *ctx = *(void **)(data+0x2C);
    if (!readable(ctx,8)) return -1;
    u32 i = 0;
    while (i < n && pair[2*i+1] != (u32)item) i++;
    if (i == n) return -1;
    u32 id = pair[2*i];
    u8 *record = RH_PLAYER_RECORD(&id,ctx);
    if (!readable(record,0x24)) return -1;
    int index = *(int *)(record+0x20);
    u8 *world = *RH_IA_WORLD;
    if (index < 0 || index >= 20 || !readable(world,0x48)) return -1;
    u8 *const *team = *(u8 *const *const *)(world+0x40);
    u32 nt = *(u32 *)(world+0x44);
    if (nt > 64 || !readable(team,nt*4)) return -1;
    for (u32 k = 0; k < nt; k++) {
        u8 *t = team[k];
        if (!readable(t,0x140)) continue;
        u32 vt = *(u32 *)t;
        if ((vt == RH_TEAM_VT || vt == RH_SIP_TEAM_VT) && *(int *)(t+0x5C) == index) {
            *number = index;
            return *(int *)(t+0x13C);
        }
    }
    return -1;
}

/* One line whenever a team's state changes, and once per match for a row that cannot be linked: for testing. */
static int g_rh_team_unlinked;
static void rh_team_log(const rh_player *p, int number)
{
    if (number < 0 ? g_rh_team_unlinked : g_rh_team_seen[number] == p->state) return;
    sbuf b = SBUF(160);
    sb_s(&b,"dui: roster: "); sb_s(&b,p->name[0] ? p->name : "?");
    if (number < 0) { g_rh_team_unlinked = 1; sb_s(&b," not linked to a team, using its ping\n"); log_s(b.b); return; }
    g_rh_team_seen[number] = p->state;
    sb_s(&b,", team "); sb_i(&b,number);
    sb_s(&b,p->state == RH_TEAM_PLAYING ? " playing" : p->state == RH_TEAM_SURRENDERED ? " surrendered" :
            p->state == RH_TEAM_LEFT ? " left" : " state ");
    if (p->state != RH_TEAM_PLAYING && p->state != RH_TEAM_SURRENDERED && p->state != RH_TEAM_LEFT) sb_i(&b,p->state);
    sb_log(&b);
}

/* Values the native score panel just refreshed, including its own score/target bar.
 * Resolve the native gain text instead of interpreting game-mode-specific simulation fields. */
static int rh_collect(rh_model *m)
{
    memset(m,0,sizeof *m);
    m->marker = m->own = -1;
    if (!rh_widget(g_rh_score,RH_SCORE_VT,0xF8)) return 0;
    u8 *visual = *(u8 **)(g_rh_score+0xC0);
    if (!rh_widget(visual,0x1A00DCC,0xEC)) return 0;
    u8 **teams = *(u8 ***)(visual+0xDC);
    u32 nt = *(u32 *)(visual+0xE0);
    if (nt > 2 || !readable(teams,nt*4)) return 0;
    u8 *local = events_local();
    int local_number = readable(local,0x60) ? *(int *)(local+0x5C) : -1, own = -1, sides = 0;
    for (u32 t = 0; t < nt; t++) {
        u8 *team = teams[t];
        if (!rh_widget(team,0x19FC3B0,0xE0)) continue;
        m->score[t] = *(int *)(team+0xD4);
        sides++;
        u8 *title = *(u8 **)(team+0xB8);
        if (rh_widget(title,0x19FC2E0,0x764)) {
            u8 *bar = *(u8 **)(title+0x454);
            if (readable(bar,0x84)) m->target[t] = *(int *)(bar+0x80);
            if (title[0x763]) { rh_resolve(title+0x460,m->gain[t],sizeof m->gain[t]); rh_gain_number(m->gain[t]); }
        }
        u8 *list = *(u8 **)(team+0xC0);
        if (!rh_widget(list,0x19FC364,0xCC)) continue;
        u8 **items = *(u8 ***)(list+0xC4);
        u32 n = *(u32 *)(list+0xC8);
        if (n > RH_PLAYERS || !readable(items,n*4)) continue;
        for (u32 i = 0; i < n; i++) {
            u8 *item = items[i];
            if (!rh_widget(item,0x19FC294,0xF4) || !widget_shown(item)) continue;
            rh_player *p = &m->player[t][m->count[t]++];
            rh_resolve(item+0xDC,p->name,sizeof p->name);
            p->score = *(int *)(item+0xEC); p->ping = *(int *)(item+0xF0);
            int number;
            p->state = rh_team_state(g_rh_score,item,&number);
            if (number >= 0 && number == local_number) own = (int)t;
            ar_team_name_put(number,p->name);
            rh_team_log(p,number);
        }
    }
    if (sides == 2) m->own = own;
    if (m->own >= 0) g_in_side = m->own;
    float margin = sides == 2 ? events_win_margin() : 0;
    if (margin) {
        /* team 0's standing */
        int state = ep_score_open(m->score,m->target) ? ep_score_state(m->score[0],m->score[1],margin) : EP_DRAW;
        m->dim[0] = state != EP_AHEAD; m->dim[1] = state != EP_BEHIND;
    }
    rh_roster_update(&g_rh_roster,m,GetTickCount());
    m->open = g_rh_open;
    rh_clock_read(m);
    m->events_enabled = g_events_active;
    m->events = &g_rh_events;
    m->los = rh_los_active();
    m->controls = los_controls_state() & LOS_CONTROL_TOGGLES;
    if (rh_widget(g_rh_flare,RH_FLARE_VT,0xE5)) {
        m->markers = 1;
        int marker = *(int *)(g_rh_flare+0xDC);
        if (marker >= 0 && marker < 4) m->marker = marker;
    }
    if (rh_speed_available()) {
        u8 *resource = *(u8 **)(g_rh_speed+0xB4);
        u8 *sub = readable(resource,0x18) ? *(u8 **)(resource+0x14) : 0;
        u8 *table = readable(sub,0x40) ? *(u8 **)(sub+0x3C) : 0;
        u32 n = readable(table,0x20) ? *(u32 *)(table+0x1C) : 0;
        if (n && n <= 6) { m->speeds = (int)n; m->speed = *(int *)(g_rh_speed+0xC0); }
    }
    return 1;
}

/* The custom-message editor (flare+0xD8, class vtable 0x19FB090) stays native: focus, typing, submit/cancel and
 * the network order. Its visible flag is never cleared; the flare instead attaches it to its button strip only
 * while the MSG button is checked (rebuild 0x11D8970, 0x11D8E02..0x11D8E15) and drops it otherwise. So it is shown
 * only when it is attached under the flare, the flare is in custom-message state 3 and no marker placement is
 * running (flare+0xE0 -> +0xC, which Enter starts with the typed text). */
static int rh_placing(void)
{
    u8 *p = *(u8 **)(g_rh_flare+0xE0);
    return readable(p,0xD) && p[0xC];
}

static int rh_attached(const u8 *w, const u8 *root)
{
    for (int depth = 0; depth < 12 && readable(w,0x28); depth++) {
        const u8 *node = *(const u8 *const *)(w+8);   /* parent's child-list sentinel, parent+0x54 */
        if (!node) return 0;
        w = node-0x54;
        if (w == root) return 1;
    }
    return 0;
}

static u8 *rh_editor(void)
{
    if (!rh_widget(g_rh_flare,RH_FLARE_VT,0xE5)) return 0;
    if (*(int *)(g_rh_flare+0xDC) != 3 || rh_placing()) return 0;
    u8 *w = *(u8 **)(g_rh_flare+0xD8);
    return readable(w,0x60) && widget_shown(w) && rh_attached(w,g_rh_flare) ? w : 0;
}

/* SetState and detaching the editor do not release its focus node. A hidden editor can therefore consume every
 * key even in state 4 (player trace, +128.063s). Use the native release path: it clears the pending focus request
 * as well as the owner's child and descendant focus links. Never edit those links or reset global UI focus. */
static void rh_editor_unfocus(void)
{
    if (rh_editor()) return;
    if (!rh_widget(g_rh_flare,RH_FLARE_VT,0xE5)) return;
    u8 *w = *(u8 **)(g_rh_flare+0xD8);
    if (!readable(w,0xC0) || *(u32 *)(w+0xB0) != 0x19FB0DCu) return;
    if (*(u32 *)(w+0xB4) || (w[0xBC]&1)) RH_RELEASE_FOCUS(w+0xB0);
}

/* Leaves marker / custom-message mode. SetState alone leaves the flare laid out, so its rebuild (which detaches
 * the editor) would wait for something else to invalidate it; the native listener invalidates too (0x11DCE86). */
static void rh_flare_none(void)
{
    RH_FLARE_STATE(g_rh_flare,4);
    RH_INVALIDATE(g_rh_flare,0);
    rh_editor_unfocus();
}

static void THISCALL rh_score_children(void *w, void *ctx)
{ if (!g_rh_replacing) RH_CHILDREN(w,ctx); }

static void rh_reset(void)
{
    wb_controls_clear();
    events_reset();
    g_rh_event_press = 0;
    g_rh_visible = g_rh_replacing = g_rh_open = g_rh_pressed = g_rh_hover = g_rh_custom_placing = 0;
    g_rh_los_open = 0;
    g_rh_clock_ran = 0;
    g_in_side = -1;
    for (int i = 0; i < 20; i++) ar_team_name_put(i,"");   /* artillery tags: not the last match's players */
    g_rh_timer_view = 0;   /* a new match starts on the countdown */
    memset(&g_rh_roster,0,sizeof g_rh_roster);
    for (int i = 0; i < 20; i++) g_rh_team_seen[i] = -2;
    g_rh_team_unlinked = 0;
    g_rh_root = g_rh_score = g_rh_flare = g_rh_speed = g_rh_minimap = g_rh_orders = 0;
    los_controls_end();   /* keeps the choice */
}

static void view_follow_minimap(u8 *w); /* minimap.h */

/* What one frame's steps hand each other, around the native draw between them. In memory, as a guarded step can be
 * left from the middle. done: the rail is drawn. edit: the message editor to draw over it, moved to `to` first if move. */
static struct { void *drawer; const float *screen; float top, bottom, scale; rh_layout previous;
                u8 *edit; float to[4]; int move, done; } g_rh_frame;

/* Before the native draw: find the widgets and decide whether the rail replaces them this frame. */
static void rh_draw_before(void *root, void *ctx)
{
    if (g_rh_root != root) { rh_reset(); g_rh_root = root; }
    camera_follow();
    g_rh_visible = 0; g_rh_nodes = 0;
    g_rh_score = g_rh_flare = g_rh_speed = g_rh_minimap = g_rh_orders = 0;
    rh_find(root,0,1);
    /* Without the compass hook the rail is the minimap's only reader; with it this repeats the same value. */
    if (g_rh_minimap) view_follow_minimap(g_rh_minimap);
    u8 *visual = rh_widget(g_rh_score,RH_SCORE_VT,0xC4) ? *(u8 **)(g_rh_score+0xC0) : 0;
    float s;
    g_rh_frame.drawer = pd_drawer(rh_widget(visual,0x1A00DCC,0xB4) ? *(u8 **)(visual+0xB0) : 0,&s,0);
    const float *screen = (const float *)((u8 *)root+0x14);
    view_set_screen(screen[2]-screen[0],screen[3]-screen[1]);
    float top = g_rh_minimap ? ((float *)(g_rh_minimap+0x14))[3]+6*s
                            : g_rh_score ? ((float *)(g_rh_score+0x14))[1] : 0;
    float bottom = g_rh_orders ? ((float *)(g_rh_orders+0x14))[1]-6*s : screen[3]-190*s;
    float rs = s * (g_panel_scale / 100.0f);   /* same [panel] scale multiplier as the selected-unit panel */
    if (g_events_active) { events_update_view(); events_snapshot(&g_rh_events); }
    static rh_model preliminary;   /* over a page: not for the stack */
    g_rh_frame.previous = g_rh_layout;
    g_rh_frame.screen = screen; g_rh_frame.top = top; g_rh_frame.bottom = bottom; g_rh_frame.scale = rs;
    g_rh_replacing = ctx && s > 0 && s <= 8 && rh_collect(&preliminary) &&
        rh_arrange(&g_rh_layout,screen[2],top,bottom,rs,&preliminary);
}

/* After it: the rail itself. */
static void rh_draw_after(void *ctx)
{
    /* Native score Draw refreshed the data. No selected-unit panel is required. */
    int collected = rh_collect(&g_rh_model);
    if (collected) events_score(g_rh_model.own,g_rh_model.score,g_rh_model.target);
    if (collected) {
        /* Leave marker placement (and its focused editor) when entering the LoS tool. Only then: the marker hotkeys
         * keep working while the tool stays open. */
        int entered = g_rh_model.los && !g_rh_los_open;
        g_rh_los_open = g_rh_model.los;
        if (entered && g_rh_model.marker >= 0) { rh_flare_none(); rh_collect(&g_rh_model); }
    }
    /* A custom message is typed, Enter starts placing it, and the placement ends when it is put down (or
     * cancelled). The flare then stays in state 3 with the MSG button checked, which would bring the editor back;
     * leave custom-message mode instead, so the editor goes away with the placed message. */
    if (collected && g_rh_model.marker == 3) {
        int placing = rh_placing();
        if (g_rh_custom_placing && !placing) { rh_flare_none(); rh_collect(&g_rh_model); }
        g_rh_custom_placing = placing;
    } else g_rh_custom_placing = 0;
    /* Native state changes and focus regain can occur without a rail action. Only an editor the rail actually
     * displays may keep/request focus; placement remains active and a visible MSG field keeps normal typing. */
    rh_editor_unfocus();
    rh_layout next;
    if (!collected || !rh_arrange(&next,g_rh_frame.screen[2],g_rh_frame.top,g_rh_frame.bottom,g_rh_frame.scale,
                                  &g_rh_model)) return;
    if (!rh_same_controls(&next,&g_rh_frame.previous)) g_rh_pressed = g_rh_hover = 0;
    g_rh_layout = next;
    pf_load_once();
    pdraw d = {g_rh_frame.drawer,ctx,g_rh_layout.s,0,0};
    g_pb_n = 0;
    rh_draw(&d,&g_rh_layout,&g_rh_model,g_rh_hover);
    if (pd_submit(&d,"rail")) rh_draw(&d,&g_rh_layout,&g_rh_model,g_rh_hover);
    u8 *edit = rh_editor();
    if (edit) {
        /* Left of MSG (FA while LoS is open), top-aligned with it. SetRect re-lays out the editor's children
         * (frame, clipped text field, caret) from the new rectangle; moving their rectangles by hand left the text
         * where the native layout had put it. Only when it moved, so the children aren't laid out every frame. */
        const float *button = g_rh_layout.button[g_rh_layout.los ? RH_LOS0+3 : RH_MARK3];   /* the same place */
        const float *r = (const float *)(edit+0x14);
        float w = r[2]-r[0], h = r[3]-r[1];
        float to[4] = {snap(button[0]-4*d.s-w),snap(button[1]),0,0};
        to[2] = to[0]+w; to[3] = to[1]+h;
        memcpy(g_rh_frame.to,to,sizeof to);
        g_rh_frame.move = memcmp(to,r,sizeof to) != 0;
        g_rh_frame.edit = edit;
    }
    g_rh_visible = 1; g_rh_tick = GetTickCount(); g_rh_drawn_events = g_ui_events;
    g_rh_frame.done = 1;
}

/* The rail replaces the game's right HUD while it is up. Switched off, or a frame in which it faulted: the game's
 * own draw, and the click paths go back to the native widgets. The native draws run outside the guards: a crash in
 * them is not the rail's. */
static void THISCALL rh_draw_main(void *root, void *ctx)
{
    g_rh_replacing = g_rh_frame.done = 0; g_rh_frame.edit = 0;
    WG_GUARD(WF_RAIL) { rh_draw_before(root,ctx); }
    rh_main_draw(root,ctx);
    if (!g_rh_replacing) { g_rh_visible = g_rh_pressed = 0; return; }
    WG_GUARD(WF_RAIL) { rh_draw_after(ctx); }
    g_rh_replacing = 0;
    if (!g_rh_frame.done) {
        /* The native draw above skipped these. */
        g_rh_visible = g_rh_pressed = 0; g_pb_n = 0;
        RH_CHILDREN(g_rh_score,ctx);
        if (g_rh_flare) RH_CHILDREN(g_rh_flare,ctx);
        if (g_rh_speed) RH_CHILDREN(g_rh_speed,ctx);
        return;
    }
    if (g_rh_frame.edit) {
        if (g_rh_frame.move) RH_SET_RECT(g_rh_frame.edit,g_rh_frame.to);
        ((fn_panel_draw)(*(void ***)g_rh_frame.edit)[2])(g_rh_frame.edit,ctx);
    }
}

static void rh_action(int action)
{
    if (action == RH_MESH) {
        if (rh_los_active()) los_toggle_mesh();
        return;
    }
    if (action == RH_PLAYERS_TOGGLE) {
        g_rh_open = rh_cycle(g_rh_open,g_events_active);
        g_rh_event_press = 0; return;
    }
    if (action == RH_TIMER) {
        if (g_rh_model.has_left && g_rh_model.has_spent) g_rh_timer_view = !g_rh_timer_view;
        return;
    }
    if (action >= RH_LOS0 && action <= RH_LOS3) {
        if (rh_los_active()) los_control_toggle(1u<<(action-RH_LOS0));
        return;
    }
    if (action == RH_FASTER || action == RH_SLOWER) {
        if (!rh_speed_available()) return;
        int speed = *(int *)(g_rh_speed+0xC0)+(action == RH_FASTER ? 1 : -1);
        if (speed >= 0 && speed < g_rh_model.speeds)
            ((rh_speed_fn)0x1207850)(g_rh_speed+0xB0,0,speed,0);
        return;
    }
    if (action >= RH_MARK0 && action <= RH_MARK3 && rh_widget(g_rh_flare,RH_FLARE_VT,0xE5)) {
        int id = action-RH_MARK0;
        u8 *pairs = *(u8 **)(g_rh_flare+0xC4);
        u32 n = *(u32 *)(g_rh_flare+0xC0)&0x7FFFFFF;
        if (n > 4 || !readable(pairs,n*8)) return;
        for (u32 i = 0; i < n; i++) if (*(int *)(pairs+i*8) == id) {
            u8 *button = *(u8 **)(pairs+i*8+4);
            if (!readable(button,0xF9)) return;
            ButtonSetOn(button,!button[0xF8]);
            ((rh_marker_fn)0x11DCC70)(g_rh_flare+0xB0,button,id == 3 ? 4 : id);
            return;
        }
    }
}

static int g_rh_input_ok;   /* the root input hook is in: the bottom panel's weapon cells and hover depend on it */
/* The bottom panel's share of the root input. Guarded apart from the rail: the panel must keep it with the rail off. */
static void rh_input_panel(void *root, void *input, u8 *event)
{
    wb_controls_input(root,input,event);
    if (readable(event,0x40)) {
        /* for hover highlights; a modal window blocks them */
        g_ui_mouse[0] = *(float *)(event+0x20); g_ui_mouse[1] = *(float *)(event+0x24);
        g_ui_mouse_ok = !event[0x2C];
    }
}

static void rh_input_ours(void *root, u8 *event)
{
    if (g_rh_visible && root == g_rh_root && ui_fresh(g_rh_tick,g_rh_drawn_events) && readable(event,0x40)) {
        u32 owner = *(u32 *)(event+0x34);
        int blocked = event[0x2C] || ((event[0x33] || owner) && owner != 2);
        float x = *(float *)(event+0x20), y = *(float *)(event+0x24);
        int current_los = rh_los_active();
        int hit = current_los == g_rh_layout.los ? rh_hit(&g_rh_layout,x,y) : 0;
        int left = *(int *)(event+0x38);
        int row = rh_event_hit(&g_rh_layout,x,y);
        u32 revision = row >= 0 && (u32)row < g_rh_events.count ? g_rh_events.row[row].revision : 0;
        if (blocked) g_rh_event_press = 0;
        else if (left == 1) g_rh_event_press = revision;
        else if (left == 2) {
            if (revision && revision == g_rh_event_press) events_navigate(revision);
            g_rh_event_press = 0;
        }
        int action = rh_click(&g_rh_pressed,hit,left,blocked);
        g_rh_hover = blocked ? 0 : hit;
        if (action) rh_action(action);
        u8 *edit = rh_editor();
        int in_editor = edit && rh_contains((float *)(edit+0x14),x,y);
        /* The outermost hundredth scrolls the map (the camera's own margin), which a consumed move would stop. */
        if (x >= g_rh_layout.rect[2]*0.99f && !left && !*(int *)(event+0x28) && !(*(u32 *)(event+0x2C)&0xFFFF0000u) &&
            !event[0x30] && !*(int *)(event+0x3C)) return;
        if (!blocked && !in_editor && (rh_contains(g_rh_layout.rect,x,y) ||
            (g_rh_layout.open && rh_contains(g_rh_layout.players,x,y)))) {
            event[0x33] = 1; *(u32 *)(event+0x34) = 0;
            return;
        }
    } else { g_rh_pressed = g_rh_hover = 0; g_rh_event_press = 0; }
}

static void rh_follow_click(u8 *event)
{
    if (readable(event,0x40))
        los_follow_click(*(int *)(event+0x38),event[0x2C] ||
            ((event[0x33] || *(u32 *)(event+0x34)) && *(u32 *)(event+0x34) != 2));
}

static void THISCALL rh_input_main(void *root, void *input, u8 *event)
{
    /* Give native modal windows and the message editor first refusal. The old
     * score/speed/flare targets are suppressed below; consume our area before
     * returning to the outer battlefield input layer. */
    g_ui_events++;
    rh_main_input(root,input,event);
    WG_GUARD(WF_PANEL) { rh_input_panel(root,input,event); }
    WG_GUARD(WF_RAIL) { rh_input_ours(root,event); }
    /* Let native widgets, the panel and our rail act first: a press any of them
     * consumed is passed as over_ui, which LoS tracking ignores. */
    WG_GUARD(WF_LOS) { rh_follow_click(event); }
}

/* The invisible old widgets must not retain their old mouse targets. The native
 * flare hotkey listener is separate, and still operates normally. */
static void THISCALL rh_input_score(void *w, void *input, u8 *event)
{
    if (g_rh_visible && w == g_rh_score) return;
    rh_score_input(w,input,event);
}
static void THISCALL rh_input_speed(void *w, void *input, u8 *event)
{
    if (g_rh_visible && w == g_rh_speed) return;
    rh_speed_input(w,input,event);
}
static void THISCALL rh_input_flare(void *w, void *input, u8 *event)
{
    if (g_rh_visible && w == g_rh_flare) {
        u8 *edit = rh_editor();
        if (edit) ((rh_input_fn)(*(void ***)edit)[3])(edit,input,event);
        return;
    }
    rh_flare_input(w,input,event);
}
static void *THISCALL rh_destroy_main(void *root, int flags)
{
    WG_GUARD(WF_RAIL) { if (root == g_rh_root) rh_reset(); }
    return rh_main_dtor(root,flags);
}

static void install_rail(void)
{
    /* Root input also feeds panel hover and LoS tracking, even without a HUD redraw. */
    if (!g_rail_redraw && !WG_FEATURE_OFF(WF_RAIL)) log_s("dui: right HUD off in dui.ini\n");
    if (!g_rail_redraw && !g_panel_redraw && !g_los_overlay) return;
    /* Hash whole reader/input routines as well as the three call sites before any
     * patch. Shared rendering is guarded by install_panel_redraw's renderer checks. */
    static const wg_fingerprint guards[] = {
        /* generated from the shipped build; see tests/check-rail.py */
        {0x10C5290,0xC8,0x4DA4FCEDu},
        {0x1206F9D,0x2D,0x41147369u},
        {0x120A3EA,0x28,0xE8A380F1u},
        {0x10E4200,0x349,0xEE818A4Bu},
        {0x10DBA50,0x100,0x7B15CB30u},
        {0x11DE2A0,0x280,0x38DB2229u},
        {0x1A024D8,0x3C,0xBF54A69Eu},
        {0x1A00D70,0x3C,0x130BA9A3u},
        {0x1A00514,0x3C,0xA329ADAFu},
        {0x1A02BC0,0x3C,0x63153053u},
        {0x11FA310,0x1D,0x3F32F24Bu},
        {0x11E4820,0xEA,0xFACB1368u},
        {0x11E3860,0x9D,0x3A29F13Cu},
        {0x120FD20,0x34,0xC1B1BCE2u},
        {0x11E2020,0x9A3,0xFDD10931u},
        {0x118ACD0,0x1D,0xBB95EBCBu},
        {0x118BF20,0x1F,0xC0DF566Fu},
        {0x118BF40,0x3B5,0x025E5BDFu},
        {0x118BD20,0x26,0x29F475EDu},
        {0x118BD50,0xC7,0xD8909C47u},
        {0x118BE40,0xD2,0xDF9087B2u},
        {0x118BAF0,0x155,0x9D9E39A4u},
        {0x10E7370,0x2B,0x46032A9Bu},
        {0x117E8E0,0x2F,0x07C81547u},
        {0x11DCC70,0x237,0x37C9F336u},
        {0x1207850,0x36,0x6E35E796u},
        {0x11E4BC0,0x70,0x57AA3C40u},
        {0x11D46D0,0x2E6,0x31C05BC1u},
        {0x11D2710,0x10,0x354BBCEBu},
        {0x12106D0,0x1C0,0x30782E3Cu},
        {0x118C960,0x24,0x9C827246u},
        {0x117CDD0,0x20,0x9F621330u},
        {0x73D470,0x20,0xDCF4C3BFu},
        {0x504300,0x20,0x2D3E9122u},
        {0x10C4B90,0x100,0x51AB6AA0u},
        {0x10D7860,0x500,0x6CD3E98Fu},
        {0x10E2F90,0x40,0xE45AAE27u},
        {0x10E3370,0x40,0x59C96E6Du},
        {0x96DDF0,0x20,0x127275CAu},
        {0x10D4F00,0x60,0x4A2E6DA0u},
        {0x11D0D00,0x44,0xAF60C026u},
        {0x11EBA30,0x20,0xBD7E4EA6u},
        {0x10E5B40,0x2C0,0x56558627u},
        {0x10C3D20,0x32,0x544093D1u},
        {0x10C11A0,0x58,0x80D3281Au},
        /* Editor focus node, native release and the focus-chain cleanup it dispatches through. */
        {0x116DF45,0x1C,0x9C0A2D91u},
        {0x19FB0DC,0x24,0xFC6E4B11u},
        {0x10C1D00,0x28,0x9DA3C26Fu},
        {0x10C3C40,0x92,0x5221A041u},
        {0x10C19D0,0x25,0xFAF6D0B1u},
        {0x1176970,0x1E,0xA304CC23u},
        {0x10C3700,0x17,0x38E0FC38u},
        {0x10C54B0,0x5,0xBF2DE8D4u},
        {0x11D8DFF,0x1B,0xE8EEA83Eu},
        {0x11E3863,0x17,0xC33194FBu},
        {0xC15FC0,0x40,0x5F489BB3u},
        {0xAAA249,0x28,0x8AFCFFC6u},
        {0xC1D240,0x214,0xE5A6026Fu},
        {0xAB4BC0,0x3B,0xD0C58D9Bu},
        {0xC13100,0xBC,0x233F710Bu},
        /* Roster player state: id -> row map and player record (ping listener, record lookup, index -> slot),
         * team number setter, surrender/left states, team ctor and vtables, disconnect listener's team match. */
        {0x131B290,0x44,0xCB4FCF8Cu},
        {0x131B2E0,0x65,0xF351C128u},
        {0x131B350,0x60,0x776BA7F4u},
        {0x512150,0x6,0x3D9B2457u},
        {0x11DD090,0x177,0xD72F4585u},
        {0x90FDC0,0x1D,0xF554FEFBu},
        {0xB7A7A0,0xA,0xF2300CA2u},
        {0xB785D0,0x30,0x8ACCFA65u},
        {0xB7F1D0,0x3B,0xAD75BEDFu},
        {0xB75F87,0x1F,0x4F9CA653u},
        {0xB76092,0xA,0x9A8DEFDEu},
        {0xC18E02,0x47,0x6D9AC1D0u},
        {0x19A5C04,0x10,0x1271B279u},
        {0x1993D9C,0x10,0xB934D086u},
        {0x1A00DBC,0xC,0x33209152u},
    };
    if (!images_match(guards,sizeof guards/sizeof guards[0])) {
        log_s("dui: right HUD disabled (build/layout fingerprint mismatch)\n"); return;
    }
    hook_slot(RH_MAIN_VT+12,0x10D4F00,(void *)rh_input_main,&rh_main_input);
    g_rh_input_ok = 1;
    if (!g_rail_redraw) { log_s("dui: root input enabled for panel hover / LOS tracking\n"); return; }
    install_events();
    hook_slot(RH_MAIN_VT+8,0x11FA310,(void *)rh_draw_main,&rh_main_draw);
    hook_slot(RH_MAIN_VT,0x11EBA30,(void *)rh_destroy_main,&rh_main_dtor);
    hook_slot_replace(RH_SCORE_VT+12,0x10C5290,(void *)rh_input_score,&rh_score_input);
    hook_slot_replace(RH_FLARE_VT+12,0x11D0D00,(void *)rh_input_flare,&rh_flare_input);
    hook_slot_replace(RH_SPEED_VT+12,0x10D4F00,(void *)rh_input_speed,&rh_speed_input);
    static const u32 calls[] = {0x11E48F1,0x11E38F4,0x120FD4B};
    for (u32 i = 0; i < 3; i++) patch_call(calls[i],(void *)rh_score_children);
    log_s("dui: right HUD enabled (icon rail, game clock, collapsible roster, LoS controls)\n");
}

#endif
