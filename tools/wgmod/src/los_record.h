/* The mesh, once built, kept as finished quads. Render thread only.
 *
 * The hidden-ground fill, grid, boundary and rings only change when the producer publishes a sweep or a setting does, at
 * most about ten times a second, yet they were clipped, cut into grid lines and widened again for every frame. They are
 * now recorded once and replayed: a frame only copies vertices, and skips the batches that are off screen.
 *
 * Grid lines are also joined. Every terrain triangle contributes its own piece of each line crossing it, so a line over
 * hidden ground was hundreds of quads; pieces that follow each other within a small height error become one
 * (los_grid_flush). Included by los_overlay_draw.h before its quad writers. */
#ifndef WGMOD_LOS_RECORD_H
#define WGMOD_LOS_RECORD_H

#define LOS_BATCH_QUADS   64      /* quads per engine allocation */
#define LOS_RECORD_CHUNKS 3072
#define LOS_RECORD_QUADS  (LOS_RECORD_CHUNKS*LOS_BATCH_QUADS)
typedef struct { float p[4][3]; u32 colour; } los_recorded_quad;
static los_recorded_quad g_los_recorded[LOS_RECORD_QUADS];

/* What a recording was made of. Compared as a whole, so it is always cleared first. */
typedef struct {
    u32 shooter, mode, mesh, rings, opacity, grid, sequence;
} los_record_key;
static struct {
    los_record_key key;
    u32 count, tick, cost_ms;
    int on, valid, overflow;              /* on: quads go to the recording. overflow: it did not fit, draw as before */
} g_los_record;

/* The box of every 64 recorded quads. */
static float g_los_record_box[LOS_RECORD_CHUNKS][2][3];

static int los_record_quad(const float *a, const float *b, const float *c, const float *d, u32 colour)
{
    if (g_los_record.count == LOS_RECORD_QUADS) { g_los_record.overflow = 1; return 0; }
    u32 at = g_los_record.count++;
    los_recorded_quad *q = &g_los_recorded[at];
    float (*box)[3] = g_los_record_box[at/LOS_BATCH_QUADS];
    const float *p[4] = {a,b,c,d};
    if (at%LOS_BATCH_QUADS == 0) for (u32 k = 0; k < 3; k++) box[0][k] = box[1][k] = a[k];
    for (u32 i = 0; i < 4; i++) for (u32 k = 0; k < 3; k++) {
        float v = p[i][k];
        q->p[i][k] = v;
        if (v < box[0][k]) box[0][k] = v;
        if (v > box[1][k]) box[1][k] = v;
    }
    q->colour = colour;
    return 1;
}

/* The camera the UI thread last wrote (view.h); it can be a frame old, so chunks count as visible up to a third past the
 * screen's edge. Without a fresh one everything is drawn. */
#define LOS_CULL_MARGIN 1.35f
#define LOS_CULL_FRESH_MS 100
static int los_record_camera(float *m)
{
    if (!g_view_eye_set || GetTickCount()-g_view_eye_tick > LOS_CULL_FRESH_MS) return 0;
    for (u32 i = 0; i < 16; i++) m[i] = g_view_clip[i];
    return 1;
}

static int los_record_visible(const float *m, float box[2][3])
{
    u32 out[5] = {0,0,0,0,0};
    for (u32 i = 0; i < 8; i++) {
        float p[3] = {box[i & 1][0],box[i >> 1 & 1][1],box[i >> 2][2]+26};
        float x = p[0]*m[0]+p[1]*m[4]+p[2]*m[8]+m[12], y = p[0]*m[1]+p[1]*m[5]+p[2]*m[9]+m[13];
        float w = p[0]*m[3]+p[1]*m[7]+p[2]*m[11]+m[15], edge = w*LOS_CULL_MARGIN;
        out[0] += x > edge; out[1] += x < -edge; out[2] += y > edge; out[3] += y < -edge; out[4] += w <= 0;
    }
    for (u32 i = 0; i < 5; i++) if (out[i] == 8) return 0;   /* the whole box on the far side of one plane */
    return 1;
}

static int los_record_replay(void *batch)
{
    float camera[16];
    int cull = los_record_camera(camera);
    for (u32 at = 0; at < g_los_record.count; at += LOS_BATCH_QUADS) {
        if (cull && !los_record_visible(camera,g_los_record_box[at/LOS_BATCH_QUADS])) continue;
        u32 n = g_los_record.count-at;
        if (n > LOS_BATCH_QUADS) n = LOS_BATCH_QUADS;
        long long start = los_profile_begin();
        u32 *vtable = (u32 *)(*(u32 *)batch);
        los_mesh_allocation allocation;
        memset(&allocation,0,sizeof allocation);
        ((fn_los_mesh_allocate)vtable[0])(batch,&allocation,n*4,n*6,0,0);
        int valid = los_mesh_allocated(&allocation,n);
        if (valid) {
            los_mesh_vertex *v = (los_mesh_vertex *)allocation.vertices;
            for (u32 i = 0; i < n; i++) {
                const los_recorded_quad *q = &g_los_recorded[at+i];
                for (u32 k = 0; k < 4; k++) los_mesh_point(v++,q->p[k][0],q->p[k][1],q->p[k][2]+26,q->colour);
                los_mesh_quad_indices(&allocation,i);
            }
        }
        ((fn_los_mesh_commit)vtable[2])(batch,allocation.handle);
        los_profile_end(start,&g_los_profile_render.submit_us,0);
        if (!valid) return 0;
    }
    return 1;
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
typedef struct { u32 line; float t0, t1, z0, z1; } los_grid_piece;   /* line: number*2 + axis, from g_los_grid.first */
static los_grid_piece g_los_grid_piece[LOS_GRID_PIECES];
static u32 g_los_grid_order[2][LOS_GRID_PIECES];
static struct { u32 count; int first[2]; float low[2], span, spacing; } g_los_grid;

/* From the disk: every line and position in it gets a small number. */
static void los_grid_begin(const los_overlay_header *h, float spacing)
{
    g_los_grid.count = 0; g_los_grid.spacing = spacing;
    g_los_grid.span = 2*h->radius;
    if (!(spacing > 0)) return;
    for (u32 axis = 0; axis < 2; axis++) {
        g_los_grid.low[axis] = h->origin[axis]-h->radius;
        g_los_grid.first[axis] = (int)(g_los_grid.low[axis]/spacing)-2;
    }
}

/* 0 when the piece does not fit the numbering or the buffer: the caller draws it on its own. */
static int los_grid_add(u32 axis, int line, const los_overlay_point *a, const los_overlay_point *b)
{
    int number = line-g_los_grid.first[axis];
    if (number < 0 || number >= LOS_GRID_LINES/2 || g_los_grid.count == LOS_GRID_PIECES) return 0;
    if (a->position[1-axis] > b->position[1-axis]) { const los_overlay_point *swap = a; a = b; b = swap; }
    los_grid_piece *g = &g_los_grid_piece[g_los_grid.count++];
    g->line = (u32)number*2+axis;
    g->t0 = a->position[1-axis]; g->t1 = b->position[1-axis];
    g->z0 = a->position[2]; g->z1 = b->position[2];
    return 1;
}

static u32 los_grid_step(const los_grid_piece *g)
{
    float t = (g->t0-g_los_grid.low[1-(g->line & 1)])/g_los_grid.span*LOS_GRID_STEPS;
    return !(t > 0) ? 0 : t >= LOS_GRID_STEPS ? LOS_GRID_STEPS-1 : (u32)t;
}

/* One counting-sort pass over the pieces' order, by step along the line or by line. */
static void los_grid_sort(const u32 *from, u32 *to, int by_line)
{
    static u32 at[LOS_GRID_LINES+1];
    memset(at,0,sizeof at);
    for (u32 i = 0; i < g_los_grid.count; i++) {
        const los_grid_piece *g = &g_los_grid_piece[from[i]];
        at[(by_line ? g->line : los_grid_step(g))+1]++;
    }
    for (u32 i = 0; i < LOS_GRID_LINES; i++) at[i+1] += at[i];
    for (u32 i = 0; i < g_los_grid.count; i++) {
        const los_grid_piece *g = &g_los_grid_piece[from[i]];
        to[at[by_line ? g->line : los_grid_step(g)]++] = from[i];
    }
}

typedef int (*los_grid_emit)(void *batch, const los_overlay_frame *frame, u32 axis, float c, const float *from,
                             const float *to, u32 *quads);

/* Joins and draws the collected pieces, line by line. A line is extended while its chord stays within LOS_GRID_UNDER and
 * LOS_GRID_OVER of every joint passed: lo and hi are the slopes that still do. */
static int los_grid_flush(void *batch, const los_overlay_frame *frame, los_grid_emit emit, u32 *quads)
{
    u32 n = g_los_grid.count, *order = g_los_grid_order[0], *spare = g_los_grid_order[1];
    for (u32 i = 0; i < n; i++) order[i] = i;
    los_grid_sort(order,spare,0); los_grid_sort(spare,order,1);
    for (u32 i = 1; i < n; i++) {   /* pieces that share a step */
        u32 moving = order[i], k = i;
        const los_grid_piece *g = &g_los_grid_piece[moving];
        for (; k && g_los_grid_piece[order[k-1]].line == g->line && g_los_grid_piece[order[k-1]].t0 > g->t0; k--)
            order[k] = order[k-1];
        order[k] = moving;
    }
    g_los_grid.count = 0;
    for (u32 i = 0; i < n;) {
        const los_grid_piece *g = &g_los_grid_piece[order[i]];
        u32 line = g->line, axis = line & 1, end = i;   /* end: the last piece the line can stop at */
        float from[2] = {g->t0,g->z0}, to[2] = {g->t1,g->z1}, at[2] = {g->t1,g->z1}, lo = -1e30f, hi = 1e30f;
        for (u32 k = i+1; k < n; k++) {
            const los_grid_piece *next = &g_los_grid_piece[order[k]];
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
        float c = (float)(g_los_grid.first[axis]+(int)(line/2))*g_los_grid.spacing;
        if (!emit(batch,frame,axis,c,from,to,quads)) return 0;
    }
    return 1;
}

#endif
