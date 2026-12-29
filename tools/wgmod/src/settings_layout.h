/* The mod's page in the game's options menu: its rows, layout, drawing and hit testing. Pure, so the host test
 * (tests/settings.c) renders the code the game runs; settings.h finds the native page and saves the changes.
 *
 * Two sorts of rows. ST_LIVE: the setting is read again on every use, so a click writes the live variable and shows at
 * once. ST_RESTART: hooks are installed by it, or not, when the game starts; the running variable is left alone, the
 * click goes to g_st_want and dui.ini, and the row says AFTER RESTART while the two differ. A value outside a row's
 * steps (typed into dui.ini) is shown as it is; the next click moves to the nearest step on that side.
 * Requires panel.h, rail_layout.h (rh_click), and config.h's and events.h's variables. */
#ifndef WGMOD_SETTINGS_LAYOUT_H
#define WGMOD_SETTINGS_LAYOUT_H

enum { ST_TOGGLE, ST_PERCENT, ST_METRES, ST_NUMBER, ST_THOUSANDTHS, ST_CHOICE };
enum { ST_LIVE, ST_RESTART };
enum { ST_HUD, ST_LABELS, ST_FIELD, ST_EVENTS, ST_SUBS };
static const char *const g_st_subs[ST_SUBS] = {"HUD","LABELS","BATTLEFIELD","EVENTS"};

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

    ST_SWITCH(ST_FIELD,"LINE OF SIGHT","los","enabled","Line of sight tool","Hold left Alt. Orders and artillery markers need it too.",ST_RESTART,g_los_overlay,0),
    ST_SWITCH(ST_FIELD,0,"los","alt_double_tap","Double-tap left Alt keeps it open","Double-tap again to close it.",ST_LIVE,g_los_alt_double_tap,&g_los_overlay),
    ST_STEPS(ST_FIELD,0,"los","opacity","Shading strength","Hidden ground only; rings and outlines stay as they are.",ST_PERCENT,g_los_overlay_opacity,&g_los_overlay,0,0,10,100,10),
    ST_LIST(ST_FIELD,0,"los","grid_m","Grid spacing","The grid over hidden ground.",ST_METRES,g_los_overlay_grid_metres,&g_los_overlay,"OFF",0,8,0,25,50,100,200,250,500,1000),
    ST_LIST(ST_FIELD,0,"los","cells","Terrain detail","Lower values update faster, with coarser edges.",ST_NUMBER,g_los_overlay_cells,&g_los_overlay,0,0,6,64,128,192,256,384,512),
    ST_STEPS(ST_FIELD,0,"los","budget_us","Time per frame","More makes it follow faster and may lower the frame rate.",ST_THOUSANDTHS,g_los_overlay_budget,&g_los_overlay,0," ms",1000,10000,1000),
    ST_SWITCH(ST_FIELD,"ORDERS AND ARTILLERY","orders","enabled","Unit orders","The current order's route, then the queued ones.",ST_RESTART,g_orders,&g_los_overlay),
    ST_SWITCH(ST_FIELD,0,"orders","always","Always show orders","All your units. Off: selected ones, fading out once deselected.",ST_LIVE,g_orders_always,&g_orders),
    ST_SWITCH(ST_FIELD,0,"artillery","enabled","Artillery markers","Your own and allied salvos: aim, rounds in the air, rounds landed.",ST_RESTART,g_artillery,&g_los_overlay),

    ST_SWITCH(ST_EVENTS,"EVENT LOG","events","enabled","Event log","On the rail; replaces the game's alert sounds. Off: the game's notifications.",ST_RESTART,g_events_enabled,&g_rail_redraw),
    ST_LIST(ST_EVENTS,0,"events","merge_ms","Merge repeated events within","Game time. Off: every event gets its own row.",ST_THOUSANDTHS,g_events_merge_ms,&g_events_enabled,"OFF"," s",8,0,5000,10000,15000,20000,30000,45000,60000),
    ST_LIST(ST_EVENTS,0,"events","sound_cooldown_ms","Pause between alert sounds","Beacons always sound.",ST_THOUSANDTHS,g_events_sound_ms,&g_events_enabled,"NONE"," s",8,0,500,1000,1500,2000,3000,5000,10000),
    ST_SWITCH(ST_EVENTS,"HITS","events","offscreen_only","Only units off screen","Damage, suppression and losses. Off: units anywhere.",ST_LIVE,g_events_offscreen,&g_events_enabled),
    ST_LIST(ST_EVENTS,0,"events","damage_threshold","Damage worth a row","Hits on one unit add up over the time below.",ST_NUMBER,g_events_damage_min,&g_events_enabled,"ANY",0,8,0,1,2,3,4,5,7,10),
    ST_LIST(ST_EVENTS,0,"events","suppression_threshold","Suppression worth a row","Hits on one unit add up over the time below.",ST_NUMBER,g_events_suppression_min,&g_events_enabled,"ANY",0,8,0,50,100,200,300,400,500,1000),
    ST_LIST(ST_EVENTS,0,"events","threshold_window_ms","Hits add up over","Game time.",ST_THOUSANDTHS,g_events_hit_ms,&g_events_enabled,0," s",8,1000,2000,4000,6000,8000,10000,20000,60000),
    ST_SWITCH(ST_EVENTS,"MATCH","events","match_start","End of deployment","A row when the match starts.",ST_LIVE,g_events_match_start,&g_events_enabled),
    ST_SWITCH(ST_EVENTS,0,"events","match_end","End of the match","A row with the result.",ST_LIVE,g_events_match_end,&g_events_enabled),
    ST_SWITCH(ST_EVENTS,0,"events","score_margin","A team starts or stops winning","Once it has stayed that way for a minute of game time.",ST_LIVE,g_events_score_margin,&g_events_enabled),
};
#define ST_ROWS (sizeof g_st_rows/sizeof g_st_rows[0])

#define ST_WIDTH  480
#define ST_HEAD   36
#define ST_SUB_H  32
#define ST_GROUP  28
#define ST_ROW    30
#define ST_FOOT   48
#define ST_PAD    14
#define ST_TAB_W  150
#define ST_TAB_H  26
#define ST_SUB_W  108

enum { ST_NONE, ST_TAB, ST_SUB0, ST_DOWN0 = ST_SUB0+ST_SUBS, ST_UP0 = ST_DOWN0+(int)ST_ROWS, ST_HITS = ST_UP0+(int)ST_ROWS };
typedef struct {
    float s, tab[4], body[4], sub[ST_SUBS][4];
    float row[ST_ROWS][4], down[ST_ROWS][4], up[ST_ROWS][4];   /* a toggle has only `up`: the whole control. All 0 on the other sub-tabs */
    int open, shown;                                            /* shown: the sub-tab */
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

/* The next step from v upwards (dir 1) or downwards (-1); v itself at the end. */
static u32 st_next(const st_row *r, u32 v, int dir)
{
    if (r->kind == ST_TOGGLE) return !v;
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

/* page: the native options page's rectangle, which ours covers and may outgrow; screen: the whole UI. The tab depends
 * on those alone, so it stays under the mouse when the page opens and closes. */
static int st_arrange(st_layout *l, const float *page, const float *screen, float s, int open, int shown)
{
    memset(l,0,sizeof *l);
    float sw = screen[2]-screen[0], sh = screen[3]-screen[1];
    /* room for the longest sub-tab, whichever is shown */
    float used[ST_SUBS] = {0}, height = 0;
    int parts[ST_SUBS] = {0}, most = 0;
    for (u32 i = 0; i < ST_ROWS; i++) {
        int k = g_st_rows[i].sub;
        used[k] += ST_ROW+(g_st_rows[i].group ? ST_GROUP : 0);
        parts[k] += 1+(g_st_rows[i].group != 0);
        if (used[k] > height) height = used[k];
        if (parts[k] > most) most = parts[k];
    }
    height += ST_HEAD+ST_SUB_H+ST_FOOT;
    if (!(s > 0) || !(sw > 0) || !(sh > 0)) return 0;
    /* a window too small for the page at the HUD's size */
    float round = 2*(most+5), extra = round+4;
    if ((height+ST_TAB_H+8)*s+extra > sh) s = (sh-extra)/(height+ST_TAB_H+8);
    if (ST_WIDTH*s > sw) s = sw/ST_WIDTH;
    if (s < 0.5f) return 0;
    l->s = s; l->open = open; l->shown = shown;
    float gap = st_px(l,4), tw = st_px(l,ST_TAB_W), th = st_px(l,ST_TAB_H);
    float right = page[2] < screen[2] ? page[2] : screen[2], top = page[1]-gap-th;
    float h = snap(height*s)+round;   /* every part is rounded to a pixel on its own */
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
    float each = st_px(l,ST_SUB_W);
    for (int i = 0; i < ST_SUBS; i++) {
        float x = x0+pad+i*(each+in);
        pl_set(l->sub[i],x,y+st_px(l,6),x+each,y+st_px(l,ST_SUB_H));
    }
    y += st_px(l,ST_SUB_H);
    for (u32 i = 0; i < ST_ROWS; i++) {
        if (g_st_rows[i].sub != shown) continue;
        if (g_st_rows[i].group) y += st_px(l,ST_GROUP);
        float x1 = x0+w-pad, cw = st_px(l,130);
        pl_set(l->row[i],x0+pad,y,x1,y+rh);
        if (g_st_rows[i].kind == ST_TOGGLE) pl_set(l->up[i],x1-cw,y+in,x1,y+rh-in);
        else {
            pl_set(l->down[i],x1-cw,y+in,x1-cw+bw,y+rh-in);
            pl_set(l->up[i],x1-bw,y+in,x1,y+rh-in);
        }
        y += rh;
    }
    return 1;
}

static int st_hit(const st_layout *l, float x, float y)
{
    if (pl_in(l->tab,x,y)) return ST_TAB;
    if (l->open) for (int i = 0; i < ST_SUBS; i++) if (pl_in(l->sub[i],x,y)) return ST_SUB0+i;
    if (l->open) for (u32 i = 0; i < ST_ROWS; i++) {
        if (pl_in(l->down[i],x,y)) return ST_DOWN0+(int)i;
        if (pl_in(l->up[i],x,y)) return ST_UP0+(int)i;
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
    if (hit < ST_DOWN0 || hit >= ST_HITS) return -1;
    int up = hit >= ST_UP0, i = hit-(up ? ST_UP0 : ST_DOWN0);
    const st_row *r = &g_st_rows[i];
    u32 *value = st_value((u32)i), next = st_next(r,*value,up ? 1 : -1);
    if (next == *value) return -1;
    *value = next;
    return i;
}

static void st_value_text(sbuf *b, u32 i)
{
    const st_row *r = &g_st_rows[i];
    u32 v = *st_value(i);
    if (r->kind == ST_TOGGLE) { sb_s(b,v ? "ON" : "OFF"); return; }
    if (r->kind == ST_CHOICE) { sb_s(b,r->names[v <= r->hi ? v : 0]); return; }
    if (!v && r->zero) { sb_s(b,r->zero); return; }
    if (r->kind == ST_THOUSANDTHS) { if (v%1000) sb_f(b,(float)v/1000,1); else sb_u(b,v/1000); sb_s(b,r->unit); return; }
    sb_u(b,v);
    if (r->kind == ST_PERCENT) sb_s(b,"%");
    if (r->kind == ST_METRES) sb_s(b," m");
}

/* What dui.ini gets for row i. */
static void st_ini_text(sbuf *b, u32 i)
{
    const st_row *r = &g_st_rows[i];
    u32 v = *st_value(i);
    if (r->kind == ST_CHOICE) sb_s(b,r->ini[v <= r->hi ? v : 0]); else sb_u(b,v);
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
        sb_s(b,"Off for now because of a problem; dui.log has the details."); return;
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
/* hover: st_hit's; row: the row under the mouse or -1, whose hint is shown; unsaved: dui.ini could not be written. */
static void st_draw(pdraw *d, const st_layout *l, int hover, int row, int unsaved)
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
            if (r->sub != l->shown) continue;
            u32 v = *st_value(i);
            int off = st_blocker(i,r->when == ST_LIVE) >= 0;
            if (r->group) {
                pd_text(d,small,q[0],pl_base(small,q[1]-st_px(l,ST_GROUP-6),q[1]),r->group,PL_MUTE);
                pd_rect(d,q[0],q[1]-t,q[2],q[1],PL_LINE);
            }
            if ((int)i == row) pd_rect(d,q[0]-pad/2,q[1],q[2]+pad/2,q[3],PL_HEAD);
            const float *up = l->up[i], *down = l->down[i];
            float room = (r->kind == ST_TOGGLE ? up[0] : down[0])-q[0]-pad;
            if (st_pending(i)) {
                float w = pl_text_w(small,ST_LATER);
                pd_text(d,small,q[0]+room-w,pl_base(small,q[1],q[3]),ST_LATER,GP_BLOCK_30);
                room -= w+pad/2;
            }
            pl_text_fit(d,text,q[0],pl_base(text,q[1],q[3]),r->label,room,off ? PL_OFF : PL_TEXT);
            sbuf b2 = SBUF(24);
            st_value_text(&b2,i);
            if (r->kind == ST_TOGGLE) { st_button(d,text,up,b2.b,t,v != 0,hover == ST_UP0+(int)i,v ? PL_TEXT : PL_MUTE); continue; }
            float middle[4] = {down[2],q[1],up[0],q[3]};
            int choice = r->kind == ST_CHOICE;
            st_button(d,text,down,choice ? "<" : "-",t,0,hover == ST_DOWN0+(int)i,PL_TEXT);
            st_button(d,text,up,choice ? ">" : "+",t,0,hover == ST_UP0+(int)i,PL_TEXT);
            st_text_c(d,choice ? small : value,middle,b2.b,off ? PL_OFF : PL_TEXT);
        }
        float fy = b[3]-st_px(l,ST_FOOT);
        pd_rect(d,b[0]+pad,fy,b[2]-pad,fy+t,PL_LINE);
        sbuf hint = SBUF(160);
        st_hint(&hint,row,unsaved);
        pl_text_fit(d,small,b[0]+pad,pl_base(small,fy,b[3]),hint.b,b[2]-b[0]-2*pad,unsaved ? PL_BAD : PL_MUTE);
    }
    st_button(d,text,l->tab,"DOSTOYEVSKY UI",t,l->open,hover == ST_TAB,PL_TEXT);
}

#endif
