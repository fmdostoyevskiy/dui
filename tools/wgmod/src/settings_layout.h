/* The mod's page in the game's options menu: its rows, layout, drawing and hit testing. Pure, so the host test
 * (tests/settings.c) renders the code the game runs; settings.h finds the native page and saves the changes.
 *
 * Two sorts of rows. ST_LIVE: the setting is read again on every use, so a click writes the live variable and shows at
 * once. ST_RESTART: hooks are installed by it, or not, when the game starts; the running variable is left alone, the
 * click goes to g_st_want and dui.ini, and the row says AFTER RESTART while the two differ. A value outside a row's
 * steps (typed into dui.ini) is shown as it is; the next click moves to the nearest step on that side. Numbers also have a
 * slider over their steps; what it is dragged to counts when it is let go. A colour has a field of colours to click (colors.h),
 * which works as a slider over its cells, the colour itself beside it, and RESET.
 *
 * The page keeps a readable size ([panel] menu_scale) and scrolls by whole rows when a sub-tab does not fit.
 * Requires panel.h, rail_layout.h (rh_click), and config.h's and events.h's variables. */
#ifndef WGMOD_SETTINGS_LAYOUT_H
#define WGMOD_SETTINGS_LAYOUT_H

enum { ST_TOGGLE, ST_PERCENT, ST_METRES, ST_NUMBER, ST_THOUSANDTHS, ST_CHOICE, ST_COLOR };
enum { ST_LIVE, ST_RESTART };
enum { ST_HUD, ST_LABELS, ST_FIELD, ST_EVENTS, ST_COLORS, ST_SUBS };
static const char *const g_st_subs[ST_SUBS] = {"HUD","LABELS","BATTLEFIELD","EVENTS","COLORS"};

typedef struct {
    int sub;                      /* the sub-tab it is on */
    const char *group;            /* a heading above this row, or 0 */
    const char *section, *key;    /* in dui.ini */
    const char *label, *hint;
    int kind, when;
    u32 *value;                   /* what runs now */
    const int *needs;             /* the feature it belongs to, itself a row: this one is greyed while that is off */
    const char *zero;             /* shown for 0, or 0 */
    const char *unit;             /* ST_THOUSANDTHS: the unit the thousandths are of */
    const char *const *names, *const *ini;   /* ST_CHOICE: shown, and written to dui.ini */
    u32 lo, hi, step;             /* evenly spaced steps, or */
    u32 list[8], listed;          /* the steps themselves, ascending */
} st_row;

#define ST_TINT(sub,group,section,key,label,hint,which,needs) \
    {sub,group,section,key,label,hint,ST_COLOR,ST_LIVE,&g_co[which],needs,0,0,0,0,0,0,1,{0},0}

/* Two settings that are text in dui.ini, as numbers (st_remember). */
static u32 g_st_font, g_st_objectives;
static char g_st_font_file[64] = "BOMBARD_.ttf";
static const char *const g_st_font_names[] = {"BUILT-IN","BOMBARDIER"}, *const g_st_font_ini[] = {"",g_st_font_file};
static const char *const g_st_objective_names[] = {"BY SIDE","BLUE","RED"}, *const g_st_objective_ini[] = {"0","blue","red"};

/* tests/check-settings.py reads these lines: one macro per row, the arguments in this order. */
#define ST_SWITCH(sub,group,section,key,label,hint,when,var,needs) \
    {sub,group,section,key,label,hint,ST_TOGGLE,when,(u32 *)&var,needs,0,0,0,0,0,1,1,{0},0}
#define ST_STEPS(sub,group,section,key,label,hint,kind,var,needs,zero,unit,lo,hi,step) \
    {sub,group,section,key,label,hint,kind,ST_LIVE,&var,needs,zero,unit,0,0,lo,hi,step,{0},0}
#define ST_LIST(sub,group,section,key,label,hint,kind,var,needs,zero,unit,count,...) \
    {sub,group,section,key,label,hint,kind,ST_LIVE,&var,needs,zero,unit,0,0,0,0,0,{__VA_ARGS__},count}
#define ST_PICK(sub,group,section,key,label,hint,var,names,ini,last) \
    {sub,group,section,key,label,hint,ST_CHOICE,ST_RESTART,&var,0,0,0,names,ini,0,last,1,{0},0}

static const st_row g_st_rows[] = {
    ST_SWITCH(ST_HUD,"PANELS","panel","redraw","Unit panel","Weapon ammo, unit tiles and firing details. Off: the game's panel.",ST_RESTART,g_panel_redraw,0),
    ST_SWITCH(ST_HUD,0,"panel","fire_detail","Always show firing details","Off: only while the weapon is engaged.",ST_LIVE,g_panel_detail_always,&g_panel_redraw),
    ST_SWITCH(ST_HUD,0,"selection","enabled","Unit, group and airport tabs","The selection panel on the left. Off: the game's own.",ST_RESTART,g_selection,0),
    ST_SWITCH(ST_HUD,0,"rail","redraw","Right-side rail","Score, markers, players and event log. Off: the game's HUD.",ST_RESTART,g_rail_redraw,0),
    ST_SWITCH(ST_HUD,0,"rail","timer","Game clock on the rail","Click the clock to switch between time left and elapsed.",ST_LIVE,g_rail_timer,&g_rail_redraw),
    ST_STEPS(ST_HUD,0,"panel","scale","Panel and rail size","The unit panel and the right-side rail, on top of the game's HUD size.",ST_PERCENT,g_panel_scale,0,0,0,75,200,5),
    ST_STEPS(ST_HUD,0,"panel","menu_scale","Size of this menu","On top of the game's HUD size. The page scrolls: mouse wheel or the bar on the right.",ST_PERCENT,g_menu_scale,0,0,0,100,200,10),
    ST_PICK(ST_HUD,0,"panel","font","Font","Bombardier is the game's font. Its file is not included; without it the built-in font is used.",g_st_font,g_st_font_names,g_st_font_ini,1),
    ST_SWITCH(ST_HUD,"DETAILS","minimap","compass","Compass on the minimap","N, E, S and W on the minimap's rim.",ST_RESTART,g_minimap_compass,0),
    ST_SWITCH(ST_HUD,0,"income","decimals","Points and income to a tenth","Shared zone income shows your exact share.",ST_RESTART,g_income_decimals,0),
    ST_SWITCH(ST_HUD,0,"airport","countdown","Seconds until a plane is ready","Off: the game's refit bar.",ST_RESTART,g_countdown,0),
    ST_SWITCH(ST_HUD,0,"weapons","instant_icons","Weapon icons react at once","When ordering weapons off. The weapons still switch off at the usual time.",ST_RESTART,g_weapon_icons,0),
    ST_PICK(ST_HUD,0,"objectives","names","Objective names","Blue: ALPHA, BRAVO... Red: ANNA, BORIS... By side: as the game picks them.",g_st_objectives,g_st_objective_names,g_st_objective_ini,2),

    ST_SWITCH(ST_LABELS,"UNIT LABELS","labels","redesign","Redesigned labels","Off: the game's labels, and nothing below applies.",ST_RESTART,g_label_redesign,0),
    ST_SWITCH(ST_LABELS,0,"labels","tiles","Status tiles","Small ammo, repair, fuel and supply tiles. Off: the game's squares.",ST_RESTART,g_label_tiles,&g_label_redesign),
    ST_SWITCH(ST_LABELS,0,"labels","lock_tile","Lock-on tile","Fills while aiming, white when locked. Off: the game's crosshair.",ST_RESTART,g_label_lock_tile,&g_label_redesign),
    ST_SWITCH(ST_LABELS,0,"labels","crit_line","Critical hits in one line","Short words with the seconds left. Off: the game's list.",ST_RESTART,g_label_crit_line,&g_label_redesign),
    ST_SWITCH(ST_LABELS,0,"labels","stun_stripes","Stun stripes","Stripes that count down a stun. Off: the STUNNED text.",ST_RESTART,g_label_stun_stripes,&g_label_crit_line),
    ST_SWITCH(ST_LABELS,0,"labels","morale_ring","Morale-coloured edge","Off: the game's panic square comes back.",ST_LIVE,g_label_morale_ring,&g_label_redesign),

    ST_SWITCH(ST_FIELD,"LINE OF SIGHT","los","enabled","Line of sight tool","Hold left Alt. Orders, artillery and the unit list's movement icons need it.",ST_RESTART,g_los_overlay,0),
    ST_SWITCH(ST_FIELD,0,"los","alt_double_tap","Double-tap left Alt keeps it open","Double-tap again to close it.",ST_LIVE,g_los_alt_double_tap,&g_los_overlay),
    ST_STEPS(ST_FIELD,0,"los","opacity","Shading strength","Hidden ground only; rings and outlines stay as they are.",ST_PERCENT,g_los_overlay_opacity,&g_los_overlay,0,0,10,100,10),
    ST_LIST(ST_FIELD,0,"los","grid_m","Grid spacing","The grid over hidden ground.",ST_METRES,g_los_overlay_grid_metres,&g_los_overlay,"OFF",0,7,0,50,100,200,250,500,1000),
    ST_LIST(ST_FIELD,0,"los","cells","Terrain detail","Lower values update faster, with coarser edges.",ST_NUMBER,g_los_overlay_cells,&g_los_overlay,0,0,6,64,128,192,256,384,512),
    ST_STEPS(ST_FIELD,0,"los","budget_us","Time per frame","More makes it follow faster and may lower the frame rate.",ST_THOUSANDTHS,g_los_overlay_budget,&g_los_overlay,0," ms",1000,10000,1000),
    ST_SWITCH(ST_FIELD,"ORDERS AND ARTILLERY","orders","enabled","Unit orders","The current order's route, then the queued ones.",ST_RESTART,g_orders,&g_los_overlay),
    ST_SWITCH(ST_FIELD,0,"orders","always","Always show orders","All your units. Off: selected ones, fading out once deselected.",ST_LIVE,g_orders_always,&g_orders),
    ST_STEPS(ST_FIELD,0,"orders","always_opacity","Strength when not selected","Lower values make the orders of units that are not selected fainter.",ST_PERCENT,g_orders_always_opacity,&g_orders_always,0,0,20,100,10),
    ST_SWITCH(ST_FIELD,0,"orders","incoming","Bought units on their way","A dashed arrow, blue or red as your side, from where they will enter to where you sent them.",ST_LIVE,g_orders_incoming,&g_orders),
    ST_SWITCH(ST_FIELD,0,"artillery","enabled","Artillery markers","Your own and allied salvos: aim, rounds in the air, rounds landed.",ST_RESTART,g_artillery,&g_los_overlay),
    ST_STEPS(ST_FIELD,0,"artillery","text_size","Artillery text size","The text under the rings, near and far.",ST_PERCENT,g_salvo_text_size,&g_artillery,0,0,50,300,10),
    ST_STEPS(ST_FIELD,0,"artillery","text_scaling","Artillery text grows with distance","100%: stays readable when you zoom out. 0%: shrinks with the ground.",ST_PERCENT,g_salvo_text_scaling,&g_artillery,"0%",0,0,100,10),

    ST_SWITCH(ST_EVENTS,"EVENT LOG","events","enabled","Event log","On the rail; replaces the game's alert sounds. Off: the game's notifications.",ST_RESTART,g_events_enabled,&g_rail_redraw),
    ST_LIST(ST_EVENTS,0,"events","merge_ms","Merge repeated events within","Game time. Off: every event gets its own row.",ST_THOUSANDTHS,g_events_merge_ms,&g_events_enabled,"OFF"," s",8,0,5000,10000,15000,20000,30000,45000,60000),
    ST_LIST(ST_EVENTS,0,"events","sound_cooldown_ms","Pause between alert sounds","Beacons always sound.",ST_THOUSANDTHS,g_events_sound_ms,&g_events_enabled,"NONE"," s",8,0,500,1000,1500,2000,3000,5000,10000),
    ST_SWITCH(ST_EVENTS,"HITS","events","offscreen_only","Only units off screen","Damage, suppression and losses. Off: units anywhere.",ST_LIVE,g_events_offscreen,&g_events_enabled),
    ST_LIST(ST_EVENTS,0,"events","damage_threshold","Damage worth a row","Hits on one unit add up over the time below.",ST_NUMBER,g_events_damage_min,&g_events_enabled,"ANY",0,8,0,1,2,3,4,5,7,10),
    ST_LIST(ST_EVENTS,0,"events","suppression_threshold","Suppression worth a row","Hits on one unit add up over the time below.",ST_NUMBER,g_events_suppression_min,&g_events_enabled,"ANY",0,8,0,50,100,200,300,400,500,1000),
    ST_LIST(ST_EVENTS,0,"events","threshold_window_ms","Hits add up over","Game time.",ST_THOUSANDTHS,g_events_hit_ms,&g_events_enabled,0," s",8,1000,2000,4000,6000,8000,10000,20000,60000),
    ST_SWITCH(ST_EVENTS,"MATCH","events","match_start","End of deployment","A row when the match starts.",ST_LIVE,g_events_match_start,&g_events_enabled),
    ST_SWITCH(ST_EVENTS,0,"events","match_end","End of the match","A row with the result.",ST_LIVE,g_events_match_end,&g_events_enabled),
    ST_SWITCH(ST_EVENTS,0,"events","score_margin","A team starts or stops winning","After two minutes that way, once a team has 25% of the points.",ST_LIVE,g_events_score_margin,&g_events_enabled),

    ST_SWITCH(ST_COLORS,0,"los","true_colours","True colours on the ground","The colours below as they were given. Off: much paler.",ST_LIVE,g_los_true_colours,&g_los_overlay),
    ST_TINT(ST_COLORS,"ORDERS","colors","move","Move","A move, by the shortest way.",CO_MOVE,&g_orders),
    ST_TINT(ST_COLORS,0,"colors","fast_move","Fast move","A move by road.",CO_FAST,&g_orders),
    ST_TINT(ST_COLORS,0,"colors","reverse","Reverse","Driving backwards.",CO_REVERSE,&g_orders),
    ST_TINT(ST_COLORS,0,"colors","attack_move","Attack-move","Moving, and stopping to fire.",CO_HUNT,&g_orders),
    ST_TINT(ST_COLORS,0,"colors","attack","Attack","The line to the target of an attack order.",CO_ATTACK,&g_orders),
    ST_TINT(ST_COLORS,0,"colors","unload","Unload","Where passengers get out.",CO_UNLOAD,&g_orders),
    ST_TINT(ST_COLORS,0,"colors","load","Load","On the way into a transport.",CO_LOAD,&g_orders),
    ST_TINT(ST_COLORS,0,"colors","altitude","Land, climb and descend","The circle around the helicopter.",CO_ALTITUDE,&g_orders),
    ST_TINT(ST_COLORS,0,"colors","evacuate","Evacuate","The circle where a plane is sent home.",CO_EVACUATE,&g_orders),
    ST_TINT(ST_COLORS,0,"colors","supply","Supply","On the way to resupply.",CO_SUPPLY,&g_orders),
    ST_TINT(ST_COLORS,0,"colors","other","Any other order","Orders without a colour of their own.",CO_OTHER,&g_orders),
    ST_TINT(ST_COLORS,"BOUGHT UNITS","colors","bought_blue","Bought units, left side","When your team is on the left of the score.",CO_BOUGHT_BLUE,&g_orders_incoming),
    ST_TINT(ST_COLORS,0,"colors","bought_red","Bought units, right side","When your team is on the right of the score.",CO_BOUGHT_RED,&g_orders_incoming),
    ST_TINT(ST_COLORS,"ARTILLERY","colors","salvo_own","Your artillery","The ring of your salvos. Its darker and lighter shades follow.",CO_SALVO_OWN,&g_artillery),
    ST_TINT(ST_COLORS,0,"colors","salvo_ally","Allies' artillery","The ring of their salvos. Its darker and lighter shades follow.",CO_SALVO_ALLY,&g_artillery),
    ST_TINT(ST_COLORS,"LINE OF SIGHT","colors","los_hidden","Hidden ground","The shading and the grid. Their strength is set under BATTLEFIELD.",CO_HIDDEN,&g_los_overlay),
    ST_TINT(ST_COLORS,0,"colors","los_edge","Edge of sight","The line between seen and hidden ground.",CO_EDGE,&g_los_overlay),
    ST_TINT(ST_COLORS,0,"colors","los_armor","Front armor cone","The FA layer.",CO_ARMOR,&g_los_overlay),
    ST_TINT(ST_COLORS,0,"colors","los_supply","Resupply radius","Of supply units, with the WPN layer.",CO_RESUPPLY,&g_los_overlay),
};
#define ST_ROWS (sizeof g_st_rows/sizeof g_st_rows[0])

#define ST_WIDTH  500
#define ST_HEAD   36
#define ST_SUB_H  32
#define ST_GROUP  28
#define ST_ROW    30
#define ST_FOOT   48
#define ST_PAD    14
#define ST_TAB_W  150
#define ST_TAB_H  26
#define ST_SUB_W  108
#define ST_CONTROL 156   /* a row's buttons and slider, at least; up to ST_CONTROL_MAX where the page is wider */
#define ST_CONTROL_MAX 250
#define ST_VALUE  56     /* a number's value, left of them */
#define ST_RESET  52     /* a colour's reset button */
#define ST_BAR_W  12     /* the scroll bar, in the right margin */
#define ST_LEAST_ROWS 5  /* the page is never so large that fewer show */

enum { ST_NONE, ST_TAB, ST_SUB0, ST_DOWN0 = ST_SUB0+ST_SUBS, ST_UP0 = ST_DOWN0+(int)ST_ROWS, ST_TRACK0 = ST_UP0+(int)ST_ROWS,
       ST_SCROLL = ST_TRACK0+(int)ST_ROWS, ST_HITS };
typedef struct {
    float s, tab[4], body[4], sub[ST_SUBS][4];
    /* A toggle has only `up`: the whole control. track: a number's slider. All 0 on the other sub-tabs and scrolled away. */
    float row[ST_ROWS][4], down[ST_ROWS][4], up[ST_ROWS][4], track[ST_ROWS][4];
    float bar[4], thumb[4];             /* the scroll bar; 0 when everything fits */
    int open, shown;                    /* shown: the sub-tab */
    int scroll, scrolls;                /* rows scrolled away at the top, and how many can be */
} st_layout;

/* ST_RESTART rows: what dui.ini says now, and what it said when the game started. */
static u32 g_st_want[ST_ROWS], g_st_was[ST_ROWS];

/* Once, with dui.ini just read: before an installer or a fault marker switches anything off. */
static void st_remember(const char *font, int objectives)
{
    g_st_font = font[0] != 0; g_st_objectives = (u32)(objectives+1);
    if (font[0]) {
        u32 n = 0;
        for (; font[n] && n < sizeof g_st_font_file-1; n++) g_st_font_file[n] = font[n];
        g_st_font_file[n] = 0;
    }
    for (u32 i = 0; i < ST_ROWS; i++) g_st_want[i] = g_st_was[i] = *g_st_rows[i].value;
}

static u32 *st_value(u32 i) { return g_st_rows[i].when == ST_RESTART ? &g_st_want[i] : g_st_rows[i].value; }
static int st_pending(u32 i) { return g_st_rows[i].when == ST_RESTART && g_st_want[i] != g_st_was[i]; }

/* The row of the feature that keeps row i from having an effect, or -1. now: go by what runs, not by dui.ini. */
static int st_blocker(u32 i, int now)
{
    for (const int *n = g_st_rows[i].needs; n;) {
        u32 k = 0;
        while (k < ST_ROWS && (const int *)g_st_rows[k].value != n) k++;
        if (k == ST_ROWS) return -1;
        if (!(now ? *g_st_rows[k].value : *st_value(k))) return (int)k;
        n = g_st_rows[k].needs;
    }
    return -1;
}

/* A number's steps in order: how many, the k-th, and which is nearest to v. */
static u32 st_steps(const st_row *r) { return r->kind == ST_COLOR ? CO_CELLS : r->listed ? r->listed : (r->hi-r->lo)/r->step+1; }
static u32 st_step(const st_row *r, u32 k)
{ u32 n = st_steps(r); if (k >= n) k = n-1; return r->kind == ST_COLOR ? g_co_cells[k] : r->listed ? r->list[k] : r->lo+k*r->step; }
static u32 st_step_near(const st_row *r, u32 v)
{
    u32 best = 0, off = ~0u;
    for (u32 k = 0; k < st_steps(r); k++) {
        u32 at = st_step(r,k), d = at > v ? at-v : v-at;
        if (d < off) { off = d; best = k; }
    }
    return best;
}
static int st_slides(const st_row *r) { return r->kind != ST_TOGGLE && r->kind != ST_CHOICE && r->kind != ST_COLOR; }

/* The next step from v upwards (dir 1) or downwards (-1); v itself at the end. */
static u32 st_next(const st_row *r, u32 v, int dir)
{
    if (r->kind == ST_TOGGLE) return !v;
    if (r->kind == ST_COLOR) return g_co_default[r->value-g_co];      /* its one button puts the default back */
    if (r->listed) {
        if (dir > 0) { for (u32 i = 0; i < r->listed; i++) if (r->list[i] > v) return r->list[i]; }
        else for (u32 i = r->listed; i-- > 0;) if (r->list[i] < v) return r->list[i];
        return v;
    }
    if (dir > 0) { v = (v/r->step+1)*r->step; return v < r->lo ? r->lo : v > r->hi ? r->hi : v; }
    v = v ? (v-1)/r->step*r->step : 0;
    return v < r->lo ? r->lo : v > r->hi ? r->hi : v;
}

static float st_px(const st_layout *l, float v) { float p = snap(v*l->s); return p < 1 ? 1 : p; }

/* The k-th row of the sub-tab, or -1. */
static int st_row_of(int sub, int k)
{
    for (u32 i = 0; i < ST_ROWS; i++) if (g_st_rows[i].sub == sub && !k--) return (int)i;
    return -1;
}
static float st_row_height(const st_layout *l, int i)
{ return st_px(l,ST_ROW)+(g_st_rows[i].group ? st_px(l,ST_GROUP) : 0); }

/* page: the native options page's rectangle, which ours covers and may outgrow; screen: the whole UI. The tab depends
 * on those alone, so it stays under the mouse when the page opens and closes. s: the wanted size, kept unless the page would
 * be wider than the screen or show hardly any rows. scroll: rows scrolled away, limited to what makes sense. */
static int st_arrange(st_layout *l, const float *page, const float *screen, float s, int open, int shown, int scroll)
{
    memset(l,0,sizeof *l);
    float sw = screen[2]-screen[0], sh = screen[3]-screen[1];
    if (!(s > 0) || !(sw > 0) || !(sh > 0)) return 0;
    float least = ST_TAB_H+8+ST_HEAD+ST_SUB_H+ST_FOOT+ST_GROUP+ST_LEAST_ROWS*ST_ROW;
    if ((least+8)*s > sh) s = sh/(least+8);
    if (ST_WIDTH*s > sw) s = sw/ST_WIDTH;
    if (s < 0.5f) return 0;
    l->s = s; l->open = open; l->shown = shown;
    /* room for the longest sub-tab, whichever is shown */
    float height = 0;
    for (int k = 0; k < ST_SUBS; k++) {
        float used = 0;
        for (u32 i = 0; i < ST_ROWS; i++) if (g_st_rows[i].sub == k) used += st_row_height(l,(int)i);
        if (used > height) height = used;
    }
    float gap = st_px(l,4), tw = st_px(l,ST_TAB_W), th = st_px(l,ST_TAB_H);
    float h = height+st_px(l,ST_HEAD)+st_px(l,ST_SUB_H)+st_px(l,ST_FOOT), most = snap(sh-th-gap-1);
    if (h > most) h = most;
    float right = page[2] < screen[2] ? page[2] : screen[2], top = page[1]-gap-th;
    if (right < screen[0]+tw) right = screen[0]+tw;
    if (top > screen[3]-h-gap-th) top = screen[3]-h-gap-th;   /* high enough for our page to fit under it */
    if (top < screen[1]) top = screen[1];               /* no room above: over the page's title line */
    right = snap(right); top = snap(top);
    pl_set(l->tab,right-tw,top,right,top+th);
    if (!open) return 1;

    float w = snap(ST_WIDTH*s), cx = (page[0]+page[2])/2;
    if (page[2]-page[0] > w) w = snap(page[2]-page[0]);
    if (w > sw) w = snap(sw);
    float x0 = snap(cx-w/2), y0 = snap(top+th+gap);
    if (x0+w > screen[2]) x0 = snap(screen[2]-w);
    if (x0 < screen[0]) x0 = snap(screen[0]);
    if (page[3]-y0 > h) h = snap(page[3]-y0);
    if (y0+h > screen[3]) h = snap(screen[3]-y0);
    pl_set(l->body,x0,y0,x0+w,y0+h);
    float y = y0+st_px(l,ST_HEAD), pad = st_px(l,ST_PAD), rh = st_px(l,ST_ROW), in = st_px(l,4), bw = st_px(l,26);
    float each = st_px(l,ST_SUB_W), fits = (float)(int)((w-2*pad-(ST_SUBS-1)*in)/ST_SUBS);
    if (each > fits) each = fits;
    for (int i = 0; i < ST_SUBS; i++) {
        float x = x0+pad+i*(each+in);
        pl_set(l->sub[i],x,y+st_px(l,6),x+each,y+st_px(l,ST_SUB_H));
    }
    y += st_px(l,ST_SUB_H);
    /* Whole rows only. The last scroll position is the first from which the rest fits. */
    float room = y0+h-st_px(l,ST_FOOT)-y, total = 0, tail = 0;
    int count = 0;
    while (st_row_of(shown,count) >= 0) total += st_row_height(l,st_row_of(shown,count++));
    int last = count;
    while (last > 0 && tail+st_row_height(l,st_row_of(shown,last-1)) <= room) tail += st_row_height(l,st_row_of(shown,--last));
    l->scrolls = last;
    l->scroll = scroll < 0 ? 0 : scroll > last ? last : scroll;
    float x1 = x0+w-pad, cw = st_px(l,ST_CONTROL)+w-st_px(l,ST_WIDTH), foot = y+room;
    if (cw > st_px(l,ST_CONTROL_MAX)) cw = st_px(l,ST_CONTROL_MAX);
    if (cw < st_px(l,ST_CONTROL)) cw = st_px(l,ST_CONTROL);
    if (last) {
        float width = st_px(l,ST_BAR_W), tall = snap(room-2*in), size = snap(tall*room/total);
        if (size < st_px(l,24)) size = st_px(l,24);
        pl_set(l->bar,x0+w-in-width,y+in,x0+w-in,y+in+tall);
        float at = snap(l->bar[1]+(tall-size)*(float)l->scroll/(float)last);
        pl_set(l->thumb,l->bar[0],at,l->bar[2],at+size);
        x1 = l->bar[0]-st_px(l,8);
    }
    for (int k = l->scroll; k < count; k++) {
        int i = st_row_of(shown,k);
        if (y+st_row_height(l,i) > foot) break;
        if (g_st_rows[i].group) y += st_px(l,ST_GROUP);
        pl_set(l->row[i],x0+pad,y,x1,y+rh);
        if (g_st_rows[i].kind == ST_TOGGLE) pl_set(l->up[i],x1-cw,y+in,x1,y+rh-in);
        else if (g_st_rows[i].kind == ST_COLOR) {
            /* whole pixels per cell, so that all are the same size */
            float reset = x1-st_px(l,ST_RESET), cell = (float)(int)((reset-in-(x1-cw))/CO_COLUMNS), tall = (float)(int)((rh-in)/CO_SHADES);
            float top = y+(float)(int)((rh-tall*CO_SHADES)/2);
            pl_set(l->up[i],reset,y+in,x1,y+rh-in);
            pl_set(l->track[i],reset-in-cell*CO_COLUMNS,top,reset-in,top+tall*CO_SHADES);
        } else {
            pl_set(l->down[i],x1-cw,y+in,x1-cw+bw,y+rh-in);
            pl_set(l->up[i],x1-bw,y+in,x1,y+rh-in);
            if (st_slides(&g_st_rows[i])) pl_set(l->track[i],l->down[i][2]+in,y+in,l->up[i][0]-in,y+rh-in);
        }
        y += rh;
    }
    return 1;
}

/* The slider's knob for step k of row i, and the step under x. */
static void st_knob(const st_layout *l, u32 i, u32 k, float *o)
{
    const float *t = l->track[i];
    float w = st_px(l,10), n = (float)(st_steps(&g_st_rows[i])-1), x = snap(t[0]+(t[2]-t[0]-w)*(n > 0 ? (float)k/n : 0));
    pl_set(o,x,t[1],x+w,t[3]);
}
static u32 st_step_at(const st_layout *l, u32 i, float x)
{
    const float *t = l->track[i];
    float w = st_px(l,10), n = (float)(st_steps(&g_st_rows[i])-1), at = (x-t[0]-w/2)/(t[2]-t[0]-w)*n+.5f;
    return !(at > 0) ? 0 : at >= n ? (u32)n : (u32)at;
}
/* The cell of a colour row under the mouse, the nearest one when it was dragged out. */
static u32 st_cell_at(const st_layout *l, u32 i, float x, float y)
{
    const float *t = l->track[i];
    int column = (int)((x-t[0])/(t[2]-t[0])*CO_COLUMNS), shade = (int)((y-t[1])/(t[3]-t[1])*CO_SHADES);
    column = x < t[0] ? 0 : column >= CO_COLUMNS ? CO_COLUMNS-1 : column;
    shade = y < t[1] ? 0 : shade >= CO_SHADES ? CO_SHADES-1 : shade;
    return (u32)(shade*CO_COLUMNS+column);
}
/* The scroll position with the thumb's middle at y. */
static int st_scroll_at(const st_layout *l, float y)
{
    float size = l->thumb[3]-l->thumb[1], way = l->bar[3]-l->bar[1]-size;
    if (!l->scrolls || !(way > 0)) return 0;
    float at = (y-l->bar[1]-size/2)/way*(float)l->scrolls+.5f;
    return !(at > 0) ? 0 : at >= (float)l->scrolls ? l->scrolls : (int)at;
}

static int st_hit(const st_layout *l, float x, float y)
{
    if (pl_in(l->tab,x,y)) return ST_TAB;
    if (l->open) for (int i = 0; i < ST_SUBS; i++) if (pl_in(l->sub[i],x,y)) return ST_SUB0+i;
    if (l->open && pl_in(l->bar,x,y)) return ST_SCROLL;
    if (l->open) for (u32 i = 0; i < ST_ROWS; i++) {
        if (pl_in(l->down[i],x,y)) return ST_DOWN0+(int)i;
        if (pl_in(l->up[i],x,y)) return ST_UP0+(int)i;
        if (pl_in(l->track[i],x,y)) return ST_TRACK0+(int)i;
    }
    return ST_NONE;
}
static int st_over(const st_layout *l, float x, float y)
{ return pl_in(l->tab,x,y) || (l->open && pl_in(l->body,x,y)); }

static int st_row_at(const st_layout *l, float x, float y)
{
    if (l->open) for (u32 i = 0; i < ST_ROWS; i++) if (pl_in(l->row[i],x,y)) return (int)i;
    return -1;
}

/* Applies a click on `hit` to the setting: the live one, or the one for the next start. The row that changed, or -1. */
static int st_apply(int hit)
{
    if (hit < ST_DOWN0 || hit >= ST_TRACK0) return -1;
    int up = hit >= ST_UP0, i = hit-(up ? ST_UP0 : ST_DOWN0);
    const st_row *r = &g_st_rows[i];
    u32 *value = st_value((u32)i), next = st_next(r,*value,up ? 1 : -1);
    if (next == *value) return -1;
    *value = next;
    return i;
}

/* A step of the page's own size moves the rows: until the mouse leaves the place of that click, the button under it stays the same. */
typedef struct { int hit; float x, y; } st_hold;
static int st_held(st_hold *h, int hit, float x, float y)
{
    float dx = x-h->x, dy = y-h->y;
    if (h->hit && dx*dx+dy*dy <= 36) return h->hit;
    h->hit = ST_NONE;
    return hit;
}

/* A slider let go at step k: the row that changed, or -1. */
static int st_slide(u32 i, u32 k)
{
    u32 *value = st_value(i), next = st_step(&g_st_rows[i],k);
    if (next == *value) return -1;
    *value = next;
    return (int)i;
}

static void st_number_text(sbuf *b, const st_row *r, u32 v)
{
    if (r->kind == ST_TOGGLE) { sb_s(b,v ? "ON" : "OFF"); return; }
    if (r->kind == ST_CHOICE) { sb_s(b,r->names[v <= r->hi ? v : 0]); return; }
    if (r->kind == ST_COLOR) { co_text(b,v); return; }
    if (!v && r->zero) { sb_s(b,r->zero); return; }
    if (r->kind == ST_THOUSANDTHS) { if (v%1000) sb_f(b,(float)v/1000,1); else sb_u(b,v/1000); sb_s(b,r->unit); return; }
    sb_u(b,v);
    if (r->kind == ST_PERCENT) sb_s(b,"%");
    if (r->kind == ST_METRES) sb_s(b," m");
}

static void st_value_text(sbuf *b, u32 i) { st_number_text(b,&g_st_rows[i],*st_value(i)); }

/* What dui.ini gets for row i. */
static void st_ini_text(sbuf *b, u32 i)
{
    const st_row *r = &g_st_rows[i];
    u32 v = *st_value(i);
    if (r->kind == ST_CHOICE) sb_s(b,r->ini[v <= r->hi ? v : 0]); else if (r->kind == ST_COLOR) co_text(b,v); else sb_u(b,v);
}

/* The line at the bottom: about the row under the mouse, or about the page. */
static void st_hint(sbuf *b, int row, int unsaved)
{
    if (unsaved) { sb_s(b,"dui.ini could not be written: nothing is kept after the game closes."); return; }
    if (row < 0) {
        for (u32 i = 0; i < ST_ROWS; i++) if (st_pending(i)) {
            sb_s(b,"Saved to dui.ini. Changes marked AFTER RESTART apply when the game is next started."); return;
        }
        sb_s(b,"Changes are saved to dui.ini. Event sounds and objective texts are set in that file."); return;
    }
    const st_row *r = &g_st_rows[row];
    int off = st_blocker((u32)row,r->when == ST_LIVE);
    if (off >= 0) {
        sb_s(b,"Has no effect "); sb_s(b,*st_value((u32)off) ? "until the game is restarted with \"" : "without \"");
        sb_s(b,g_st_rows[off].label); sb_s(b,"\"."); return;
    }
    /* on at the start and off since: an installer or a fault guard did that */
    if (r->when == ST_RESTART && r->kind == ST_TOGGLE && g_st_want[row] && g_st_was[row] && !*r->value && st_blocker((u32)row,1) < 0) {
        sb_s(b,"Off for now because of a problem; the newest file in dui_logs has the details."); return;
    }
    sb_s(b,r->hint);
}

static void st_text_c(pdraw *d, const pf_size *f, const float *r, const char *s, u32 rgba)
{ pd_text(d,f,(r[0]+r[2]-pl_text_w(f,s))/2,pl_base(f,r[1],r[3]),s,rgba); }

static void st_button(pdraw *d, const pf_size *f, const float *r, const char *s, float t, int lit, int hover, u32 rgba)
{
    pd_rect(d,r[0],r[1],r[2],r[3],lit ? GP_BLOCK_32 : PL_BG);
    pl_button(d,r[0],r[1],r[2],r[3],t,0);
    if (hover) pl_hover(d,r[0],r[1],r[2],r[3],t);
    st_text_c(d,f,r,s,hover ? PL_TEXT : rgba);   /* the wash swallows the muted colour */
}

#define ST_LATER "AFTER RESTART"
/* Where s has to go on in a second line to fit the width: the last space the first has room for. 0: it fits. */
static u32 st_break(const pf_size *f, char *s, float width)
{
    if (pl_text_w(f,s) <= width) return 0;
    u32 best = 0;
    for (u32 i = 1; s[i]; i++) {
        if (s[i] != ' ') continue;
        s[i] = 0;
        int fits = pl_text_w(f,s) <= width;
        s[i] = ' ';
        if (!fits) break;
        best = i;
    }
    return best;
}

/* A colour row: the colour, the cells with the chosen one framed, and RESET while it is not the default. */
static void st_draw_color(pdraw *d, const st_layout *l, u32 i, u32 v, int hover, int held, u32 held_cell, int off)
{
    const st_row *r = &g_st_rows[i];
    const float *g = l->track[i], *up = l->up[i];
    float t = snap(l->s) < 1 ? 1 : snap(l->s), w = (g[2]-g[0])/CO_COLUMNS, h = (g[3]-g[1])/CO_SHADES;
    const pf_size *small = pf_pick(11*l->s);
    if (held) v = st_step(r,held_cell);
    float x1 = g[0]-st_px(l,ST_PAD)/2, x0 = x1-st_px(l,ST_VALUE-ST_PAD);
    pd_rect(d,x0,g[1],x1,g[3],v << 8 | 0xFF);
    pd_frame(d,x0,g[1],x1,g[3],t,off ? PL_OFF : PL_EDGE);
    int chosen = -1;
    for (u32 k = 0; k < CO_CELLS; k++) {
        float x = g[0]+w*(float)(k%CO_COLUMNS), y = g[1]+h*(float)(k/CO_COLUMNS);
        pd_rect(d,x,y,x+w,y+h,g_co_cells[k] << 8 | 0xFF);
        if (g_co_cells[k] == v) chosen = (int)k;
    }
    if (chosen >= 0) {      /* dark around light, to be seen on every colour */
        float x = g[0]+w*(float)(chosen%CO_COLUMNS), y = g[1]+h*(float)(chosen/CO_COLUMNS);
        pd_frame(d,x-t,y-t,x+w+t,y+h+t,t,0x000000FF);
        pd_frame(d,x,y,x+w,y+h,t,0xFFFFFFFF);
    }
    int changed = *r->value != st_next(r,v,1);
    st_button(d,small,up,"RESET",t,0,changed && hover == ST_UP0+(int)i,changed ? PL_TEXT : PL_OFF);
}

/* hover: st_hit's; row: the row under the mouse or -1, whose hint is shown; unsaved: dui.ini could not be written. drag: the
 * slider (or ST_SCROLL) being dragged, and to which step. */
static void st_draw(pdraw *d, const st_layout *l, int hover, int row, int unsaved, int drag, u32 drag_step)
{
    float s = l->s, t = snap(s) < 1 ? 1 : snap(s), pad = st_px(l,ST_PAD);
    const pf_size *text = pf_pick(12*s), *value = pf_num(pf_pick(12*s)), *small = pf_pick(11*s), *title = pf_pick(15*s);
    if (l->open) {
        const float *b = l->body;
        pd_rect(d,b[0],b[1],b[2],b[3],GP_BLOCK_33);   /* opaque: the menu's backdrop is busy, and the native page is not drawn */
        pd_rect(d,b[0],b[1],b[2],b[1]+st_px(l,ST_HEAD),PL_BTN);
        pd_frame(d,b[0],b[1],b[2],b[3],t,PL_EDGE);
        pd_text(d,title,b[0]+pad,pl_base(title,b[1],b[1]+st_px(l,ST_HEAD)),"DOSTOYEVSKY UI",PL_TEXT);
        for (int i = 0; i < ST_SUBS; i++)
            st_button(d,text,l->sub[i],g_st_subs[i],t,l->shown == i,hover == ST_SUB0+i,l->shown == i ? PL_TEXT : PL_MUTE);
        for (u32 i = 0; i < ST_ROWS; i++) {
            const st_row *r = &g_st_rows[i];
            const float *q = l->row[i];
            if (r->sub != l->shown || q[2] <= q[0]) continue;
            u32 v = *st_value(i);
            int off = st_blocker(i,r->when == ST_LIVE) >= 0;
            if (r->group) {
                pd_text(d,small,q[0],pl_base(small,q[1]-st_px(l,ST_GROUP-6),q[1]),r->group,PL_MUTE);
                pd_rect(d,q[0],q[1]-t,q[2],q[1],PL_LINE);
            }
            if ((int)i == row) pd_rect(d,q[0]-pad/2,q[1],q[2]+pad/2,q[3],PL_HEAD);
            const float *up = l->up[i], *down = l->down[i];
            int slides = st_slides(r);
            int color = r->kind == ST_COLOR;
            float room = (r->kind == ST_TOGGLE ? up[0] : color ? l->track[i][0] : down[0])-q[0]-pad-(slides || color ? st_px(l,ST_VALUE) : 0);
            if (st_pending(i)) {
                float w = pl_text_w(small,ST_LATER);
                pd_text(d,small,q[0]+room-w,pl_base(small,q[1],q[3]),ST_LATER,GP_BLOCK_30);
                room -= w+pad/2;
            }
            pl_text_fit(d,text,q[0],pl_base(text,q[1],q[3]),r->label,room,off ? PL_OFF : PL_TEXT);
            sbuf b2 = SBUF(24);
            st_value_text(&b2,i);
            if (r->kind == ST_TOGGLE) { st_button(d,text,up,b2.b,t,v != 0,hover == ST_UP0+(int)i,v ? PL_TEXT : PL_MUTE); continue; }
            if (color) { st_draw_color(d,l,i,v,hover,drag == ST_TRACK0+(int)i,drag_step,off); continue; }
            int choice = r->kind == ST_CHOICE;
            st_button(d,text,down,choice ? "<" : "-",t,0,hover == ST_DOWN0+(int)i,PL_TEXT);
            st_button(d,text,up,choice ? ">" : "+",t,0,hover == ST_UP0+(int)i,PL_TEXT);
            if (!slides) {
                float middle[4] = {down[2],q[1],up[0],q[3]};
                st_text_c(d,small,middle,b2.b,off ? PL_OFF : PL_TEXT);
                continue;
            }
            /* The slider: a groove, filled up to the knob, and the value left of the buttons. */
            int held = drag == ST_TRACK0+(int)i;
            u32 k = held ? drag_step : st_step_near(r,v);
            if (held) { sb_clear(&b2); st_number_text(&b2,r,st_step(r,k)); }
            pl_text_fit(d,value,down[0]-pad/2-pl_text_w(value,b2.b),pl_base(value,q[1],q[3]),b2.b,st_px(l,ST_VALUE),off ? PL_OFF : PL_TEXT);
            const float *g = l->track[i];
            float knob[4], mid = snap((g[1]+g[3])/2), thick = st_px(l,2);
            st_knob(l,i,k,knob);
            pd_rect(d,g[0],mid-thick,g[2],mid+thick,PL_BTN);
            pd_rect(d,g[0],mid-thick,knob[0],mid+thick,off ? PL_OFF : PL_TEXT);
            pd_rect(d,knob[0],knob[1],knob[2],knob[3],off ? PL_OFF : PL_TEXT);
            if (held || hover == ST_TRACK0+(int)i) pl_hover(d,knob[0],knob[1],knob[2],knob[3],t);
        }
        if (l->bar[2] > l->bar[0]) {
            pd_rect(d,l->bar[0],l->bar[1],l->bar[2],l->bar[3],PL_BTN);
            pd_rect(d,l->thumb[0],l->thumb[1],l->thumb[2],l->thumb[3],PL_EDGE);
            if (drag == ST_SCROLL || hover == ST_SCROLL) pl_hover(d,l->thumb[0],l->thumb[1],l->thumb[2],l->thumb[3],t);
        }
        float fy = b[3]-st_px(l,ST_FOOT);
        pd_rect(d,b[0]+pad,fy,b[2]-pad,fy+t,PL_LINE);
        sbuf hint = SBUF(160);
        st_hint(&hint,row,unsaved);
        /* one line, or two */
        float width = b[2]-b[0]-2*pad, mid = snap((fy+b[3])/2), in = st_px(l,4);
        u32 cut = st_break(small,hint.b,width), color = unsaved ? PL_BAD : PL_TEXT;
        if (!cut) pl_text_fit(d,small,b[0]+pad,pl_base(small,fy,b[3]),hint.b,width,color);
        else {
            hint.b[cut] = 0;
            pl_text_fit(d,small,b[0]+pad,pl_base(small,fy+in,mid+in/2),hint.b,width,color);
            pl_text_fit(d,small,b[0]+pad,pl_base(small,mid-in/2,b[3]-in),hint.b+cut+1,width,color);
        }
    }
    st_button(d,text,l->tab,"DOSTOYEVSKY UI",t,l->open,hover == ST_TAB,PL_TEXT);
}

#endif
