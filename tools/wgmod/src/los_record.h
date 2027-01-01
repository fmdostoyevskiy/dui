/* The mesh, once built, kept as finished shapes in three layers: the hidden ground's fill, its grid, and the boundary.
 *
 * They only change when a new sweep is published or a setting changes, at most about ten times a second, yet were once
 * clipped, cut into grid lines and widened again for every frame. Now they are built once (los_build.h) and replayed: a
 * frame only copies vertices, and skips the chunks that are off screen. Neighbouring shapes share their corners, which
 * more than halves what is copied.
 *
 * Our own mesh (los_mesh_job.h) is built by the worker threads into a set of layers the render thread does not look at;
 * publishing it swaps two sets. While the view moves
 * there are none: los_soft.h. For the engine's sweep, or after a change of settings, the render thread builds its own.
 *
 * Grid lines are also joined. Every terrain triangle contributes its own piece of each line crossing it, so a line over
 * hidden ground was hundreds of quads; pieces that follow each other within a small height error become one
 * (los_grid_flush). */
#ifndef WGMOD_LOS_RECORD_H
#define WGMOD_LOS_RECORD_H

#define LOS_BATCH_QUADS 64        /* quads per engine allocation, and per chunk */
#define LOS_CHUNK_HASH  512       /* twice the corners a chunk can have */
typedef struct { float p[3]; } los_record_point;
/* Up to 64 quads of one colour, their corners numbered within the chunk, and the box around them. */
typedef struct { u32 point, quad, points, quads, colour; float box[2][3]; } los_record_chunk;
typedef struct los_grid los_grid;
typedef struct {
    los_record_point *point; u8 (*quad)[4]; los_record_chunk *chunk;
    u32 point_room, quad_room, chunk_room;
    u32 points, quads, chunks;
    u32 opacity, metres;          /* the settings it is built with: the workers must not see them change */
    u32 pass;                     /* LOS_DRAW_..., or 0 */
    int overflow;                 /* it did not fit: it is built again for every frame, straight into the batch */
    void *stream;                 /* that batch: a full layer is drawn and emptied */
    los_grid *grid;               /* while set, pieces of grid lines are collected and joined */
    unsigned short seen[LOS_CHUNK_HASH];   /* the last chunk's corners by position: number + 1 */
} los_layer;
static int los_layer_replay(los_layer *layer, void *batch);

static void los_layer_empty(los_layer *to) { to->points = to->quads = to->chunks = 0; }
static int los_layer_full(los_layer *to)
{
    if (!to->stream) { to->overflow = 1; return 0; }
    int drawn = los_layer_replay(to,to->stream);
    los_layer_empty(to);
    return drawn;
}

/* A corner's number in the chunk: the one it already has there, or the next. */
static u8 los_layer_corner(los_layer *to, los_record_chunk *c, const float *p)
{
    u32 bits[3];
    memcpy(bits,p,sizeof bits);
    u32 slot = (bits[0]*0x9E3779B1u ^ bits[1]*0x85EBCA77u ^ bits[2]*0xC2B2AE3Du) >> 23;
    for (; to->seen[slot]; slot = (slot+1)%LOS_CHUNK_HASH) {
        const float *q = to->point[c->point+to->seen[slot]-1].p;
        if (q[0] == p[0] && q[1] == p[1] && q[2] == p[2]) return (u8)(to->seen[slot]-1);
    }
    u32 number = c->points++;
    to->seen[slot] = (unsigned short)(number+1);
    memcpy(to->point[to->points++].p,p,sizeof bits);
    for (u32 k = 0; k < 3; k++) {
        if (!number || p[k] < c->box[0][k]) c->box[0][k] = p[k];
        if (!number || p[k] > c->box[1][k]) c->box[1][k] = p[k];
    }
    return (u8)number;
}

static int los_layer_quad(los_layer *to, const los_overlay_point *a, const los_overlay_point *b,
                          const los_overlay_point *c, const los_overlay_point *d, u32 colour)
{
    los_record_chunk *chunk = to->chunks ? &to->chunk[to->chunks-1] : 0;
    int next = !chunk || chunk->quads == LOS_BATCH_QUADS || chunk->colour != colour;
    if (to->points+4 > to->point_room || to->quads == to->quad_room || (next && to->chunks == to->chunk_room)) {
        if (!los_layer_full(to)) return 0;
        next = 1;
    }
    if (next) {
        chunk = &to->chunk[to->chunks++];
        memset(chunk,0,sizeof *chunk); memset(to->seen,0,sizeof to->seen);
        chunk->point = to->points; chunk->quad = to->quads; chunk->colour = colour;
    }
    u8 *corner = to->quad[to->quads++];
    corner[0] = los_layer_corner(to,chunk,a->position); corner[1] = los_layer_corner(to,chunk,b->position);
    corner[2] = los_layer_corner(to,chunk,c->position); corner[3] = los_layer_corner(to,chunk,d->position);
    chunk->quads++;
    return 1;
}

/* ---- the sets ---- */

enum { LOS_DRAW_FILL, LOS_DRAW_STROKE, LOS_DRAW_GRID, LOS_LAYERS };
/* Rooms per layer. Real maps at 512 cells need up to half of them; past them the layer overflows. */
#define LOS_FILL_QUADS   196608
#define LOS_FILL_POINTS  294912
#define LOS_STROKE_QUADS 49152
#define LOS_GRID_QUADS   65536
/* What a set was made of. Compared as a whole, so it is always cleared first. */
typedef struct { u32 shooter, mode, mesh, opacity, metres, sequence; } los_record_key;
typedef struct { los_record_key key; int valid; u32 tick, cost_ms; los_layer layer[LOS_LAYERS]; } los_record_set;
#define LOS_SETS 3
#define LOS_ROOM(name,points,quads) \
    static los_record_point g_los_##name##_point[LOS_SETS][points]; static u8 g_los_##name##_quad[LOS_SETS][quads][4]; \
    static los_record_chunk g_los_##name##_chunk[LOS_SETS][(quads)/LOS_BATCH_QUADS];
LOS_ROOM(fill,LOS_FILL_POINTS,LOS_FILL_QUADS)
LOS_ROOM(stroke,LOS_STROKE_QUADS*4,LOS_STROKE_QUADS)
LOS_ROOM(grid,LOS_GRID_QUADS*2,LOS_GRID_QUADS)
#define LOS_LAYER(name,i,points,quads) \
    {g_los_##name##_point[i],g_los_##name##_quad[i],g_los_##name##_chunk[i],points,quads,(quads)/LOS_BATCH_QUADS,0,0,0,0,0,0,0,0,0,{0}}
#define LOS_SET_OF(i) {{0,0,0,0,0,0},0,0,0,{LOS_LAYER(fill,i,LOS_FILL_POINTS,LOS_FILL_QUADS), \
    LOS_LAYER(stroke,i,LOS_STROKE_QUADS*4,LOS_STROKE_QUADS),LOS_LAYER(grid,i,LOS_GRID_QUADS*2,LOS_GRID_QUADS)}}
static los_record_set g_los_sets[LOS_SETS] = {LOS_SET_OF(0),LOS_SET_OF(1),LOS_SET_OF(2)};
/* front: the render thread's. back: the workers', or the query thread's while they rest. ready: published last; it
 * changes hands with the exchange lock held. */
static struct { u32 front, ready, back; } g_los_set = {0,1,2};

static los_record_key los_record_key_of(const los_overlay_header *h, u32 opacity, u32 metres)
{
    los_record_key key;
    memset(&key,0,sizeof key);
    key.shooter = h->shooter_id; key.mode = h->detection.mode; key.mesh = h->mesh; key.sequence = h->sequence;
    key.opacity = opacity; key.metres = metres;
    return key;
}

/* ---- from one picture to the other ---- */

/* A layer's colour while the finished mesh and the moving picture (los_soft_draw.h) change places. Ground that both cover
 * looks as before and after: the two see-through layers together let as much through as one, and lines, which nothing
 * shines through, come in first and go out then. part: of the one that comes. Alpha 0: nothing to draw. */
static u32 los_fade_colour(u32 colour, float part, int leaving)
{
    float a = (float)(colour >> 24)/255, in = a*part, out = (a-in)/(1-in > .001f ? 1-in : .001f);
    if (a > .99f) { in = part < .5f ? part*2 : 1; out = part < .5f ? 1 : 2-part*2; }
    float now = leaving ? out : in;
    now = now < 0 ? 0 : now > 1 ? 1 : now;
    return (u32)(now*255+.5f) << 24 | (colour & 0xFFFFFF);
}

/* Hidden ground, its grid and the boundary are recorded in white, which stands for the player's own colours (colors.h): put in
 * when drawn, so a change needs no new mesh. The detection rings, drawn as the boundary is, are never white. */
static u32 los_layer_white(u32 pass) { return g_co[pass == LOS_DRAW_STROKE ? CO_EDGE : CO_HIDDEN] & 0xFFFFFF; }
static u32 los_layer_tint(u32 colour, u32 white) { return (colour & 0xFFFFFF) == 0xFFFFFF ? (colour & 0xFF000000u) | white : colour; }

/* Exchange lock held: the back set belongs to the frame being published. */
static void los_sets_publish(const los_overlay_header *h)
{
    u32 set = g_los_set.back;
    g_los_sets[set].key = los_record_key_of(h,g_los_sets[set].key.opacity,g_los_sets[set].key.metres);
    g_los_sets[set].valid = 1;
    g_los_set.back = g_los_set.ready; g_los_set.ready = set;
}
/* Exchange lock held: takes the set of the published frame, when it came with one. */
static void los_sets_take(const los_overlay_header *h)
{
    u32 set = g_los_set.ready;
    if (!g_los_sets[set].valid || g_los_sets[set].key.sequence != h->sequence) return;
    g_los_set.ready = g_los_set.front; g_los_set.front = set;
}

/* ---- joining grid lines ---- */

/* A joined line may pass this far under and over the terrain triangles it replaces (engine units; 74 to a displayed
 * metre). Under is what the fill's own simplification allows; over only lifts the line a little off a dip. */
#define LOS_GRID_UNDER 6.0f
#define LOS_GRID_OVER  40.0f
#define LOS_GRID_GAP   2.0f       /* pieces closer than this follow each other */
#define LOS_GRID_PIECES 65536
#define LOS_GRID_LINES  4096      /* line numbers a sort pass tells apart */
#define LOS_GRID_STEPS  1024
typedef struct { u32 line; float t0, t1, z0, z1; } los_grid_piece;   /* line: number*2 + axis, from first */
struct los_grid {
    u32 count; int first[2]; float low[2], span, spacing;
    los_grid_piece piece[LOS_GRID_PIECES];
    u32 order[2][LOS_GRID_PIECES], at[LOS_GRID_LINES+1];
};

/* From the disk: every line and position in it gets a small number. */
static void los_grid_begin(los_grid *grid, const los_overlay_header *h, float spacing)
{
    grid->count = 0; grid->spacing = spacing;
    grid->span = 2*h->radius;
    if (!(spacing > 0)) return;
    for (u32 axis = 0; axis < 2; axis++) {
        grid->low[axis] = h->origin[axis]-h->radius;
        grid->first[axis] = (int)(grid->low[axis]/spacing)-2;
    }
}

/* 0 when the piece does not fit the numbering or the buffer: the caller draws it on its own. */
static int los_grid_add(los_grid *grid, u32 axis, int line, const los_overlay_point *a, const los_overlay_point *b)
{
    int number = line-grid->first[axis];
    if (number < 0 || number >= LOS_GRID_LINES/2 || grid->count == LOS_GRID_PIECES) return 0;
    if (a->position[1-axis] > b->position[1-axis]) { const los_overlay_point *swap = a; a = b; b = swap; }
    los_grid_piece *g = &grid->piece[grid->count++];
    g->line = (u32)number*2+axis;
    g->t0 = a->position[1-axis]; g->t1 = b->position[1-axis];
    g->z0 = a->position[2]; g->z1 = b->position[2];
    return 1;
}

static u32 los_grid_step(const los_grid *grid, const los_grid_piece *g)
{
    float t = (g->t0-grid->low[1-(g->line & 1)])/grid->span*LOS_GRID_STEPS;
    return !(t > 0) ? 0 : t >= LOS_GRID_STEPS ? LOS_GRID_STEPS-1 : (u32)t;
}

/* One counting-sort pass over the pieces' order, by step along the line or by line. */
static void los_grid_sort(los_grid *grid, const u32 *from, u32 *to, int by_line)
{
    u32 *at = grid->at;
    memset(at,0,sizeof grid->at);
    for (u32 i = 0; i < grid->count; i++) {
        const los_grid_piece *g = &grid->piece[from[i]];
        at[(by_line ? g->line : los_grid_step(grid,g))+1]++;
    }
    for (u32 i = 0; i < LOS_GRID_LINES; i++) at[i+1] += at[i];
    for (u32 i = 0; i < grid->count; i++) {
        const los_grid_piece *g = &grid->piece[from[i]];
        to[at[by_line ? g->line : los_grid_step(grid,g)]++] = from[i];
    }
}

typedef int (*los_grid_emit)(los_layer *out, const los_overlay_frame *frame, u32 axis, float c, const float *from,
                             const float *to);

/* Joins the collected pieces and puts them out, line by line. A line is extended while its chord stays within LOS_GRID_UNDER and
 * LOS_GRID_OVER of every joint passed: lo and hi are the slopes that still do. */
static int los_grid_flush(los_grid *grid, los_layer *out, const los_overlay_frame *frame, los_grid_emit emit)
{
    u32 n = grid->count, *order = grid->order[0], *spare = grid->order[1];
    for (u32 i = 0; i < n; i++) order[i] = i;
    los_grid_sort(grid,order,spare,0); los_grid_sort(grid,spare,order,1);
    for (u32 i = 1; i < n; i++) {   /* pieces that share a step */
        u32 moving = order[i], k = i;
        const los_grid_piece *g = &grid->piece[moving];
        for (; k && grid->piece[order[k-1]].line == g->line && grid->piece[order[k-1]].t0 > g->t0; k--)
            order[k] = order[k-1];
        order[k] = moving;
    }
    grid->count = 0;
    for (u32 i = 0; i < n;) {
        const los_grid_piece *g = &grid->piece[order[i]];
        u32 line = g->line, axis = line & 1, end = i;   /* end: the last piece the line can stop at */
        float from[2] = {g->t0,g->z0}, to[2] = {g->t1,g->z1}, at[2] = {g->t1,g->z1}, lo = -1e30f, hi = 1e30f;
        for (u32 k = i+1; k < n; k++) {
            const los_grid_piece *next = &grid->piece[order[k]];
            if (next->line != line || !los_close(next->t0,at[0],LOS_GRID_GAP) || !los_close(next->z0,at[1],1)) break;
            float along = at[0]-from[0], reach = next->t1-from[0];
            if (along > 0) {
                float least = (at[1]-LOS_GRID_UNDER-from[1])/along, most = (at[1]+LOS_GRID_OVER-from[1])/along;
                if (least > lo) lo = least;
                if (most < hi) hi = most;
                if (lo > hi) break;
            }
            at[0] = next->t1; at[1] = next->z1;
            if (!(reach > 0)) continue;
            float slope = (at[1]-from[1])/reach;
            if (slope >= lo && slope <= hi) { end = k; to[0] = at[0]; to[1] = at[1]; }   /* a dip may only be passed over */
        }
        i = end+1;
        float c = (float)(grid->first[axis]+(int)(line/2))*grid->spacing;
        if (!emit(out,frame,axis,c,from,to)) return 0;
    }
    return 1;
}

#endif
