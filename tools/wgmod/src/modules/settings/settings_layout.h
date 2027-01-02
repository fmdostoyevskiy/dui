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
 * The sub-tabs stand in a column on the left. START has the switches of whole features (ST_MAIN), each with the way to the
 * sub-tab that has the rest of it, and then its own rows.
 *
 * The page keeps a readable size ([panel] menu_scale) and scrolls by whole rows when a sub-tab does not fit.
 * Requires module.h. */
#ifndef WGMOD_SETTINGS_LAYOUT_H
#define WGMOD_SETTINGS_LAYOUT_H

#include "lib/widgets.h"

static const char *const g_st_subs[ST_SUBS] = {"START","PANELS","LABELS","SIGHT","ORDERS","ARTILLERY","LOG","COLORS"};

/* The rows of every module (module.h), sub-tab by sub-tab in the order of their places. Filled once at the start. */
#define ST_ROWS 128
static st_row g_st_rows[ST_ROWS];
static u32 g_st_count;

static void st_add(const st_row *rows, u32 n)
{
    for (u32 i = 0; i < n; i++) {
        if (g_st_count == ST_ROWS) { log_s("dui: options page: too many settings, the last ones are left out\n"); return; }
        u32 at = g_st_count++;
        for (; at && (g_st_rows[at-1].sub > rows[i].sub ||
                      (g_st_rows[at-1].sub == rows[i].sub && g_st_rows[at-1].place > rows[i].place)); at--) g_st_rows[at] = g_st_rows[at-1];
        g_st_rows[at] = rows[i];
    }
}
/* The k-th row of the sub-tab, or -1: on START the main switches come first. */
static int st_row_of(int sub, int k)
{
    if (sub == ST_START) for (u32 i = 0; i < g_st_count; i++) if (g_st_rows[i].main && g_st_rows[i].sub != sub && !k--) return (int)i;
    for (u32 i = 0; i < g_st_count; i++) if (g_st_rows[i].sub == sub && !k--) return (int)i;
    return -1;
}
/* The heading above row i on that sub-tab, or 0. */
static const char *st_heading(int sub, u32 i)
{
    if (g_st_rows[i].sub != sub) return (int)i == st_row_of(sub,0) ? "MAIN SWITCHES" : 0;
    const char *group = g_st_rows[i].group;
    return group && (!i || g_st_rows[i-1].sub != sub || !g_st_rows[i-1].group || !same_text(g_st_rows[i-1].group,group)) ? group : 0;
}

#define ST_WIDTH  575
#define ST_HEAD   36
#define ST_SUB_H  26     /* one of the sub-tabs in the column on the left */
#define ST_SIDE   96     /* that column */
#define ST_GROUP  24
#define ST_ROW    30
#define ST_FOOT   48
#define ST_PAD    14
#define ST_TAB_W  150
#define ST_TAB_H  26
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
    /* A toggle has only `up`: the whole control. track: a number's slider. All 0 for what is not on the sub-tab or scrolled away. */
    float row[ST_ROWS][4], down[ST_ROWS][4], up[ST_ROWS][4], track[ST_ROWS][4];
    float bar[4], thumb[4];             /* the scroll bar; 0 when everything fits */
    int open, shown;                    /* shown: the sub-tab */
    int scroll, scrolls;                /* rows scrolled away at the top, and how many can be */
} st_layout;

/* ST_RESTART rows: what dui.ini says now, and what it said when the game started. */
static u32 g_st_want[ST_ROWS], g_st_was[ST_ROWS];

/* Once, with dui.ini just read and the rows added: before an installer or a fault marker switches anything off. */
static void st_remember(void) { for (u32 i = 0; i < g_st_count; i++) g_st_want[i] = g_st_was[i] = *g_st_rows[i].value; }

static u32 *st_value(u32 i) { return g_st_rows[i].when == ST_RESTART ? &g_st_want[i] : g_st_rows[i].value; }
static int st_pending(u32 i) { return g_st_rows[i].when == ST_RESTART && g_st_want[i] != g_st_was[i]; }

/* The row of the feature that keeps row i from having an effect, or -1. now: go by what runs, not by dui.ini. */
static int st_blocker(u32 i, int now)
{
    for (const int *n = g_st_rows[i].needs; n;) {
        u32 k = 0;
        while (k < g_st_count && (const int *)g_st_rows[k].value != n) k++;
        if (k == g_st_count) return -1;
        if (!(now ? *g_st_rows[k].value : *st_value(k))) return (int)k;
        n = g_st_rows[k].needs;
    }
    return -1;
}

/* The module a row belongs to, or WF_NONE, when it stays off because it was made for another library version (version.h). */
static u32 st_misfit(u32 i)
{
    for (u32 m = 1; m < WF_COUNT; m++) {
        if (!g_modules[m] || library_fits(g_modules[m]->library)) continue;
        for (u32 k = 0; k < g_modules[m]->row_count; k++) if (g_modules[m]->rows[k].value == g_st_rows[i].value) return m;
    }
    return WF_NONE;
}
static void st_misfit_text(sbuf *b, u32 m)
{
    char name[32];
    sb_s(b,wd_up(name,sizeof name,g_feature_name[m])); sb_s(b," stays off: "); library_misfit_text(b,g_modules[m]->library); sb_s(b,".");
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

static float st_row_height(const st_layout *l, int sub, int i)
{ return st_px(l,ST_ROW)+(st_heading(sub,(u32)i) ? st_px(l,ST_GROUP) : 0); }

/* page: the native options page's rectangle, which ours covers and may outgrow; screen: the whole UI. The tab depends
 * on those alone, so it stays under the mouse when the page opens and closes. s: the wanted size, kept unless the page would
 * be wider than the screen or show hardly any rows. scroll: rows scrolled away, limited to what makes sense. */
static int st_arrange(st_layout *l, const float *page, const float *screen, float s, int open, int shown, int scroll)
{
    memset(l,0,sizeof *l);
    float sw = screen[2]-screen[0], sh = screen[3]-screen[1];
    if (!(s > 0) || !(sw > 0) || !(sh > 0)) return 0;
    float least = ST_TAB_H+8+ST_HEAD+ST_FOOT+ST_GROUP+ST_LEAST_ROWS*ST_ROW, side = ST_TAB_H+8+ST_HEAD+ST_FOOT+ST_SUBS*ST_SUB_H+14;
    if (least < side) least = side;
    if ((least+8)*s > sh) s = sh/(least+8);
    if (ST_WIDTH*s > sw) s = sw/ST_WIDTH;
    if (s < 0.5f) return 0;
    l->s = s; l->open = open; l->shown = shown;
    /* room for the longest sub-tab, whichever is shown */
    float height = 0;
    for (int k = 0; k < ST_SUBS; k++) {
        float used = 0;
        for (int n = 0, i; (i = st_row_of(k,n)) >= 0; n++) used += st_row_height(l,k,i);
        if (used > height) height = used;
    }
    float gap = st_px(l,4), tw = st_px(l,ST_TAB_W), th = st_px(l,ST_TAB_H);
    float h = height+st_px(l,ST_HEAD)+st_px(l,6)+st_px(l,ST_FOOT), most = snap(sh-th-gap-1);
    if (h > most) h = most;
    float right = page[2] < screen[2] ? page[2] : screen[2], top = page[1]-gap-th;
    if (right < screen[0]+tw) right = screen[0]+tw;
    if (top > screen[3]-h-gap-th) top = screen[3]-h-gap-th;   /* high enough for our page to fit under it */
    if (top < screen[1]) top = screen[1];               /* no room above: over the page's title line */
    right = snap(right); top = snap(top);
    wd_set(l->tab,right-tw,top,right,top+th);
    if (!open) return 1;

    float w = snap(ST_WIDTH*s), cx = (page[0]+page[2])/2;
    if (page[2]-page[0] > w) w = snap(page[2]-page[0]);
    if (w > sw) w = snap(sw);
    float x0 = snap(cx-w/2), y0 = snap(top+th+gap);
    if (x0+w > screen[2]) x0 = snap(screen[2]-w);
    if (x0 < screen[0]) x0 = snap(screen[0]);
    if (page[3]-y0 > h) h = snap(page[3]-y0);
    if (y0+h > screen[3]) h = snap(screen[3]-y0);
    wd_set(l->body,x0,y0,x0+w,y0+h);
    float y = y0+st_px(l,ST_HEAD), pad = st_px(l,ST_PAD), rh = st_px(l,ST_ROW), in = st_px(l,4), bw = st_px(l,26);
    float side_w = st_px(l,ST_SIDE), tall = st_px(l,ST_SUB_H);
    for (int i = 0; i < ST_SUBS; i++) {     /* COLORS a little apart: it is about several of the others */
        float at = y+in+(float)i*tall+(i >= ST_COLORS ? st_px(l,8) : 0);
        wd_set(l->sub[i],x0+in,at,x0+side_w,at+tall-snap(in/2));
    }
    y += st_px(l,6);
    /* Whole rows only. The last scroll position is the first from which the rest fits. */
    float room = y0+h-st_px(l,ST_FOOT)-y, total = 0, tail = 0;
    int count = 0;
    while (st_row_of(shown,count) >= 0) total += st_row_height(l,shown,st_row_of(shown,count)), count++;
    int last = count;
    while (last > 0 && tail+st_row_height(l,shown,st_row_of(shown,last-1)) <= room) { last--; tail += st_row_height(l,shown,st_row_of(shown,last)); }
    l->scrolls = last;
    l->scroll = scroll < 0 ? 0 : scroll > last ? last : scroll;
    float x1 = x0+w-pad, cw = st_px(l,ST_CONTROL)+w-st_px(l,ST_WIDTH), left = x0+side_w+pad, foot = y+room;
    if (cw > st_px(l,ST_CONTROL_MAX)) cw = st_px(l,ST_CONTROL_MAX);
    if (cw < st_px(l,ST_CONTROL)) cw = st_px(l,ST_CONTROL);
    if (last) {
        float width = st_px(l,ST_BAR_W), tall = snap(room-2*in), size = snap(tall*room/total);
        if (size < st_px(l,24)) size = st_px(l,24);
        wd_set(l->bar,x0+w-in-width,y+in,x0+w-in,y+in+tall);
        float at = snap(l->bar[1]+(tall-size)*(float)l->scroll/(float)last);
        wd_set(l->thumb,l->bar[0],at,l->bar[2],at+size);
        x1 = l->bar[0]-st_px(l,8);
    }
    for (int k = l->scroll; k < count; k++) {
        int i = st_row_of(shown,k);
        if (y+st_row_height(l,shown,i) > foot) break;
        if (st_heading(shown,(u32)i)) y += st_px(l,ST_GROUP);
        wd_set(l->row[i],left,y,x1,y+rh);
        if (g_st_rows[i].kind == ST_TOGGLE) wd_set(l->up[i],x1-cw,y+in,x1,y+rh-in);
        else if (g_st_rows[i].kind == ST_COLOR) {
            /* whole pixels per cell, so that all are the same size */
            float reset = x1-st_px(l,ST_RESET), cell = (float)(int)((reset-in-(x1-cw))/CO_COLUMNS), tall = (float)(int)((rh-in)/CO_SHADES);
            float top = y+(float)(int)((rh-tall*CO_SHADES)/2);
            wd_set(l->up[i],reset,y+in,x1,y+rh-in);
            wd_set(l->track[i],reset-in-cell*CO_COLUMNS,top,reset-in,top+tall*CO_SHADES);
        } else {
            wd_set(l->down[i],x1-cw,y+in,x1-cw+bw,y+rh-in);
            wd_set(l->up[i],x1-bw,y+in,x1,y+rh-in);
            if (st_slides(&g_st_rows[i])) wd_set(l->track[i],l->down[i][2]+in,y+in,l->up[i][0]-in,y+rh-in);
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
    wd_set(o,x,t[1],x+w,t[3]);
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
    if (wd_in(l->tab,x,y)) return ST_TAB;
    if (l->open) for (int i = 0; i < ST_SUBS; i++) if (wd_in(l->sub[i],x,y)) return ST_SUB0+i;
    if (l->open && wd_in(l->bar,x,y)) return ST_SCROLL;
    if (l->open) for (u32 i = 0; i < g_st_count; i++) {
        if (wd_in(l->down[i],x,y)) return ST_DOWN0+(int)i;
        if (wd_in(l->up[i],x,y)) return ST_UP0+(int)i;
        if (wd_in(l->track[i],x,y)) return ST_TRACK0+(int)i;
        if (g_st_rows[i].sub != l->shown && wd_in(l->row[i],x,y)) return ST_SUB0+g_st_rows[i].sub;     /* on START: to its sub-tab */
    }
    return ST_NONE;
}
static int st_over(const st_layout *l, float x, float y)
{ return wd_in(l->tab,x,y) || (l->open && wd_in(l->body,x,y)); }

static int st_row_at(const st_layout *l, float x, float y)
{
    if (l->open) for (u32 i = 0; i < g_st_count; i++) if (wd_in(l->row[i],x,y)) return (int)i;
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
static void st_hint(sbuf *b, int sub, int row, int unsaved)
{
    if (unsaved) { sb_s(b,"dui.ini could not be written: nothing is kept after the game closes."); return; }
    if (row < 0) {
        for (u32 i = 0; i < g_st_count; i++) if (st_pending(i)) {
            sb_s(b,"Saved to dui.ini. Changes marked AFTER RESTART apply when the game is next started."); return;
        }
        for (u32 m = 1; m < WF_COUNT; m++) if (g_modules[m] && !library_fits(g_modules[m]->library)) { st_misfit_text(b,m); return; }
        sb_s(b,sub == ST_START ? "Click a name for the rest of its settings. Changes are saved to dui.ini." :
             "Changes are saved to dui.ini. Event sounds and objective texts are set in that file."); return;
    }
    if (st_misfit((u32)row)) { st_misfit_text(b,st_misfit((u32)row)); return; }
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
{ pd_text(d,f,wd_align(f,r[0],r[2]-r[0],s,1),wd_base(f,r[1],r[3]),s,rgba); }

static void st_button(pdraw *d, const pf_size *f, const float *r, const char *s, float t, int lit, int hover, u32 rgba)
{
    pd_rect(d,r[0],r[1],r[2],r[3],lit ? GP_BLOCK_32 : WD_BG);
    wd_button(d,r[0],r[1],r[2],r[3],t,0);
    if (hover) wd_hover(d,r[0],r[1],r[2],r[3],t);
    st_text_c(d,f,r,s,hover ? WD_TEXT : rgba);   /* the wash swallows the muted colour */
}

#define ST_LATER "AFTER RESTART"
/* Where s has to go on in a second line to fit the width: the last space the first has room for. 0: it fits. */
static u32 st_break(const pf_size *f, char *s, float width)
{
    if (wd_text_w(f,s) <= width) return 0;
    u32 best = 0;
    for (u32 i = 1; s[i]; i++) {
        if (s[i] != ' ') continue;
        s[i] = 0;
        int fits = wd_text_w(f,s) <= width;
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
    pd_frame(d,x0,g[1],x1,g[3],t,off ? WD_OFF : WD_EDGE);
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
    st_button(d,small,up,"RESET",t,0,changed && hover == ST_UP0+(int)i,changed ? WD_TEXT : WD_OFF);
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
        pd_rect(d,b[0],b[1],b[2],b[1]+st_px(l,ST_HEAD),WD_BTN);
        pd_frame(d,b[0],b[1],b[2],b[3],t,WD_EDGE);
        pd_text(d,title,b[0]+pad,wd_base(title,b[1],b[1]+st_px(l,ST_HEAD)),"DOSTOYEVSKY UI",WD_TEXT);
        sbuf version = SBUF(64);
        sb_s(&version,WG_VERSION ", LIBRARY "); library_text(&version,WG_LIBRARY);
        wd_text_fit(d,small,b[2]-pad-wd_text_w(small,version.b),wd_base(small,b[1],b[1]+st_px(l,ST_HEAD)),version.b,(b[2]-b[0])/2,WD_TEXT);
        float column = l->sub[0][2]+pad/2;
        pd_rect(d,column,b[1]+st_px(l,ST_HEAD),column+t,b[3]-st_px(l,ST_FOOT),WD_LINE);
        for (int i = 0; i < ST_SUBS; i++)
            st_button(d,text,l->sub[i],g_st_subs[i],t,l->shown == i,hover == ST_SUB0+i,l->shown == i ? WD_TEXT : WD_MUTE);
        for (u32 i = 0; i < g_st_count; i++) {
            const st_row *r = &g_st_rows[i];
            const float *q = l->row[i];
            if (q[2] <= q[0]) continue;
            const char *heading = st_heading(l->shown,i);
            int there = r->sub != l->shown, large = r->main && !there;
            u32 v = *st_value(i);
            int off = st_misfit(i) || st_blocker(i,r->when == ST_LIVE) >= 0;
            if (heading) {
                pd_text(d,small,q[0],wd_base(small,q[1]-st_px(l,ST_GROUP-5),q[1]),heading,WD_MUTE);
                pd_rect(d,q[0],q[1]-t,q[2],q[1],WD_LINE);
            }
            if (large) pd_rect(d,q[0]-pad/4,q[1]+t,q[2],q[3]-t,WD_BTN);
            if ((int)i == row) pd_rect(d,q[0]-pad/4,q[1],q[2]+pad/4,q[3],WD_HEAD);
            const float *up = l->up[i], *down = l->down[i];
            int slides = st_slides(r);
            int color = r->kind == ST_COLOR;
            float room = (r->kind == ST_TOGGLE ? up[0] : color ? l->track[i][0] : down[0])-q[0]-pad-(slides || color ? st_px(l,ST_VALUE) : 0);
            /* as large with the mark as without it */
            const pf_size *font = large && wd_text_w(title,r->label)+wd_text_w(small,ST_LATER)+pad/2 <= room ? title : text;
            if (st_pending(i)) {
                float w = wd_text_w(small,ST_LATER);
                pd_text(d,small,q[0]+room-w,wd_base(small,q[1],q[3]),ST_LATER,GP_BLOCK_30);
                room -= w+pad/2;
            }
            wd_text_fit(d,font,q[0],wd_base(font,q[1],q[3]),r->label,room,off ? WD_OFF : WD_TEXT);
            if (there) {        /* which sub-tab has the rest of it */
                sbuf to = SBUF(24);
                sb_s(&to,g_st_subs[r->sub]); sb_s(&to," >");
                float w = wd_text_w(small,to.b);
                if (wd_text_w(text,r->label)+w+pad < room) pd_text(d,small,q[0]+room-w,wd_base(small,q[1],q[3]),to.b,(int)i == row ? WD_TEXT : WD_MUTE);
            }
            sbuf b2 = SBUF(24);
            st_value_text(&b2,i);
            if (r->kind == ST_TOGGLE) { st_button(d,text,up,b2.b,t,v != 0,hover == ST_UP0+(int)i,v ? WD_TEXT : WD_MUTE); continue; }
            if (color) { st_draw_color(d,l,i,v,hover,drag == ST_TRACK0+(int)i,drag_step,off); continue; }
            int choice = r->kind == ST_CHOICE;
            st_button(d,text,down,choice ? "<" : "-",t,0,hover == ST_DOWN0+(int)i,WD_TEXT);
            st_button(d,text,up,choice ? ">" : "+",t,0,hover == ST_UP0+(int)i,WD_TEXT);
            if (!slides) {
                float middle[4] = {down[2],q[1],up[0],q[3]};
                st_text_c(d,small,middle,b2.b,off ? WD_OFF : WD_TEXT);
                continue;
            }
            /* The slider: a groove, filled up to the knob, and the value left of the buttons. */
            int held = drag == ST_TRACK0+(int)i;
            u32 k = held ? drag_step : st_step_near(r,v);
            if (held) { sb_clear(&b2); st_number_text(&b2,r,st_step(r,k)); }
            wd_text_fit(d,value,down[0]-pad/2-wd_text_w(value,b2.b),wd_base(value,q[1],q[3]),b2.b,st_px(l,ST_VALUE),off ? WD_OFF : WD_TEXT);
            const float *g = l->track[i];
            float knob[4], mid = snap((g[1]+g[3])/2), thick = st_px(l,2);
            st_knob(l,i,k,knob);
            pd_rect(d,g[0],mid-thick,g[2],mid+thick,WD_BTN);
            pd_rect(d,g[0],mid-thick,knob[0],mid+thick,off ? WD_OFF : WD_TEXT);
            pd_rect(d,knob[0],knob[1],knob[2],knob[3],off ? WD_OFF : WD_TEXT);
            if (held || hover == ST_TRACK0+(int)i) wd_hover(d,knob[0],knob[1],knob[2],knob[3],t);
        }
        if (l->bar[2] > l->bar[0]) {
            pd_rect(d,l->bar[0],l->bar[1],l->bar[2],l->bar[3],WD_BTN);
            pd_rect(d,l->thumb[0],l->thumb[1],l->thumb[2],l->thumb[3],WD_EDGE);
            if (drag == ST_SCROLL || hover == ST_SCROLL) wd_hover(d,l->thumb[0],l->thumb[1],l->thumb[2],l->thumb[3],t);
        }
        float fy = b[3]-st_px(l,ST_FOOT);
        pd_rect(d,b[0]+pad,fy,b[2]-pad,fy+t,WD_LINE);
        sbuf hint = SBUF(160);
        st_hint(&hint,l->shown,row,unsaved);
        /* one line, or two */
        float width = b[2]-b[0]-2*pad, mid = snap((fy+b[3])/2), in = st_px(l,4);
        u32 cut = st_break(small,hint.b,width), color = unsaved ? WD_BAD : WD_TEXT;
        if (!cut) wd_text_fit(d,small,b[0]+pad,wd_base(small,fy,b[3]),hint.b,width,color);
        else {
            hint.b[cut] = 0;
            wd_text_fit(d,small,b[0]+pad,wd_base(small,fy+in,mid+in/2),hint.b,width,color);
            wd_text_fit(d,small,b[0]+pad,wd_base(small,mid-in/2,b[3]-in),hint.b+cut+1,width,color);
        }
    }
    st_button(d,text,l->tab,"DOSTOYEVSKY UI",t,l->open,hover == ST_TAB,WD_TEXT);
}

#endif
