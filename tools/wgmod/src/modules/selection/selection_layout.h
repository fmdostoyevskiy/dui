/* The selection panel ("Units, groups and airport tabs" design): layout, drawing and hit testing. Pure, so the host
 * test (tests/selection.c) renders the code the game runs; selection.h fills the model and acts on the clicks.
 *
 * Bottom up, in the design's pixels (373 wide): the tab bar UNITS / GROUPS / AIRPORT, the open tab's body, over that
 * SELECT ALL while only a part of the selection is picked. The small 3D button after UNITS is no tab: it turns the unit's
 * 3D view on and off, which stands over the airport or, with nothing open, over the bar (sl_view_room). The bar takes the place and the look of the game's own
 * HQ / CHAT / AIR COMM buttons.
 *   UNITS    one row per stack: status tile, health segments, stack size; left of them one block per unit type that
 *            spans its rows. Picked ones get a white edge, the rest fade. As tall as its stacks need: up to ten rows of
 *            full height, then thinner ones in the same room. Nothing for a single stack, the unit panel shows that.
 *   GROUPS   the control groups 1..9, 0: what is in each.
 *   AIRPORT  the game's own airport panel, in its own place right above the bar.
 * Colours are the game's olive HUD palette, as the unit panel's and the rail's (panel_layout.h); the status tiles are
 * the battlefield labels' (unit_tiles.h): the lock-on tile while a target is engaged, the fuel, repair and ammunition
 * tiles, yellow while being refilled. Requires panel.h and unit_tiles.h. */
#ifndef WGMOD_SELECTION_LAYOUT_H
#define WGMOD_SELECTION_LAYOUT_H

#define SL_WIDTH     373
#define SL_TAB_H     42      /* the game's own buttons, in the interface's units (373 of ours are 426 of them): height, */
#define SL_TAB_INSET 10      /* margin from the block's sides, */
#define SL_TAB_TOP   4       /* from the top of their row, */
#define SL_TAB_GAP   7       /* and gap, in the design's pixels */
#define SL_3D_W      40      /* the 3D button, narrower than the tabs */
#define SL_ALL_H     30
#define SL_PAD       8
#define SL_ROW       32
#define SL_ROW_TALL  46      /* a control group of more than one line of types */
#define SL_GAP       3
#define SL_TYPE_W    163
#define SL_ROWS      10      /* rows of full height; more share their room */
#define SL_MAX_ROWS  20      /* past these the last row says how many are left out */
#define SL_CARDS     40
#define SL_GROUPS    10
#define SL_GTYPES    10
#define SL_FADE      0.4f

enum { SL_UNITS_TAB, SL_GROUPS_TAB, SL_AIRPORT_TAB, SL_TABS };

/* A stack's one status, highest first. Combat replaces movement; the low warnings show while nothing else does. */
enum { SL_IDLE, SL_COMBAT, SL_SMOKE, SL_NO_FUEL, SL_REPAIR, SL_REARM, SL_REFUEL, SL_SUPPLY, SL_HUNT, SL_FAST, SL_LANDING,
       SL_MOVE, SL_REVERSE, SL_HOVER, SL_LANDED, SL_LOW_HEALTH, SL_LOW_FUEL, SL_LOW_AMMO, SL_STATES };
typedef struct {
    int state, ammo;          /* ammo: the label tile of the ammunition being refilled or low (3, 4, 5) */
    float aim;                /* SL_COMBAT: lr_lock_tile's */
    int flashing, dimmed;
} sl_status;

typedef struct {
    u32 stack;                /* the game's company id */
    int type, size, on;
    float hp, hp_max;         /* of its worst unit; hp_max 0: unknown */
    sl_status status;
} sl_card;
typedef struct { char name[64]; u32 icon; int first, cards, size, on, any; } sl_type;
typedef struct { char name[64]; u32 icon; int size; } sl_group_type;
typedef struct { sl_group_type type[SL_GTYPES]; int types, size, active; } sl_group;
typedef struct {
    int tab, airport;         /* airport: the player has one, so its tab can open */
    int cards, size, partial; /* size: vehicles in the whole selection; partial: only some of it is picked */
    int more;                 /* stacks past SL_CARDS */
    int types;
    int view;                 /* the 3D button is on */
    float view_w, view_h;     /* the 3D view's size on screen; 0 while there is none to show */
    float airport_top;        /* the open airport panel's top on screen; 0 while it is closed */
    sl_card card[SL_CARDS];   /* a type's stacks next to each other */
    sl_type type[SL_CARDS];
    sl_group group[SL_GROUPS];   /* in key order: 1..9, 0 */
} sl_model;

enum { SL_NONE, SL_TAB0, SL_ALL = SL_TAB0+SL_TABS, SL_3D, SL_CARD0, SL_TYPE0 = SL_CARD0+SL_CARDS, SL_GROUP0 = SL_TYPE0+SL_CARDS,
       SL_HITS = SL_GROUP0+SL_GROUPS };
typedef struct {
    float s, x0, x1;
    int rows, shown, tab;     /* UNITS: rows laid out, stacks shown */
    float tabs[SL_TABS][4], button[4], all[4], body[4];   /* x1 <= x0: not there; button: 3D */
    float view[4], view_at[4];   /* the 3D view's ground, and the view itself in it */
    float card[SL_CARDS][4], type[SL_CARDS][4], group[SL_GROUPS][4], rest[4];
} sl_layout;

static float sl_px(const sl_layout *l, float v) { float p = snap(v*l->s); return p < 1 ? 1 : p; }

/* Whether the UNITS tab has something to pick from: not when all of the selection is one stack. */
static int sl_choice(const sl_model *m) { return m->cards+m->more > 1 || (m->cards && m->partial); }

/* Whether the 3D view may show: over the airport, or where the UNITS tab has no list. Never with a list of units or groups. */
static int sl_view_room(const sl_model *m)
{ return m->tab == SL_AIRPORT_TAB || (m->tab == SL_UNITS_TAB && !sl_choice(m)); }

/* x0: the panel's left edge; bar: the rectangle the three tabs share; s: screen pixels per design pixel. */
static void sl_arrange(sl_layout *l, float x0, const float *bar, float s, const sl_model *m)
{
    memset(l,0,sizeof *l);
    l->s = s; l->tab = m->tab;
    x0 = snap(x0);
    float x1 = l->x0 = x0, gap = sl_px(l,SL_GAP), pad = sl_px(l,SL_PAD), tabgap = sl_px(l,SL_TAB_GAP), all_gap = sl_px(l,2);
    x1 = l->x1 = x0+snap(SL_WIDTH*s);
    float b0 = snap(bar[0]), b1 = snap(bar[2]), small = sl_px(l,SL_3D_W);
    float width = (b1-b0-small-3*tabgap)/3, top = snap(bar[1])-gap;
    for (int i = 0; i < SL_TABS; i++) {
        float x = snap(b0+i*(width+tabgap)+(i ? small+tabgap : 0));
        pl_set(l->tabs[i],x,snap(bar[1]),i == SL_TABS-1 ? b1 : snap(x+width),snap(bar[3]));
    }
    pl_set(l->button,snap(l->tabs[0][2]+tabgap),snap(bar[1]),snap(l->tabs[1][0]-tabgap),snap(bar[3]));
    float ix0 = x0+pad, ix1 = x1-pad;
    if (m->tab == SL_UNITS_TAB && sl_choice(m)) {
        int all = m->cards+m->more;
        l->rows = all > SL_MAX_ROWS ? SL_MAX_ROWS : all;
        l->shown = all > SL_MAX_ROWS ? SL_MAX_ROWS-1 : m->cards;
        int full = l->rows < SL_ROWS ? l->rows : SL_ROWS;
        float room = sl_px(l,SL_ROW)*full+gap*(full-1);
        if (l->rows > SL_ROWS) gap = sl_px(l,2);
        float y0 = top-pad-room, split = ix0+sl_px(l,SL_TYPE_W);
        pl_set(l->body,x0,y0-pad,x1,top);
#define SL_Y0(i) snap(y0+(i)*(room+gap)/l->rows)
#define SL_Y1(i) (SL_Y0((i)+1)-gap)
        for (int i = 0; i < l->shown; i++) pl_set(l->card[i],split+gap,SL_Y0(i),ix1,SL_Y1(i));
        for (int t = 0; t < m->types; t++) {
            int a = m->type[t].first, b = a+m->type[t].cards;
            if (b > l->shown) b = l->shown;
            if (a < b) pl_set(l->type[t],ix0,SL_Y0(a),split,SL_Y1(b-1));
        }
        if (l->shown < all) pl_set(l->rest,ix0,SL_Y0(l->shown),ix1,SL_Y1(l->shown));
        if (m->partial) pl_set(l->all,x0,l->body[1]-all_gap-sl_px(l,SL_ALL_H),x1,l->body[1]-all_gap);
#undef SL_Y0
#undef SL_Y1
    } else if (m->tab == SL_GROUPS_TAB) {
        float y = top-pad;
        for (int i = SL_GROUPS-1; i >= 0; i--) {
            float h = sl_px(l,m->group[i].types > 5 ? SL_ROW_TALL : SL_ROW);
            pl_set(l->group[i],ix0,y-h,ix1,y);
            y -= h+(i ? gap : 0);
        }
        pl_set(l->body,x0,y-pad,x1,top);
    }
    if (m->view_w > 0 && m->view_h > 0 && sl_view_room(m)) {
        /* the game's widget keeps its own size */
        float y1 = m->tab == SL_AIRPORT_TAB && m->airport_top > 0 ? snap(m->airport_top)-all_gap : top;
        float edge = sl_px(l,1), in = sl_px(l,4), w = snap(m->view_w), h = snap(m->view_h), y0 = y1-h-2*in;
        if (y0 < 0) y0 = 0;
        float box = w+2*edge > x1-x0 ? w+2*edge : x1-x0, x = snap(x0+(box-w)/2);
        pl_set(l->view,x0,y0,x0+box,y0+h+2*in);
        pl_set(l->view_at,x,y0+in,x+w,y0+in+h);
    }
}

static int sl_hit(const sl_layout *l, const sl_model *m, float x, float y)
{
    for (int i = 0; i < SL_TABS; i++)
        if (pl_in(l->tabs[i],x,y)) return i == SL_AIRPORT_TAB && !m->airport ? SL_NONE : SL_TAB0+i;
    if (pl_in(l->button,x,y)) return SL_3D;
    if (pl_in(l->all,x,y)) return SL_ALL;
    for (int i = 0; i < l->shown; i++) if (pl_in(l->card[i],x,y)) return SL_CARD0+i;
    if (l->tab == SL_UNITS_TAB) for (int t = 0; t < m->types; t++) if (pl_in(l->type[t],x,y)) return SL_TYPE0+t;
    if (l->tab == SL_GROUPS_TAB)
        for (int i = 0; i < SL_GROUPS; i++) if (m->group[i].types && pl_in(l->group[i],x,y)) return SL_GROUP0+i;
    return SL_NONE;
}

/* The panel's own ground, where a click must not reach the battlefield. */
static int sl_over(const sl_layout *l, float x, float y)
{
    for (int i = 0; i < SL_TABS; i++) if (pl_in(l->tabs[i],x,y)) return 1;
    return pl_in(l->button,x,y) || pl_in(l->body,x,y) || pl_in(l->all,x,y) || pl_in(l->view,x,y);
}

/* ---- picking (pure: selection.h works on these flags) ---- */

/* Tab: the stack to pick alone next, from top to bottom (dir 1) or up (-1), past the end again from the other one.
 * With none or several picked it starts at the first (last) picked one, or at the top (bottom). -1: no stacks. */
static int sl_next_card(const sl_model *m, int dir)
{
    int first = -1, last = -1, n = 0;
    for (int i = 0; i < m->cards; i++) if (m->card[i].on) { if (first < 0) first = i; last = i; n++; }
    if (!m->cards) return -1;
    if (n == 1) return (first+dir+m->cards)%m->cards;
    return dir > 0 ? (first < 0 ? 0 : first) : (last < 0 ? m->cards-1 : last);
}

/* What the panel shows picked once a card or a type was clicked. add (Shift): it joins the picked ones, or leaves them;
 * the last one stays. Returns whether a stack is picked. */
static void sl_pick(sl_model *m, int hit, int add)
{
    int any = 0;
    u8 on[SL_CARDS], old_all = 1;
#define SL_HIT_HAS(i) (hit >= SL_TYPE0 ? m->card[i].type == hit-SL_TYPE0 : (i) == hit-SL_CARD0)
    for (int i = 0; i < m->cards; i++) if (SL_HIT_HAS(i)) old_all &= m->card[i].on != 0;
    for (int i = 0; i < m->cards; i++) {
        on[i] = SL_HIT_HAS(i) ? !add || !old_all : add && m->card[i].on;
        any |= on[i];
    }
#undef SL_HIT_HAS
    if (any) for (int i = 0; i < m->cards; i++) m->card[i].on = on[i];
}

/* ---- drawing ---- */

/* The baseline that puts capitals and digits in the middle of y0..y1. The unit panel's pl_base goes by the font's whole
 * ascent, which leaves room for accents, so its text stands about 3 px lower at this size. */
static float sl_base(const pf_size *f, float y0, float y1)
{
    const pf_glyph *h = pf_glyph_for(f,'H');
    return snap((y0+y1)/2-(h->y+h->h/2.0f));
}

/* A stroke from a to b, w wide, square ends. */
static void sl_stroke(pdraw *d, float ax, float ay, float bx, float by, float w, u32 rgba)
{
    float dx = bx-ax, dy = by-ay, l = wg_sqrt(dx*dx+dy*dy);
    if (!(l > 0)) return;
    float k = w/2/l, nx = -dy*k, ny = dx*k;
    float q[4][2] = {{ax+nx,ay+ny},{bx+nx,by+ny},{bx-nx,by-ny},{ax-nx,ay-ny}};
    lr_convex(d,q,4,rgba);
}

/* Two strokes meeting at b, their edges carried on to one point: square ends would leave a notch in the tip. */
static void sl_corner(pdraw *d, float ax, float ay, float bx, float by, float cx, float cy, float w, u32 rgba)
{
    float ux = bx-ax, uy = by-ay, vx = cx-bx, vy = cy-by, lu = wg_sqrt(ux*ux+uy*uy), lv = wg_sqrt(vx*vx+vy*vy);
    if (!(lu > 0) || !(lv > 0)) return;
    float h = w/2, px = -uy/lu*h, py = ux/lu*h, qx = -vy/lv*h, qy = vx/lv*h, k = 1+(px*qx+py*qy)/(h*h);
    if (!(k > 0.1f)) { sl_stroke(d,ax,ay,bx,by,w,rgba); sl_stroke(d,bx,by,cx,cy,w,rgba); return; }   /* nearly turns back */
    float mx = (px+qx)/k, my = (py+qy)/k;
    float a[4][2] = {{ax+px,ay+py},{bx+mx,by+my},{bx-mx,by-my},{ax-px,ay-py}};
    float c[4][2] = {{bx+mx,by+my},{cx+qx,cy+qy},{cx-qx,cy-qy},{bx-mx,by-my}};
    lr_convex(d,a,4,rgba);
    lr_convex(d,c,4,rgba);
}

/* The movement glyphs of the design, on its 20-unit grid: strokes, discs and boxes in the lock-on tile's dark tile. */
typedef struct { signed char kind; float a, b, c, d; } sl_part;
/* kind 1: stroke a,b-c,d, joined to the next one if that starts at c,d; 2: disc at a,b radii c..d; 3: box */
static const sl_part *sl_glyph(int state)
{
    static const sl_part smoke[] = {{2,6,12,0,4},{2,10.5f,8.5f,0,5},{2,14.6f,11.6f,0,4.4f},{3,6,10,14.6f,16},{0,0,0,0,0}};
    static const sl_part hunt[] = {{2,5.5f,10,2.9f,5.1f},{1,5.5f,3,5.5f,6},{1,5.5f,14,5.5f,17},{1,13,4,19,10},{1,19,10,13,16},{0,0,0,0,0}};
    static const sl_part fast[] = {{1,3,4,9,10},{1,9,10,3,16},{1,11,4,17,10},{1,17,10,11,16},{0,0,0,0,0}};
    static const sl_part move[] = {{1,7,4,13,10},{1,13,10,7,16},{0,0,0,0,0}};
    static const sl_part reverse[] = {{1,11,4,5,10},{1,5,10,11,16},{1,16,4,16,16},{0,0,0,0,0}};
    static const sl_part landing[] = {{1,2,18,18,18},{1,10,2,10,13},{1,5,8.5f,10,13.5f},{1,10,13.5f,15,8.5f},{0,0,0,0,0}};
    static const sl_part hover[] = {{1,2,3,18,3},{1,10,3,10,7},{2,8.5f,10,0,3.8f},{2,11.5f,10,0,3.8f},
                                    {1,6,15,3,19},{1,10,15.5f,10,19.5f},{1,14,15,17,19},{0,0,0,0,0}};
    static const sl_part landed[] = {{1,2,4,18,4},{1,10,4,10,9},{2,8.5f,12.5f,0,3.8f},{2,11.5f,12.5f,0,3.8f},{1,2,17.5f,18,17.5f},{0,0,0,0,0}};
    switch (state) {
    case SL_SMOKE: return smoke;
    case SL_HUNT: return hunt;
    case SL_FAST: return fast;
    case SL_MOVE: return move;
    case SL_REVERSE: return reverse;
    case SL_LANDING: return landing;
    case SL_HOVER: return hover;
    case SL_LANDED: return landed;
    default: return 0;
    }
}

static void sl_status_tile(pdraw *d, float x, float y, float sz, const sl_status *st, float u, float fade)
{
    switch (st->state) {
    case SL_COMBAT: lr_lock_tile(d,x,y,sz,st->aim,st->flashing,st->dimmed || fade < 1,u); return;
    case SL_NO_FUEL: case SL_LOW_FUEL: lr_tile(d,x,y,sz,0,0); return;
    case SL_LOW_HEALTH: lr_tile(d,x,y,sz,1,0); return;
    case SL_LOW_AMMO: lr_tile(d,x,y,sz,(u32)st->ammo,0); return;
    case SL_REFUEL: lr_tile(d,x,y,sz,0,1); return;
    case SL_REPAIR: lr_tile(d,x,y,sz,1,1); return;
    case SL_REARM: lr_tile(d,x,y,sz,(u32)st->ammo,1); return;
    case SL_SUPPLY: lr_tile(d,x,y,sz,6,1); return;
    default: break;
    }
    pd_rect(d,x,y,x+sz,y+sz,GP_BLOCK_10);
    const sl_part *p = sl_glyph(st->state);
    if (!p) return;
    pd_frame(d,x,y,x+sz,y+sz,1,GP_TEXT_4);
    float g = sz*0.8f/20, ox = x+sz*0.1f, oy = y+sz*0.1f, w = lr_px(2.2f*g);
    for (; p->kind; p++) {
        if (p->kind == 1 && p[1].kind == 1 && p[1].a == p->c && p[1].b == p->d) {
            sl_corner(d,ox+p->a*g,oy+p->b*g,ox+p->c*g,oy+p->d*g,ox+p[1].c*g,oy+p[1].d*g,w,GP_LINE_1);
            p++;
        } else if (p->kind == 1) sl_stroke(d,ox+p->a*g,oy+p->b*g,ox+p->c*g,oy+p->d*g,w,GP_LINE_1);
        else if (p->kind == 2) lr_arc(d,ox+p->a*g,oy+p->b*g,p->c*g,p->d*g,0,1,GP_LINE_1);
        else pd_rect(d,snap(ox+p->a*g),snap(oy+p->b*g),snap(ox+p->c*g),snap(oy+p->d*g),GP_LINE_1);
    }
}

static u32 sl_health_colour(float fraction)   /* the unit panel's (pl_chip) */
{ return fraction >= 0.95f ? PX_MUTE : fraction >= 0.7f ? PX_TEXT : fraction >= 0.4f ? PX_AMBER : PX_CRIT; }

/* A unit type's symbol centred in x0..x1; without one, its name's first letters. */
static void sl_symbol(pdraw *d, const pf_size *f, u32 icon, const char *name, float x0, float x1, float y0, float y1,
                      float maxw, float maxh, float fade)
{
    u32 at = g_pi_n;
    float w = pd_weapon_icon(icon,x0,y0,y1,maxw,maxh,lr_fade(GP_LINE_1,fade));
    if (w > 0) {
        float dx = snap((x1-x0-w)/2);
        g_pi[at].r[0] += dx; g_pi[at].r[2] += dx;
        return;
    }
    char s[4] = {0};
    for (int i = 0; i < 3 && name[i] > ' ' && name[i] < 127; i++) s[i] = name[i];
    pd_text(d,f,snap((x0+x1-pl_text_w(f,s))/2),sl_base(f,y0,y1),s,lr_fade(PL_MUTE,fade));
}

static void sl_centre(pdraw *d, const pf_size *f, const float *r, const char *s, u32 ink)
{
    float w = pl_text_w(f,s), room = r[2]-r[0];
    pl_text_fit(d,f,w < room ? snap((r[0]+r[2]-w)/2) : r[0],sl_base(f,r[1],r[3]),s,room,ink);
}

static void sl_count(sbuf *b, int n) { sb_clear(b); sb_s(b,"x"); sb_i(b,n); }

static void sl_edge(pdraw *d, const float *r, float t, u32 ink) { pd_frame(d,r[0],r[1],r[2],r[3],t,ink); }
static void sl_fill(pdraw *d, const float *r, u32 ink) { pd_rect(d,r[0],r[1],r[2],r[3],ink); }

static void sl_draw_units(pdraw *d, const sl_layout *l, const sl_model *m)
{
    float t = sl_px(l,1), t2 = sl_px(l,2), pad = sl_px(l,4);
    float row = l->card[0][3]-l->card[0][1];
    const pf_size *name = pf_pick(13*l->s), *count = pf_num(pf_pick(17*l->s)), *stack = pf_num(pf_pick((row < 22*l->s ? 10 : 14)*l->s));
    sbuf b = SBUF(160);
    for (int i = 0; i < m->types; i++) {
        const sl_type *g = &m->type[i];
        const float *r = l->type[i];
        if (r[2] <= r[0]) continue;
        int picked = m->partial && g->on;
        float fade = g->on || g->any ? 1 : SL_FADE, bar = sl_px(l,3), sx = r[0]+bar+sl_px(l,46), h = r[3]-r[1];
        sl_fill(d,r,lr_fade(PX_BLOCK,fade));
        pd_rect(d,r[0],r[1],r[0]+bar,r[3],picked ? PX_NAME : lr_fade(PL_EDGE,fade));
        if (picked) sl_edge(d,r,t2,PX_NAME);
        float maxh = h-2*t2 < 26*l->s ? h-2*t2 : 26*l->s;
        sl_symbol(d,name,g->icon,g->name,r[0]+bar,sx,r[1],r[3],sl_px(l,36),maxh,fade);
        float line = r[3];
        int many = g->cards > 1 && h > 40*l->s;
        if (many) line = snap((r[1]+r[3])/2);
        pl_text_fit(d,name,sx+t,sl_base(name,many ? line-sl_px(l,18) : r[1],line),g->name,r[2]-sx-pad,lr_fade(PX_NAME,fade));
        if (many) {
            sl_count(&b,g->size);
            pd_text(d,count,sx+t,sl_base(count,line,line+sl_px(l,24)),b.b,lr_fade(PL_TEXT,fade));
        }
    }
    for (int i = 0; i < l->shown; i++) {
        const sl_card *c = &m->card[i];
        const float *r = l->card[i];
        float fade = c->on ? 1 : SL_FADE, h = r[3]-r[1];
        sl_fill(d,r,lr_fade(PX_BLOCK,fade));
        float sz = h-2*t2, sw = sl_px(l,18), x = r[0]+t2+sz+pad, x1 = r[2]-t2-sw-pad;
        sl_status_tile(d,r[0]+t2,r[1]+t2,sz,&c->status,l->s,fade);
        pd_rect(d,r[2]-t2-sw,r[1]+t2,r[2]-t2,r[3]-t2,lr_fade(PL_HEAD,fade));
        sb_clear(&b); sb_i(&b,c->size);
        float box[4] = {r[2]-t2-sw,r[1],r[2]-t2,r[3]};
        sl_centre(d,stack,box,b.b,lr_fade(PX_NAME,fade));
        if (c->hp_max > 0) {
            int segs = pl_hp_segs(c->hp_max,x1-x);
            float ph = snap(h*12/32), y = snap((r[1]+r[3]-ph)/2), gap = segs*3*t <= x1-x ? t : 0;
            pl_seg_bar(d,x,y,x1,y+ph,c->hp,c->hp_max,segs,gap,lr_fade(sl_health_colour(c->hp/c->hp_max),fade),
                       lr_fade(PX_TRACK,fade));
        }
        if (m->partial && c->on) sl_edge(d,r,t2,PX_NAME);
        else sl_edge(d,r,t,lr_fade(PL_LINE,fade));
    }
    if (l->rest[2] > l->rest[0]) {
        sb_clear(&b); sb_s(&b,"+"); sb_i(&b,m->cards+m->more-l->shown); sb_s(&b," MORE");
        /* Tab can pick a stack past the rows: this row names it then */
        int at = -1, on = 0;
        for (int i = 0; i < m->cards; i++) if (m->card[i].on) { at = i; on++; }
        if (on == 1 && at >= l->shown) { sb_s(&b,": "); sb_s(&b,m->type[m->card[at].type].name); sl_edge(d,l->rest,t2,PX_NAME); }
        sl_centre(d,name,l->rest,b.b,on == 1 && at >= l->shown ? PX_NAME : PL_MUTE);
    }
}

static void sl_draw_groups(pdraw *d, const sl_layout *l, const sl_model *m)
{
    const pf_size *key = pf_pick(15*l->s), *name = pf_pick(13*l->s), *num = pf_num(pf_pick(14*l->s));
    float t = sl_px(l,1), t2 = sl_px(l,2), keyw = sl_px(l,24), pad = sl_px(l,6), symw = sl_px(l,30), symh = sl_px(l,19);
    sbuf b = SBUF(160);
    for (int i = 0; i < SL_GROUPS; i++) {
        const sl_group *g = &m->group[i];
        const float *r = l->group[i];
        float kr[4] = {r[0],r[1],r[0]+keyw,r[3]};
        sl_fill(d,r,g->types ? PX_BLOCK : PL_HEAD);
        if (g->types) sl_fill(d,kr,PL_HEAD);
        char k[2] = {(char)('0'+(i+1)%10),0};
        sl_centre(d,key,kr,k,g->types ? PX_NAME : PL_MUTE);
        if (!g->types) { pd_text(d,name,kr[2]+pad,sl_base(name,r[1],r[3]),"EMPTY",PL_MUTE); continue; }
        sl_count(&b,g->size);
        float right = pd_text_r(d,num,r[2]-pad,sl_base(num,r[1],r[3]),b.b,PL_TEXT)-pad, x = kr[2]+pad;
        if (g->types == 1) {
            sl_symbol(d,name,g->type[0].icon,g->type[0].name,x,x+symw,r[1],r[3],symw,symh,1);
            pl_text_fit(d,name,x+symw+pad,sl_base(name,r[1],r[3]),g->type[0].name,right-x-symw-pad,PX_NAME);
        } else {
            /* the count column keeps a fixed width, so the grid lines up from group to group */
            float cell = (r[2]-pad-sl_px(l,34)-x)/5;
            int lines = g->types > 5 ? 2 : 1;
            float h = (r[3]-r[1]-2*t2)/lines;
            for (int k2 = 0; k2 < g->types; k2++) {
                float cx = snap(x+(k2%5)*cell), y0 = snap(r[1]+t2+(k2/5)*h), y1 = snap(y0+h);
                float sw = sl_px(l,27);
                sl_symbol(d,name,g->type[k2].icon,g->type[k2].name,cx,cx+sw,y0,y1,sw,y1-y0 < symh ? y1-y0 : symh,1);
                sb_clear(&b); sb_i(&b,g->type[k2].size);
                pd_text(d,num,cx+sw+sl_px(l,3),sl_base(num,y0,y1),b.b,PL_TEXT);
            }
        }
        sl_edge(d,r,g->active ? t2 : t,g->active ? PX_NAME : PL_LINE);
    }
}

/* The game's buttons: olive with a light edge; one that is on white and black; one that cannot be used grey. */
static void sl_draw_button(pdraw *d, const pf_size *f, const float *r, const char *s, int on, int off, float t)
{
    sl_fill(d,r,off ? PL_OFF : on ? GP_BLOCK_2 : PL_BTN);
    sl_edge(d,r,on && !off ? 2*t : t,on || off ? GP_LINE_2 : PL_BTN_EDGE);
    sl_centre(d,f,r,s,off ? PL_OFF_T : on ? GP_TEXT_1 : PL_TEXT);
}

/* The model's symbols are queued on g_pi; the caller flushes them after the batch, and draws the 3D view last. */
static void sl_draw(pdraw *d, const sl_layout *l, const sl_model *m, int hover)
{
    static const char *const tab[SL_TABS] = {"UNITS","GROUPS","AIRPORT"};
    const pf_size *f = pf_pick(14*l->s);
    float t = sl_px(l,1);
    d->s = l->s;
    if (l->body[2] > l->body[0]) {
        sl_fill(d,l->body,PL_BG);
        sl_edge(d,l->body,t,PL_EDGE);
        if (m->tab == SL_UNITS_TAB) sl_draw_units(d,l,m); else sl_draw_groups(d,l,m);
    }
    if (l->all[2] > l->all[0]) {
        sbuf b = SBUF(160);
        sb_s(&b,"SELECT ALL - "); sb_i(&b,m->size);
        sl_fill(d,l->all,PL_BG);
        sl_edge(d,l->all,t,PL_EDGE);
        sl_centre(d,f,l->all,b.b,PX_NAME);
    }
    if (l->view[2] > l->view[0]) { sl_fill(d,l->view,PL_BG); sl_edge(d,l->view,t,PL_EDGE); }
    for (int i = 0; i < SL_TABS; i++)
        sl_draw_button(d,f,l->tabs[i],tab[i],m->tab == i,i == SL_AIRPORT_TAB && !m->airport,t);
    sl_draw_button(d,f,l->button,"3D",m->view,0,t);
    const float *h = hover >= SL_TAB0 && hover < SL_ALL ? l->tabs[hover-SL_TAB0] : hover == SL_ALL ? l->all :
        hover == SL_3D ? l->button :
        hover >= SL_GROUP0 && hover < SL_HITS ? l->group[hover-SL_GROUP0] : hover >= SL_TYPE0 && hover < SL_GROUP0 ?
        l->type[hover-SL_TYPE0] : hover >= SL_CARD0 && hover < SL_TYPE0 ? l->card[hover-SL_CARD0] : 0;
    if (h && h[2] > h[0]) pl_hover(d,h[0],h[1],h[2],h[3],t);
}

#endif
