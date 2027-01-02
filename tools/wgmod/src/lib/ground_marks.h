/* Service: marks on the ground that several modules share a frame for: lines and rings made of strips, and captions.
 *
 * Some 30 times a second, and as soon as something marked has moved, the frame is laid out anew: each module adds its strips and
 * captions in its turn (WH_GROUND_FILL), with one budget of room and of terrain heights. It is published as values only,
 * through a try-lock exchange, and the renderer draws the newest copy it got. No game pointer crosses threads and nothing is
 * written to game memory.
 *
 * Between two refreshes the renderer moves what belongs to a unit along with it (gm_bind, glide.h): a line's first leg runs
 * from where the unit is shown in this very frame, rings on a unit go with it. A flying unit's line starts at the unit and
 * comes down to the ground ahead of it (gm_fly). Edges are soft (world_draw.h). Requires base.h. */
#ifndef WGMOD_GROUND_MARKS_H
#define WGMOD_GROUND_MARKS_H

#include "lib/text.h"
#include "lib/unit_orders.h"
#include "lib/battlefield.h"
#include "lib/glide.h"
#include "lib/game_clock.h"

/* The match a refresh is for: its world, the local player and that player's team. cursor: as for world_tick_fn. */
typedef struct { void *cursor; const u8 *world, *player; u32 team, tick; } gm_round;
typedef struct gm_frame gm_frame;
typedef void (*ground_fill_fn)(gm_frame *f, const gm_round *round);
typedef void (*ground_step_fn)(long long now);     /* gm_step for everything of its own that the last refresh bound marks to */
typedef void (*ground_over_fn)(void);              /* the match is over, or the scale of distances changed: forget its units */
/* Where the modules stand. What is filled in first has the room first, and lies on top. */
enum { GROUND_ORDERS = 0, GROUND_ARTILLERY = 10 };

#define GM_MAX_SAMPLES    2048    /* left/right pairs of a strip */
#define GM_MAX_STRIPS     4096
#define GM_MAX_POINTS     131072
#define GM_MAX_TEXTS      64      /* captions */
#define GM_MAX_FOLLOW     1024    /* things of a frame that move */
#define GM_MAX_LAYERS     WG_HANDLERS
#define GM_MAX_AIMS       64      /* targets that do */
#define GM_PERIOD_MS      33      /* between two refreshes */
#define GM_PROBE_US       4000    /* between two looks at whether something has moved ... */
#define GM_STEP_US        10000   /* ... which brings the next refresh forward, to this long after the last */
#define GM_EXPIRY_MS      1000    /* the renderer drops a frame this old */
#define GM_QUERIES        384     /* new terrain heights per refresh; the rest come from the cache */
#define GM_CACHE_BITS     16
#define GM_CACHE          (1u << GM_CACHE_BITS)
#define GM_CACHE_M        2.0f    /* height cache cell */
#define GM_FLY_SLOPE      6.0f    /* a flying unit's line is on the ground this many times its height ahead */
#define GM_TEXT_LIFT      21.0f   /* native units over the ground: over every layer of a marker */

/* Kept from what a module lays out with gm_spare_room, as orders does for units that are not selected: a whole army on the
 * move cannot starve what matters more, or the modules after it, of room or of terrain heights. Half of the room is kept
 * from all that a module lays out while others are still to come. */
#define GM_SPARE_STRIPS   512
#define GM_SPARE_POINTS   16384
#define GM_SPARE_QUERIES  96

/* Share of its camera distance each drawn vertex moves toward the eye (view.h). Along the eye's ray it stays on the
 * same pixel, only nearer in depth: zoomed out, the game draws coarser terrain that rises above the true ground by
 * more than the fixed 26-unit lift, and covered stretches of a ribbon looked like dashes. */
#define GM_PULL           0.01f
#define GM_PULL_FAR_M     1500.0f /* beyond this the share grows with the distance, up to twice */

#define GM_MAX_ZOOM       12.0f

/* Point states: bits 0-7 are 1 when the ground height is known (as LoS points' state 1), bits 8-15
 * the vertex alpha when GM_POINT_ALPHA is set (otherwise the strip's), and GM_POINT_GAP leaves out the quad from this
 * left/right pair to the next. */
#define GM_POINT_ALPHA    0x01000000u
#define GM_POINT_GAP      0x02000000u

#define GM_TALL_MAX         2.0f
#define GM_TEXT_PX          18       /* the captions' least height at 100 % size and scaling */
#define GM_TEXT_STEPS       20       /* 1.15^20 = 16 */

/* A strip's left/right pairs are as of the refresh. from, to: the gm_follow (number + 1, 0 none) its start and its end move with.
 * lead: how many pairs its first, straight leg has; 0: no line but a thing that moves as a whole, with `to`. half, px: a line's
 * half width in world units, and its least in pixels; 0: what the pairs say. air: its start is as high as `from`. */
typedef struct { u32 start, pairs, colour, lead; float half, px; unsigned short from, to; u8 air, caps; } gm_strip;
typedef struct { wg_glide way; float base[2]; } gm_follow;      /* base: where it was when the strips were laid out */
/* A module's strips and captions: from where the layer before it ends up to here. */
typedef struct { u32 feature, strips, texts; } gm_layer;
typedef struct { u32 tick, strips, next, sequence, texts, follows, layers; gm_layer layer[GM_MAX_LAYERS]; } gm_header;
/* How a caption is sized. base: world units per layout unit (the layout is the 14 px font's) before it grows; size: percent, in
 * base already; scaling: percent of the growth that it takes to stay readable, 0 leaves it a fixed size on the ground.
 * edge: how far from the marker's centre the text starts, which its growth leaves alone. */
typedef struct { float at[3], axes[4], base, edge; u32 size, scaling; } gm_caption;
/* px, tall: what c was laid out with (gm_caption_fit). */
typedef struct { world_overlay_point c[4]; u32 plate, to, rgb[3]; char s[24]; u8 colour[24]; float px, tall; gm_caption fit; } gm_text;
struct gm_frame {
    gm_header h;
    gm_strip strip[GM_MAX_STRIPS];
    world_overlay_point p[GM_MAX_POINTS];    /* each strip: left/right pairs, state 1 = drawable */
    gm_text text[GM_MAX_TEXTS];
    gm_follow follow[GM_MAX_FOLLOW];
};
static gm_frame g_gm_work, g_gm_published, g_gm_render;
static volatile u32 g_gm_exchange;
static u32 g_gm_sequence, g_gm_last;
static struct { wg_glider glide; u32 refresh; } g_gm_aim[GM_MAX_AIMS];   /* in use: of the last refresh */
static u32 g_gm_refresh;
static long long g_gm_now;             /* this refresh's moment */

typedef struct { u32 key; float z; u32 state; } gm_height_entry;   /* state 1 terrain, 2 none (water/off map) */
static gm_height_entry g_gm_heights[GM_CACHE];
static const void *g_gm_world;
static int g_gm_clock;
static float g_gm_units;
static u32 g_gm_queries;
static view_lens g_gm_lens;           /* the camera at this refresh */
static u32 g_gm_spare;      /* 1: GM_SPARE_* are kept back (gm_spare_room) */
static u32 g_gm_more_due;   /* 1 while other modules are still to come: half of that room is */
static int g_gm_stepped;    /* something the last refresh drew has moved since */
static int g_ground_ok;

enum { GM_DIAG_FULL, GM_DIAG_REFRESH, GM_DIAG_RENDER, GM_DIAG_PULL, GM_DIAG_NO_PULL };
static volatile u32 g_gm_diagnostics;
static void gm_log_once(u32 stage, const char *message) { if (first_time(&g_gm_diagnostics,stage)) log_s(message); }

/* Notes what strips laid out around base (x, y) move with; the number for gm_strip, 0 when there is no room. */
static u32 gm_follow_add(gm_frame *f, const wg_glide *way, const float *base)
{
    if (f->h.follows == GM_MAX_FOLLOW) return 0;
    gm_follow *o = &f->follow[f->h.follows++];
    o->way = *way; o->base[0] = base[0]; o->base[1] = base[1];
    return f->h.follows;
}

/* The way of the target id, which is at `at` now; 0 when there are too many. */
static const wg_glide *gm_aim_way(u32 id, const float *at)
{
    u32 slot = GM_MAX_AIMS;
    for (u32 i = 0; i < GM_MAX_AIMS; i++) {
        if (g_gm_aim[i].glide.id == id && g_gm_aim[i].refresh && g_gm_refresh-g_gm_aim[i].refresh <= 1) { slot = i; break; }
        if (slot == GM_MAX_AIMS && (!g_gm_aim[i].refresh || g_gm_refresh-g_gm_aim[i].refresh > 1)) slot = i;
    }
    if (slot == GM_MAX_AIMS) return 0;
    if (!g_gm_aim[slot].refresh || g_gm_refresh-g_gm_aim[slot].refresh > 1) g_gm_aim[slot].glide.id = 0xFFFFFFFFu;
    g_gm_aim[slot].refresh = g_gm_refresh;
    glider_step(&g_gm_aim[slot].glide,id,at,g_gm_units,g_gm_now);
    return &g_gm_aim[slot].glide.way;
}

/* Strips first .. last laid out so far move with from and to (gm_strip). */
static void gm_bind(gm_frame *f, u32 first, u32 from, u32 to, int air)
{
    for (u32 i = first; i < f->h.strips; i++) {
        gm_strip *s = &f->strip[i];
        s->to = (unsigned short)(!s->lead || s->lead == s->pairs ? to : 0);
        if (s->lead) { s->from = (unsigned short)from; s->air = (u8)(from && air); }
    }
}

/* Ground height at (x,y) through a cell cache: 1 terrain, 2 none, 0 not known yet (query budget spent). */
static u32 gm_height(float x, float y, float *z)
{
    if (!is_finite(x) || !is_finite(y)) return 2;
    float q = g_gm_units*GM_CACHE_M, fx = x/q, fy = y/q;
    int qx = (int)(fx+(fx >= 0 ? .5f : -.5f)), qy = (int)(fy+(fy >= 0 ? .5f : -.5f));
    if (qx < -32000 || qx > 32000 || qy < -32000 || qy > 32000) return 2;
    u32 key = ((u32)(qx+32768) << 16 | (u32)(qy+32768)) + 1;
    u32 h = (key*2654435761u) >> (32-GM_CACHE_BITS), slot = GM_CACHE;
    for (u32 i = 0; i < 8; i++) {
        gm_height_entry *e = &g_gm_heights[(h+i) & (GM_CACHE-1)];
        if (e->key == key) { *z = e->z; return e->state; }
        if (!e->key) { slot = (h+i) & (GM_CACHE-1); break; }
    }
    if (g_gm_queries >= GM_QUERIES-(g_gm_spare ? GM_SPARE_QUERIES : 0)) return 0;
    if (slot == GM_CACHE) slot = (h+(g_gm_queries & 7)) & (GM_CACHE-1);
    g_gm_queries++;
    gm_height_entry *e = &g_gm_heights[slot];
    e->key = key;
    e->state = world_ground_height(x,y,&e->z) ? 1 : 2;
    if (e->state == 2) e->z = 0;
    *z = e->z;
    return e->state;
}

/* Half a stroke's width at a point: `half`, or what `pixels` need there. */
static float gm_half(float x, float y, float z, float half, float pixels)
{
    float need = view_pixel(&g_gm_lens,x,y,z)*pixels;
    return !(need > half) ? half : need > half*GM_MAX_ZOOM ? half*GM_MAX_ZOOM : need;
}

/* The rest of what the module lays out in this refresh is less important than what follows. */
static void gm_spare_room(void) { g_gm_spare = 1; }

/* Whether there is room for a strip of so many pairs; ask before gm_strip_new. */
static int gm_room(const gm_frame *f, u32 pairs)
{
    u32 strips = GM_MAX_STRIPS-(g_gm_spare ? GM_SPARE_STRIPS : g_gm_more_due ? GM_SPARE_STRIPS/2 : 0);
    u32 points = GM_MAX_POINTS-(g_gm_spare ? GM_SPARE_POINTS : g_gm_more_due ? GM_SPARE_POINTS/2 : 0);
    if (f->h.strips < strips && f->h.next+pairs*2 <= points) return 1;
    gm_log_once(GM_DIAG_FULL,"dui: ground marks: frame full; some lines dropped\n");
    return 0;
}

static gm_strip *gm_strip_new(gm_frame *f, u32 pairs, u32 colour)
{
    gm_strip *s = &f->strip[f->h.strips++];
    memset(s,0,sizeof *s);
    s->start = f->h.next; s->pairs = pairs; s->colour = colour;
    return s;
}

static void gm_point(world_overlay_point *p, float x, float y, float z, int known)
{ p->position[0] = x; p->position[1] = y; p->position[2] = z; p->state = known ? 1u : 0u; }

static float gm_length(float x, float y) { return wg_sqrt(x*x+y*y); }

/* As the camera stands: world units per layout unit, and in *tall how much taller the text is drawn, which makes up for the
 * ground tilting away. Without jumps, so that zooming changes it smoothly. 0 without a recent camera. */
static float gm_caption_fit(const gm_caption *c, u32 now, float *tall)
{
    const float *at = c->at, *axes = c->axes;
    float reach = g_gm_units*20, x[3] = {at[0]+axes[0]*reach,at[1]+axes[1]*reach,at[2]}, y[3] = {at[0]+axes[2]*reach,at[1]+axes[3]*reach,at[2]};
    float across = view_screen_distance(at,x,now)/reach, down = view_screen_distance(at,y,now)/reach, px = c->base;
    if (!(across > 0) || !(down > 0) || !(px > 0)) return 0;
    float want = (float)(GM_TEXT_PX*c->size)/1400/across, room = 2-px/want;     /* text twice as large as asked for lies flat */
    /* the growth it takes, as a power of 1.15 (straight between whole ones), and the share of that power it gets */
    float power = 0, full = px;
    while (power < GM_TEXT_STEPS && full*1.15f <= want) { full *= 1.15f; power += 1; }
    if (power < GM_TEXT_STEPS && want > full) power += (want/full-1)/.15f;
    power *= (float)c->scaling/100;
    for (; power >= 1; power -= 1) px *= 1.15f;
    px *= 1+.15f*power;
    room = room < 0 ? 0 : room > 1 ? 1 : room;
    float t = 1+(across/down-1)*room;
    *tall = t < 1 ? 1 : t > GM_TALL_MAX ? GM_TALL_MAX : t;
    return px;
}

static void gm_copy_frame(gm_frame *to, const gm_frame *from)
{
    to->h = from->h;
    memcpy(to->strip,from->strip,from->h.strips*sizeof from->strip[0]);
    memcpy(to->p,from->p,from->h.next*sizeof from->p[0]);
    memcpy(to->text,from->text,from->h.texts*sizeof from->text[0]);
    memcpy(to->follow,from->follow,from->h.follows*sizeof from->follow[0]);
}

static void gm_publish(u32 tick)
{
    gm_frame *f = &g_gm_work;
    f->h.tick = tick;
    f->h.sequence = ++g_gm_sequence;
    if (!__sync_bool_compare_and_swap(&g_gm_exchange,0,1)) return;   /* the renderer is copying: next refresh */
    gm_copy_frame(&g_gm_published,f);
    __sync_lock_release(&g_gm_exchange);
}

/* Render thread: the eye taken for this frame's quads; g_gm_pull 0 draws without the pull. */
static float g_gm_eye[3];
static int g_gm_pull;

static float gm_pull(const float *v)
{
    float d[3] = {g_gm_eye[0]-v[0],g_gm_eye[1]-v[1],g_gm_eye[2]-v[2]};
    float far = wg_sqrt(d[0]*d[0]+d[1]*d[1]+d[2]*d[2]), from = g_gm_units*GM_PULL_FAR_M;
    return !(from > 0) || !(far > from) ? GM_PULL : far > 2*from ? 2*GM_PULL : GM_PULL*far/from;
}

static view_lens g_gm_render_lens;   /* as g_gm_lens, for the frame being drawn */
static long long g_gm_render_now;
static gd_ribbon_row g_gm_row[GM_MAX_SAMPLES+1];      /* the strip being drawn, and its points' states */
static u32 g_gm_row_state[GM_MAX_SAMPLES+1];

/* Where follower n (number + 1) is in this frame; off: how far that is from where the strips were laid out. */
static int gm_followed(const gm_frame *f, u32 n, float *at, float *off)
{
    off[0] = off[1] = 0;
    if (!n || n > f->h.follows) return 0;
    glide_at(&f->follow[n-1].way,g_gm_render_now,at);
    for (u32 k = 0; k < 2; k++) off[k] = at[k]-f->follow[n-1].base[k];
    return 1;
}

/* A line's first leg between where its ends are now: its places keep their distances from the far end, those the unit has
 * passed go. Returns the row the line begins with. */
static u32 gm_relay(const gm_strip *s, const float *from, const float *to)
{
    gd_ribbon_row *r = g_gm_row;
    u32 far = s->lead-1, k = 1;
    float bx = r[far].at[0], by = r[far].at[1], px = r[0].at[0]+from[0], py = r[0].at[1]+from[1];
    float ex = bx+to[0], ey = by+to[1], dx = px-ex, dy = py-ey, l = gm_length(dx,dy), behind = gm_length(r[0].at[0]-bx,r[0].at[1]-by);
    if (!(l > g_gm_units*.01f)) { r[far].at[0] = ex; r[far].at[1] = ey; return far; }
    dx /= l; dy /= l;
    for (; k < far; k++) {
        float off = gm_length(r[k].at[0]-bx,r[k].at[1]-by);
        if (off < l-g_gm_units*.5f) break;
        behind = off;
    }
    for (u32 i = k; i <= far; i++) {
        float off = gm_length(r[i].at[0]-bx,r[i].at[1]-by);
        if (i == k) {        /* the unit's own place, on the ground between the ones around it */
            float t = behind > off ? (l-off)/(behind-off) : 1;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            r[k-1].at[2] = r[k].at[2]+(r[k-1].at[2]-r[k].at[2])*t;
        }
        r[i].at[0] = ex+dx*off; r[i].at[1] = ey+dy*off;
        if (i < far || s->lead == s->pairs) { r[i].across[0] = -dy; r[i].across[1] = dx; }
    }
    r[k-1].at[0] = px; r[k-1].at[1] = py; r[k-1].across[0] = -dy; r[k-1].across[1] = dx; r[k-1].colour = r[0].colour;
    return k-1;
}

/* Rows first .. n-1 of a flying unit's line: from the height it is at down to the ground, which the curve meets level. There it
 * passes over small dips instead of following each, never under the ground. */
static void gm_fly(u32 first, u32 n, float height)
{
    static float over[GM_MAX_SAMPLES+1];      /* the highest of a row and the two beside it */
    gd_ribbon_row *r = g_gm_row;
    float above = height-r[first].at[2], total = 0, reach, along = 0, ground = r[n-1].at[2];
    if (!(above > g_gm_units)) return;
    for (u32 i = first; i < n; i++) {
        over[i] = r[i].at[2];
        if (i > first && r[i-1].at[2] > over[i]) over[i] = r[i-1].at[2];
        if (i+1 < n && r[i+1].at[2] > over[i]) over[i] = r[i+1].at[2];
    }
    for (u32 i = first+1; i+1 < n; i++) r[i].at[2] = (over[i-1]+over[i]+over[i+1])/3;
    for (u32 i = first; i+1 < n; i++) total += gm_length(r[i+1].at[0]-r[i].at[0],r[i+1].at[1]-r[i].at[1]);
    reach = above*GM_FLY_SLOPE < total ? above*GM_FLY_SLOPE : total;
    if (!(reach > 0)) return;
    for (u32 i = first; i+1 < n; i++) {
        float l = gm_length(r[i+1].at[0]-r[i].at[0],r[i+1].at[1]-r[i].at[1]);
        if (along+l >= reach && l > 0) { ground = r[i].at[2]+(r[i+1].at[2]-r[i].at[2])*(reach-along)/l; break; }
        along += l;
    }
    along = 0;
    for (u32 i = first; i < n && along < reach; i++) {
        float left = 1-along/reach, z = ground+(height-ground)*left*left;
        if (i+1 < n) along += gm_length(r[i+1].at[0]-r[i].at[0],r[i+1].at[1]-r[i].at[1]);
        if (z > r[i].at[2]) r[i].at[2] = z;
    }
}

static int gm_row_drawn(u32 i)   /* the stretch from row i to the next */
{ return !(g_gm_row_state[i] & GM_POINT_GAP) && (g_gm_row_state[i] & 0xFF) == 1 && (g_gm_row_state[i+1] & 0xFF) == 1; }

static int gm_draw_strip(const gm_frame *f, const gm_strip *s)
{
    u32 n = s->pairs, first = 0;
    gd_ribbon_row *r = g_gm_row;
    if (n < 2 || n > sizeof g_gm_row/sizeof g_gm_row[0]) return 1;
    for (u32 i = 0; i < n; i++) {
        const world_overlay_point *p = &f->p[s->start+i*2];
        u32 st = p[0].state;
        g_gm_row_state[i] = (st & ~0xFFu) | ((st & 0xFF) == 1 && (p[1].state & 0xFF) == 1);
        gd_ribbon_pair(&r[i],p,st & GM_POINT_ALPHA ? ((st >> 8) & 0xFF) << 24 | (s->colour & 0xFFFFFF) : s->colour,0);
    }
    for (u32 i = 0; i < n; i++) if (!(r[i].half > 0)) {      /* an arrowhead's point */
        const gd_ribbon_row *beside = &r[i ? i-1 : 1];
        r[i].across[0] = beside->across[0]; r[i].across[1] = beside->across[1];
    }
    float from[3], to[3], start[2], end[2];
    int moving = gm_followed(f,s->from,from,start);
    moving |= gm_followed(f,s->to,to,end);
    if (moving && !s->lead) for (u32 i = 0; i < n; i++) { r[i].at[0] += end[0]; r[i].at[1] += end[1]; }
    if (moving && s->lead > 1 && s->lead <= n) first = gm_relay(s,start,end);
    if (moving && s->air) gm_fly(first,n,from[2]);
    for (u32 i = first; i < n; i++) {
        const float *at = r[i].at;
        if (s->half > 0) {
            float need = view_pixel(&g_gm_render_lens,at[0],at[1],at[2])*s->px;
            r[i].half = !(need > s->half) ? s->half : need > s->half*GM_MAX_ZOOM ? s->half*GM_MAX_ZOOM : need;
        }
        if (g_gm_pull) r[i].pull = gm_pull((const float [3]){at[0],at[1],at[2]+26});
    }
    for (u32 i = first, j; i+1 < n; i = j > i ? j : i+1) {
        for (j = i; j+1 < n && gm_row_drawn(j); j++) {}
        /* A dash's ends are soft as well. */
        u32 caps = (i > first ? GD_RIBBON_START : s->caps & GD_RIBBON_START) | (j+1 < n ? GD_RIBBON_END : s->caps & GD_RIBBON_END);
        if (j > i && !gd_ribbon(&r[i],j-i+1,caps)) return 0;
    }
    return 1;
}

/* The caption's corners c for this very frame. The producer lays it out some 30 times a second and in steps; here it takes the
 * size the camera asks for now, growing from the marker's edge, over the ground as its corners have it. */
static void gm_caption_refit(const gm_text *t, world_overlay_point *c, u32 now)
{
    float tall = 1, px = gm_caption_fit(&t->fit,now,&tall);
    memcpy(c,t->c,sizeof t->c);
    if (!(px > 0) || !(t->px > 0)) return;
    const float *a = t->fit.axes, *p0 = t->c[0].position, *p1 = t->c[1].position, *p2 = t->c[2].position;
    float grow = px/t->px, down = grow*tall/t->tall, wide = gm_length(p2[0]-p0[0],p2[1]-p0[1]), high = gm_length(p1[0]-p0[0],p1[1]-p0[1]);
    if (!(grow > .25f && grow < 4 && down > .25f && down < 4 && wide > 0 && high > 0)) return;     /* a jump of the camera: wait for the producer */
    for (u32 i = 0; i < 4; i++) {
        float *p = c[i].position, x = p[0]-t->fit.at[0]-a[2]*t->fit.edge, y = p[1]-t->fit.at[1]-a[3]*t->fit.edge;
        float u = (x*a[0]+y*a[1])*(grow-1), v = (x*a[2]+y*a[3])*(down-1);
        p[0] += a[0]*u+a[2]*v; p[1] += a[1]*u+a[3]*v; p[2] += (p2[2]-p0[2])/wide*u+(p1[2]-p0[2])/high*v;
    }
}

/* Render thread: 0 when the batch takes no more. */
static int gm_draw_text(void *batch, const gm_text *t, u32 *quads)
{
    for (u32 i = 0; i < 4; i++) if (t->c[i].state != 1) return 1;
    u32 now = GetTickCount();
    world_overlay_point c[4];
    gm_caption_refit(t,c,now);
    return gd_caption(batch,c,t->s,t->colour,t->rgb,t->plate,GM_TEXT_LIFT,now,quads);
}

/* ---- the refresh: on the simulation's thread ---- */

/* Takes up where the unit of g is now. */
static void gm_step(wg_glider *g, long long now)
{
    float at[3];
    const u8 *unit = uo_object(g->id);
    if (unit && uo_unit_position(unit,g->id,at)) g_gm_stepped |= glider_step(g,g->id,at,g_gm_units,now);
}
static void gm_step_aims(long long now)
{
    for (u32 i = 0; i < GM_MAX_AIMS; i++)
        if (g_gm_aim[i].refresh && g_gm_aim[i].refresh == g_gm_refresh) gm_step(&g_gm_aim[i].glide,now);
}

/* Lines follow a step at once: taken up only at the next refresh, steps of 66 ms came after 33 one time and 99 the other. */
static int gm_due(u32 tick)
{
    static long long probed;
    long long now;
    QueryPerformanceCounter(&now);
    if (elapsed_us(probed,now) >= GM_PROBE_US) {
        probed = now;
        WG_GUARD(WF_GROUND) { gm_step_aims(now); }
        HANDLERS_CALL(WH_GROUND_STEP,ground_step_fn,(now));
    }
    if (tick-g_gm_last < GM_PERIOD_MS && !(g_gm_stepped && elapsed_us(g_gm_now,now) >= GM_STEP_US)) return 0;
    g_gm_last = tick; g_gm_now = now; g_gm_stepped = 0;
    if (!++g_gm_refresh) g_gm_refresh = 2;
    return 1;
}

/* Forgets everything that belongs to one match. */
static void gm_over(void)
{
    g_gm_world = 0; g_gm_clock = 0;
    HANDLERS_CALL(WH_GROUND_OVER,ground_over_fn,());
}

/* What the producer found this round. The guarded steps below hand it on through memory: a block that faults is
 * left from the middle, so it cannot assign locals the code after it reads (fault_guard.h). */
static gm_round g_gm_round;

/* The match's world, the local player and team. Leaves g_gm_round.player 0 when there is nothing to show. The next match can
 * have its world at the same address, so an absent player and a sim clock that went back mean a new one as well. */
static void gm_round_begin(void)
{
    const u8 *world = (const u8 *)*g_world_terrain_manager;
    float units = world_units_per_metre();
    const u8 *player = mapped_ptr(world,0x68) ? (const u8 *)*(const u32 *)(world+0x64) : 0;
    if (!mapped_ptr(player,0x60) || !(units > 0)) return;
    int clock = sim_ticks();
    if (world != g_gm_world || units != g_gm_units || (clock >= 0 && clock < g_gm_clock)) {
        gm_over();
        memset(g_gm_heights,0,sizeof g_gm_heights);
        g_gm_world = world; g_gm_units = units;
    }
    if (clock >= 0) g_gm_clock = clock;
    g_gm_round.world = world;
    g_gm_round.team = *(const u32 *)(player+0x5C);
    g_gm_round.player = player;
}

/* Each module fills its layer behind its own guard: one that faults is left out without the others. Publishing is not
 * guarded: it only copies our own buffers under the exchange flag. */
static void gm_update(void *cursor, void *position, int feedback)
{
    (void)position; (void)feedback;
    if (!g_ground_ok) return;
    u32 tick = GetTickCount();
    if (!gm_due(tick)) return;
    gm_log_once(GM_DIAG_REFRESH,"dui: ground marks: first refresh\n");
    gm_frame *f = &g_gm_work;
    f->h.strips = f->h.next = f->h.texts = f->h.follows = f->h.layers = 0;
    view_lens_get(&g_gm_lens,tick);
    g_gm_queries = 0;   /* one budget per refresh, shared by all */
    g_gm_round.player = 0; g_gm_round.cursor = cursor; g_gm_round.tick = tick;
    WG_GUARD(WF_GROUND) { gm_round_begin(); }
    if (!g_gm_round.player) { gm_over(); gm_publish(tick); return; }
    for (u32 i = 0; i < g_handlers[WH_GROUND_FILL].count; i++) {
        const wg_handler *to = &g_handlers[WH_GROUND_FILL].at[i];
        g_gm_spare = 0;     /* here, for a module may be left from the middle */
        g_gm_more_due = i+1 < g_handlers[WH_GROUND_FILL].count;
        WG_GUARD(to->feature) { ((ground_fill_fn)to->call)(f,&g_gm_round); }
        gm_layer *l = &f->h.layer[f->h.layers++];
        l->feature = to->feature; l->strips = f->h.strips; l->texts = f->h.texts;
    }
    g_gm_spare = g_gm_more_due = 0;
    gm_publish(tick);
}

/* ---- drawing: on the render thread ---- */

static void gm_draw_strips(void *batch, const gm_frame *f, u32 from, u32 to)
{
    gd_ribbon_begin(batch,g_gm_units);
    for (u32 i = to; i-- > from;) if (!gm_draw_strip(f,&f->strip[i])) break;
    gd_soft_flush();
}

/* *quads 0 and no more captions when the batch takes none. */
static int gm_draw_texts(void *batch, const gm_frame *f, u32 from, u32 to, u32 *quads)
{
    for (u32 i = from; i < to; i++) {
        static gm_text text;
        float at[3], off[2];
        text = f->text[i];
        if (gm_followed(f,text.to,at,off))
            for (u32 k = 0; k < 4; k++) { text.c[k].position[0] += off[0]; text.c[k].position[1] += off[1]; if (k < 2) text.fit.at[k] += off[k]; }
        if (!gm_draw_text(batch,&text,quads)) { *quads = 0; return 0; }
    }
    return 1;
}

/* The newest published frame: the last module's strips first, under the others', a module's own from its last to its first;
 * captions over all of them. The busy flag is released whichever module faults. */
static void gm_draw(void *batch)
{
    g_gd_text = 0;     /* a fault may have left it on */
    if (!g_ground_ok || !gd_render_enter()) return;
    gm_frame *f = &g_gm_render;
    /* A busy exchange keeps this thread's previous copy, as los_render_overlay. */
    if (__sync_bool_compare_and_swap(&g_gm_exchange,0,1)) {
        if (f->h.sequence != g_gm_published.h.sequence) gm_copy_frame(f,&g_gm_published);
        __sync_lock_release(&g_gm_exchange);
    }
    if ((f->h.strips || f->h.texts) && GetTickCount()-f->h.tick <= GM_EXPIRY_MS) {
        gm_log_once(GM_DIAG_RENDER,"dui: ground marks: render received a frame\n");
        g_gm_pull = view_eye(g_gm_eye,GetTickCount());
        gm_log_once(g_gm_pull ? GM_DIAG_PULL : GM_DIAG_NO_PULL,g_gm_pull ?
            "dui: ground marks: lines pulled toward the camera eye\n" :
            "dui: ground marks: no camera eye yet, lines drawn without the pull\n");
        static u32 quads;      /* in memory: a block that faults is left from the middle */
        static int room;
        quads = 0; room = 1;
        view_lens_get(&g_gm_render_lens,GetTickCount());
        QueryPerformanceCounter(&g_gm_render_now);
        for (u32 i = f->h.layers; i-- > 0;) {
            const gm_layer *l = &f->h.layer[i];
            WG_GUARD(l->feature) { gm_draw_strips(batch,f,i ? l[-1].strips : 0,l->strips); }
        }
        for (u32 i = 0; i < f->h.layers && room; i++) {
            const gm_layer *l = &f->h.layer[i];
            WG_GUARD(l->feature) { room = gm_draw_texts(batch,f,i ? l[-1].texts : 0,l->texts,&quads); }
        }
        if (quads) { WG_GUARD(WF_GROUND) { gd_overlay_flush(batch,quads); } }
    }
    __sync_lock_release(&g_gd_overlay_render_busy);
}

static void install_ground_marks(void)
{
    /* Both guard their own steps. */
    handler_add(WH_WORLD_TICK,WF_NONE,WORLD_TICK_GROUND,(void *)gm_update);
    handler_add(WH_WORLD_DRAW,WF_NONE,WORLD_DRAW_GROUND,(void *)gm_draw);
    g_ground_ok = 1;
}

#endif
