/* The sight mesh from our own copy of the map (los_world.h), at full detail however fast the unit moves: the radial sweep
 * (los_sweep.h) for the lattice, one traced ray per step for where the boundary crosses between two points, then the shapes
 * to draw (los_build.h; only the field of los_soft.h while the view moves), all on threads of our own (los_workers.h). [los] sweep=0 turns it off.
 *
 * The query thread copies everything that goes in (the unit, smoke, the zones' rules), starts the work, and publishes the
 * finished frame in a later callback; meanwhile the last one stays on screen. The threads see neither game objects nor
 * anything the query thread changes while they run: the map's triangles are only replaced when they are done
 * (los_world_begin). While the map is being copied, or when it cannot be, los_mesh_update says no and the engine answers
 * point by point as before (los_update.h). */
#ifndef WGMOD_LOS_MESH_JOB_H
#define WGMOD_LOS_MESH_JOB_H

#include "los_glide.h"

/* Between two starts for a unit that moves: half as long again as the last mesh took, within these. */
#define LOS_MESH_PERIOD_MS 50
#define LOS_MESH_PERIOD_MAX_MS 100
#define LOS_MESH_LOAD_US 1500            /* of the callback's time for copying the map, until that is done */
#define LOS_MESH_SPOKES 32               /* per chunk */
#define LOS_MESH_ROWS 8
#define LOS_MESH_EDGES 32
#define LOS_MESH_DENSITY 1               /* spokes per cell at the rim: what they get wrong, los_mesh_settle mends */

/* All a mesh depends on. */
typedef struct {
    u32 id, cells, maps, epoch;
    float units, origin[3], minimum, radius, reach;      /* reach: what the lattice has room for, los_mesh_reach */
    los_ground_context ground;           /* values only, its spatial pointer cleared */
    los_detection_profile detection;
    los_type_rules rules;
} los_mesh_input;
static struct {
    los_mesh_input asked, shown;         /* of frame, and of the last one published; maps 0: of none */
    los_overlay_frame frame;
    los_world world;                     /* the copy's tables, with the smoke as it was */
    los_sweep_query query;
    u32 eyes, started, shown_started;    /* ticks: when frame was started, and the one published */
    int have, pending;                   /* frame holds a finished mesh; it has not been published yet */
    int soft;                            /* frame was started while the view was moving: nothing exact (los_soft.h) */
    int built;                           /* the back set of layers is frame's: until it is published, once */
    los_build build;
    u32 refused;                         /* the map a job failed on */
    void *stamps; u32 stamps_capacity, stamps_map;
    u8 swept[LOS_OVERLAY_MAX_POINTS], state[LOS_OVERLAY_MAX_POINTS];     /* the sweep's answers, and those after los_mesh_settle */
    u8 seer[LOS_OVERLAY_MAX_POINTS];
    float height[LOS_OVERLAY_MAX_POINTS];
    float ridge[LOS_OVERLAY_MAX_POINTS]; /* of the points los_mesh_settle traced: how far off the terrain in the way is, or below 0 */
    los_tracer tracer[LOS_WORKERS_MAX];
    los_sweep_scratch scratch[LOS_WORKERS_MAX];
} g_los_mesh_job;
static u32 g_los_mesh_log_tick;
#define LOS_MESH_NO_HEIGHT 1e9f

static const float *los_mesh_eye(u32 eye)
{
    const los_ground_context *ground = &g_los_mesh_job.asked.ground;
    return ground->garrison.count ? ground->garrison.eye[eye] : ground->eye;
}

/* ---- on the threads ---- */

/* Whether any eye sees a point, the likely one first: 1 or 2, as a point's state; 0 when that cannot be told. ridge: how far
 * off terrain hides it from the last eye asked, or below 0; or null. */
static u32 los_mesh_sees(los_tracer *tracer, const float *to, u32 likely, float *ridge)
{
    if (ridge) *ridge = -1;
    const los_sweep_query *q = &g_los_mesh_job.query;
    for (u32 i = 0; i < g_los_mesh_job.eyes; i++) {
        const float *eye = los_mesh_eye(i == 0 ? likely : i <= likely ? i-1 : i);
        los_trace_query line = {{eye[0],eye[1],eye[2]},{to[0],to[1],to[2]},q->range,q->minimum,q->relief};
        los_trace_result result;
        if (los_trace(tracer,&g_los_mesh_job.world,&g_los_mesh_job.asked.rules,&line,0,&result) != LOS_TRACE_OK) return 0;
        if (ridge) *ridge = result.relief;
        if (result.state == 1) return 1;
    }
    return 2;
}
/* As los_mesh_sees for one eye, but of the terrain only what lies around distance *ridge (below 0: nothing) is looked at:
 * what hides a point nearby mostly hides this one. So 2 is certain, and 1 is not. *ridge becomes this point's own. */
#define LOS_MESH_RIDGE 4096.0f
static u32 los_mesh_sees_past(los_tracer *tracer, const float *to, float *ridge)
{
    const los_sweep_query *q = &g_los_mesh_job.query;
    const float *eye = los_mesh_eye(0);
    los_trace_query line = {{eye[0],eye[1],eye[2]},{to[0],to[1],to[2]},q->range,q->minimum,q->relief};
    los_trace_result result;
    float relief = -1, at = *ridge;
    if (at >= 0) {
        float d[3] = {to[0]-eye[0],to[1]-eye[1],to[2]-eye[2]}, length = wg_sqrt(d[0]*d[0]+d[1]*d[1]+d[2]*d[2]);
        float wide = LOS_MESH_RIDGE+at*.1f, from = at-wide, until = at+wide, part[2][3];
        if (from < 0) from = 0;
        if (until > length) until = length;
        if (until-from > 1) {
            for (u32 i = 0; i < 3; i++) { part[0][i] = eye[i]+d[i]*(from/length); part[1][i] = eye[i]+d[i]*(until/length); }
            float nearest = los_trace_relief(&g_los_mesh_job.world,part[0],part[1]);
            if (nearest < 1) relief = from+(until-from)*nearest;
        }
    }
    if (los_trace(tracer,&g_los_mesh_job.world,&g_los_mesh_job.asked.rules,&line,&relief,&result) != LOS_TRACE_OK) return 0;
    *ridge = result.relief;
    return result.state;
}
/* The sweep looks a little beside each point, by an amount that changes with every step of the eye, so next to the boundary
 * its answers flip to and fro under way. There each point gets a ray of its own. */
static void los_mesh_settle(los_tracer *tracer, u32 from, u32 to)
{
    const los_overlay_frame *frame = &g_los_mesh_job.frame;
    const los_overlay_header *h = &frame->header;
    const u8 *swept = g_los_mesh_job.swept;
    u32 cells = h->cells, width = cells+1;
    float near = -1;                                            /* the last ridge that hid a point */
    for (u32 y = from; y < to; y++) for (u32 x = 0; x <= cells; x++) {
        u32 i = y*width+x, state = swept[i], differs = 0;
        g_los_mesh_job.state[i] = (u8)state;
        float z = g_los_mesh_job.height[i];
        if (!state || z >= LOS_MESH_NO_HEIGHT) continue;        /* no height: beyond the disk */
        for (u32 v = y ? y-1 : 0; v <= y+1 && v <= cells; v++) for (u32 u = x ? x-1 : 0; u <= x+1 && u <= cells; u++)
            differs |= swept[v*width+u] == 3-state;
        if (!differs) continue;
        float ox, oy;
        los_overlay_lattice(frame,x,y,&ox,&oy);
        float at[3] = {h->origin[0]+ox,h->origin[1]+oy,z+g_los_ground_offset[2]};
        float *ridge = &g_los_mesh_job.ridge[i];
        *ridge = near;
        u32 exact = state == 2 && near >= 0 && g_los_mesh_job.eyes == 1 ? los_mesh_sees_past(tracer,at,ridge) : 0;
        if (exact != 2) exact = los_mesh_sees(tracer,at,g_los_mesh_job.seer[i],ridge);
        if (*ridge >= 0) near = *ridge;
        if (exact) g_los_mesh_job.state[i] = (u8)exact;
    }
}

/* The lattice as a frame's points. Beyond the disk a point keeps its own ground's height but the rim's answer. */
static void los_mesh_rows(u32 from, u32 to)
{
    los_overlay_frame *frame = &g_los_mesh_job.frame;
    const los_overlay_header *h = &frame->header;
    for (u32 y = from; y < to; y++) for (u32 x = 0; x <= h->cells; x++) {
        u32 i = y*(h->cells+1)+x;
        los_overlay_point *p = &frame->points[i];
        p->state = g_los_mesh_job.state[i] ? g_los_mesh_job.state[i] : 4;
        if (p->state == 4) continue;
        float ox, oy;
        los_overlay_lattice(frame,x,y,&ox,&oy);
        p->position[0] = h->origin[0]+ox; p->position[1] = h->origin[1]+oy;
        float z = g_los_mesh_job.height[i];
        p->position[2] = z < LOS_MESH_NO_HEIGHT ? z : los_world_height(&g_los_mesh_job.world,p->position[0],p->position[1]);
    }
}

static void los_mesh_decorations(void)
{
    los_overlay_frame *frame = &g_los_mesh_job.frame;
    for (u32 i = 0, n = los_overlay_decoration_points(frame); i < n; i++) {
        los_overlay_point *p;
        if (los_overlay_place(frame,i,&p)) continue;
        p->position[2] = los_world_height(&g_los_mesh_job.world,p->position[0],p->position[1]);
        p->state = 1;
    }
}

/* For the field: where the boundary crosses between a point and the next of its row and of its column, both within the disk. */
#define LOS_MESH_CROSS_ROUNDS 4          /* to a sixteenth of a cell */
static u8 los_mesh_crossing(los_tracer *tracer, u32 a, u32 b)
{
    const los_overlay_point *p = &g_los_mesh_job.frame.points[a], *q = &g_los_mesh_job.frame.points[b];
    if (!los_soft_known(p) || q->state != 3-p->state || g_los_mesh_job.height[a] >= LOS_MESH_NO_HEIGHT ||
        g_los_mesh_job.height[b] >= LOS_MESH_NO_HEIGHT) return 0;
    u32 likely = g_los_mesh_job.seer[p->state == 1 ? a : b], low = 0, size = 256;
    float ridge = g_los_mesh_job.ridge[p->state == 1 ? b : a];  /* seldom another is in the way, and then it is still between the two */
    for (u32 round = 0; round < LOS_MESH_CROSS_ROUNDS; round++) {
        size /= 2;
        float part = (float)(low+size)/256;
        float to[3] = {p->position[0]+(q->position[0]-p->position[0])*part,p->position[1]+(q->position[1]-p->position[1])*part,0};
        to[2] = los_world_height(&g_los_mesh_job.world,to[0],to[1])+g_los_ground_offset[2];
        float near = ridge;
        if ((g_los_mesh_job.eyes == 1 ? los_mesh_sees_past(tracer,to,&near) : los_mesh_sees(tracer,to,likely,0)) == p->state) low += size;
    }
    return (u8)(low+size/2);
}
static void los_mesh_cross(los_tracer *tracer, u32 from, u32 to)
{
    u32 cells = g_los_mesh_job.frame.header.cells, width = cells+1;
    for (u32 y = from; y < to; y++) for (u32 x = 0; x < width; x++) {
        u32 i = y*width+x;
        g_los_soft_work.right[i] = x < cells ? los_mesh_crossing(tracer,i,i+1) : 0;
        g_los_soft_work.up[i] = y < cells ? los_mesh_crossing(tracer,i,i+width) : 0;
    }
}

/* Where between its two points the boundary crosses an edge, to one displayed metre, as los_contour_sample asks the engine. */
static void los_mesh_edge(los_tracer *tracer, los_contour_edge *edge)
{
    const los_overlay_frame *frame = &g_los_mesh_job.frame;
    const los_overlay_header *h = &frame->header;
    const los_overlay_point *a = &frame->points[edge->a], *b = &frame->points[edge->b];
    u32 likely = g_los_mesh_job.seer[a->state == 1 ? edge->a : edge->b];
    float dx = b->position[0]-a->position[0], dy = b->position[1]-a->position[1], squared = dx*dx+dy*dy, low = 0, high = 1;
    for (u32 round = 0; round < 8; round++) {
        float part = (low+high)*.5f, at[2] = {a->position[0]+dx*part,a->position[1]+dy*part};
        float height = los_world_height(&g_los_mesh_job.world,at[0],at[1]), ground = height;
        float rx = at[0]-h->origin[0], ry = at[1]-h->origin[1], far = rx*rx+ry*ry;
        if (far > h->radius*h->radius) {
            float scale = h->radius*.99999988f/wg_sqrt(far);
            at[0] = h->origin[0]+rx*scale; at[1] = h->origin[1]+ry*scale;
            ground = los_world_height(&g_los_mesh_job.world,at[0],at[1]);
        }
        float to[3] = {at[0],at[1],ground+g_los_ground_offset[2]};
        u32 state = los_mesh_sees(tracer,to,likely,0);
        if (!state) return;
        edge->fraction = part; edge->height = height;
        if (state == a->state) low = part; else high = part;
        if ((high-low)*(high-low)*squared <= h->units_per_metre*h->units_per_metre) return;
    }
}

/* The boundary's edges in the finest lattice: a finished frame draws no coarser patch that it crosses. */
static u32 los_mesh_find_edges(void)
{
    los_overlay_frame *frame = &g_los_mesh_job.frame;
    u32 cells = frame->header.cells, width = cells+1;
    const u8 *state = g_los_mesh_job.state;
    for (u32 y = 0; y < width; y++) for (u32 x = 0; x < width; x++) {
        u32 i = y*width+x, other = 3-state[i];
        if (!state[i]) continue;
        if (x && state[i-1] == other) los_contour_enter(frame,i-1,i);
        if (y && state[i-width] == other) los_contour_enter(frame,i-width,i);
        if (y && x < cells && state[i-cells] == other) los_contour_enter(frame,i-cells,i);
    }
    return frame->header.edge_count;
}

static u32 los_mesh_chunks(u32 items, u32 size) { return (items+size-1)/size; }
static u32 los_mesh_end(u32 number, u32 size, u32 items) { u32 end = (number+1)*size; return end < items ? end : items; }

/* One phase per eye, then these. While the view moves the field (los_soft.h) is the last. */
enum {
    LOS_MESH_SETTLE,                     /* the points next to the boundary once more */
    LOS_MESH_POINTS,                     /* the frame's points and rings */
    LOS_MESH_CROSS, LOS_MESH_SEED, LOS_MESH_SPREAD, LOS_MESH_FIELD = LOS_MESH_SPREAD+LOS_SOFT_SPREAD,
    LOS_MESH_SOFT_PHASES,
    LOS_MESH_BOUNDARY = LOS_MESH_SOFT_PHASES, LOS_MESH_PATCHES, LOS_MESH_LAYERS,
    LOS_MESH_PHASES
};
static u32 los_mesh_phase(u32 phase)
{
    los_sweep_query *q = &g_los_mesh_job.query;
    u32 eyes = g_los_mesh_job.eyes;
    if (phase < eyes) {
        memcpy(q->eye,los_mesh_eye(phase),sizeof q->eye);
        for (u32 i = 0; i < LOS_WORKERS_MAX; i++) g_los_mesh_job.scratch[i].eye = (u8)phase;
        return los_mesh_chunks(los_sweep_spokes(q),LOS_MESH_SPOKES);
    }
    phase -= eyes;
    if (phase < LOS_MESH_FIELD) return los_mesh_chunks(q->cells+1,LOS_MESH_ROWS)+(phase == LOS_MESH_POINTS);
    los_overlay_header *h = &g_los_mesh_job.frame.header;
    if (phase == LOS_MESH_FIELD) {
        h->field = h->sampled = h->complete = 1;
        h->next = los_overlay_point_count(&g_los_mesh_job.frame)+los_overlay_decoration_points(&g_los_mesh_job.frame);
        return los_soft_blocks(h->cells);
    }
    if (phase == LOS_MESH_BOUNDARY) return los_mesh_chunks(los_mesh_find_edges(),LOS_MESH_EDGES);
    if (phase == LOS_MESH_PATCHES) { h->edge_next = h->edge_count; return 1; }
    return LOS_LAYERS;
}
static int los_mesh_chunk(u32 worker, u32 phase, u32 number)
{
    const los_sweep_query *q = &g_los_mesh_job.query;
    los_sweep_scratch *scratch = &g_los_mesh_job.scratch[worker];
    u32 eyes = g_los_mesh_job.eyes;
    if (phase < eyes) {
        u32 spokes = los_sweep_spokes(q), end = los_mesh_end(number,LOS_MESH_SPOKES,spokes);
        for (u32 i = number*LOS_MESH_SPOKES; i < end; i++)
            if (!los_sweep_spoke(scratch,&g_los_mesh_job.world,&g_los_mesh_job.asked.rules,q,i,g_los_mesh_job.swept)) return 0;
        if (end == spokes) los_sweep_centre(scratch->tracer,&g_los_mesh_job.world,&g_los_mesh_job.asked.rules,q,g_los_mesh_job.swept);
        return 1;
    }
    phase -= eyes;
    if (phase < LOS_MESH_FIELD) {
        u32 rows = q->cells+1, from = number*LOS_MESH_ROWS, to = los_mesh_end(number,LOS_MESH_ROWS,rows);
        if (from >= rows) los_mesh_decorations();
        else if (phase == LOS_MESH_SETTLE) los_mesh_settle(scratch->tracer,from,to);
        else if (phase == LOS_MESH_POINTS) los_mesh_rows(from,to);
        else if (phase == LOS_MESH_CROSS) los_mesh_cross(scratch->tracer,from,to);
        else for (u32 y = from; y < to; y++) {
            if (phase == LOS_MESH_SEED) los_soft_seed(&g_los_mesh_job.frame,y);
            else los_soft_spread(&g_los_mesh_job.frame,phase-LOS_MESH_SPREAD,y);
        }
    } else if (phase == LOS_MESH_FIELD) {
        los_overlay_frame *frame = &g_los_mesh_job.frame;
        u32 blocks = los_soft_blocks(q->cells), end = number+1 == blocks ? q->cells+1 : (number+1)*LOS_SOFT_BLOCK;
        for (u32 y = number*LOS_SOFT_BLOCK; y < end; y++) los_soft_row(frame,y);
        for (u32 x = 0; x < blocks; x++) los_soft_block(frame,x,number);
    } else if (phase == LOS_MESH_BOUNDARY) {
        u32 edges = g_los_mesh_job.frame.header.edge_count, end = los_mesh_end(number,LOS_MESH_EDGES,edges);
        for (u32 i = number*LOS_MESH_EDGES; i < end; i++) los_mesh_edge(scratch->tracer,&g_los_mesh_job.frame.edges[i]);
    } else if (phase == LOS_MESH_PATCHES) los_overlay_cache_mesh(&g_los_mesh_job.build,&g_los_mesh_job.frame);
    else {
        /* One that does not fit is the render thread's (overflow). */
        los_record_set *set = &g_los_sets[g_los_set.back];
        los_build_layer(&g_los_mesh_job.build,&g_los_mesh_job.frame,(int)number,&set->key,&set->layer[number],0);
    }
    return 1;
}

/* ---- on the query thread ---- */

/* The same unit, mode and lattice, so that one mesh can follow the other on screen. */
static int los_mesh_follows(const los_mesh_input *a, const los_mesh_input *b)
{
    return a->id == b->id && a->cells == b->cells && a->maps == b->maps && a->units == b->units &&
        a->detection.mode == b->detection.mode;
}
/* Nothing changed that would show: half a displayed metre for the eye, as little for the distances. */
static int los_mesh_same(const los_mesh_input *a, const los_mesh_input *b)
{
    const los_ground_context *g = &a->ground, *f = &b->ground;
    float near = a->units*.5f;
    for (u32 i = 0; i < 3; i++) if (!los_close(g->eye[i],f->eye[i],near) || !los_close(a->origin[i],b->origin[i],near)) return 0;
    return los_mesh_follows(a,b) && a->epoch == b->epoch && g->kind == f->kind && g->relief == f->relief &&
        los_close(g->range,f->range,near) && los_close(a->radius,b->radius,near) && a->minimum == b->minimum &&
        los_detection_equal(&a->detection,&b->detection) && los_garrison_equal(&g->garrison,&f->garrison) &&
        !memcmp(&a->rules,&b->rules,sizeof a->rules);
}

static int los_mesh_stamps(void)
{
    u32 zones = g_los_world.zones.count, each = (zones+1)*4, threads = g_los_work.threads ? g_los_work.threads : 1;
    void *before = g_los_mesh_job.stamps;
    if (!los_world_room(&g_los_mesh_job.stamps,&g_los_mesh_job.stamps_capacity,each*threads)) return 0;
    if (before == g_los_mesh_job.stamps && g_los_mesh_job.stamps_map == g_los_world_of.maps) return 1;
    g_los_mesh_job.stamps_map = g_los_world_of.maps;
    memset(g_los_mesh_job.stamps,0,each*threads);
    for (u32 i = 0; i < threads; i++) {
        g_los_mesh_job.tracer[i].stamp = (u32 *)g_los_mesh_job.stamps+i*(zones+1); g_los_mesh_job.tracer[i].now = 0;
        g_los_mesh_job.scratch[i].tracer = &g_los_mesh_job.tracer[i];
        g_los_mesh_job.scratch[i].heights = g_los_mesh_job.height; g_los_mesh_job.scratch[i].seers = g_los_mesh_job.seer;
    }
    return 1;
}

static int los_mesh_start(const los_mesh_input *want, const los_unit *unit, u32 tick, int soft, long long seen)
{
    los_work_make_threads();
    if (!los_mesh_stamps()) return 0;
    g_los_mesh_job.asked = *want; g_los_mesh_job.have = g_los_mesh_job.pending = 0; g_los_mesh_job.started = tick;
    g_los_mesh_job.world = g_los_world;
    g_los_mesh_job.eyes = want->ground.garrison.count ? want->ground.garrison.count : 1;
    los_overlay_frame *frame = &g_los_mesh_job.frame;
    los_overlay_lay_out(frame,unit,want->origin,want->radius,want->reach,want->cells,tick,&want->detection,1);
    frame->header.soft = (u32)soft; frame->header.seen = seen; g_los_mesh_job.soft = soft;
    float unused;
    los_overlay_ring_direction(LOS_OVERLAY_RING-1,&unused,&unused);   /* its table is filled as it is asked for: now, here */
    los_sweep_query *q = &g_los_mesh_job.query;
    memset(q,0,sizeof *q);
    for (u32 i = 0; i < 2; i++) { q->origin[i] = frame->header.origin[i]; q->grid[i] = frame->header.grid[i]; }
    q->density = LOS_MESH_DENSITY; q->step = frame->header.step; q->cells = want->cells; q->stride = los_overlay_frame_stride(frame);
    q->radius = want->radius; q->range = want->ground.range; q->minimum = want->minimum; q->relief = want->ground.relief;
    u32 points = los_overlay_point_count(frame);
    memset(g_los_mesh_job.swept,0,points); memset(g_los_mesh_job.seer,0,points);
    memset(g_los_mesh_job.height,0x7F,points*sizeof g_los_mesh_job.height[0]);   /* 3e38: no height yet */
    memset(frame->ring,0,sizeof frame->ring); memset(frame->edge_hash,0,sizeof frame->edge_hash);
    los_record_set *set = &g_los_sets[g_los_set.back];
    set->valid = g_los_mesh_job.built = 0;
    set->key.opacity = g_los_overlay_opacity; set->key.metres = g_los_overlay_grid_metres;
    los_work_start((los_work){los_mesh_chunk,los_mesh_phase,g_los_mesh_job.eyes+(soft ? LOS_MESH_SOFT_PHASES : LOS_MESH_PHASES)});
    return 1;
}

/* A job that has ended: a finished frame, or a map not to try again. */
static void los_mesh_collect(void)
{
    if (LOS_GET(running) || g_los_mesh_job.have || !g_los_mesh_job.asked.maps) return;
    if (LOS_GET(failed)) {
        g_los_mesh_job.refused = g_los_mesh_job.asked.maps;
        log_s("dui: LOS mesh: a sweep failed; the game answers on this map from now on\n");
    }
    if (LOS_GET(failed) || LOS_GET(cancelled)) { g_los_mesh_job.asked.maps = 0; return; }
    g_los_mesh_job.have = g_los_mesh_job.pending = 1; g_los_mesh_job.built = !g_los_mesh_job.soft;
}

/* Only while no work is under way. */
static u32 los_mesh_period(void)
{
    u32 ms = los_elapsed_us(g_los_work.began,g_los_work.ended)/1000*3/2;
    return ms < LOS_MESH_PERIOD_MS ? LOS_MESH_PERIOD_MS : ms > LOS_MESH_PERIOD_MAX_MS ? LOS_MESH_PERIOD_MAX_MS : ms;
}

/* How often the selected unit's position changed, and how many meshes were started and shown since the last report. */
static void los_motion_report(u32 tick)
{
    static u32 last;
    u32 steps = g_los_motion_stats.steps, since = tick-last;
    if (!g_los_profile || since < 1000) return;
    last = tick;
    if (steps && since < 3000) {
        sbuf b = SBUF(256);
        sb_s(&b,"dui: LOS motion over_ms="); sb_u(&b,since);
        sb_s(&b," steps="); sb_u(&b,steps); sb_s(&b," step_ms="); sb_u(&b,g_los_motion_stats.step_ms/steps);
        sb_s(&b," longest_ms="); sb_u(&b,g_los_motion_stats.longest_ms);
        sb_s(&b," started="); sb_u(&b,g_los_motion_stats.starts); sb_s(&b," shown="); sb_u(&b,g_los_motion_stats.shown);
        sb_log(&b);
    }
    memset(&g_los_motion_stats,0,sizeof g_los_motion_stats);
}

static void los_mesh_report(u32 tick)
{
    if (!g_los_profile || tick-g_los_mesh_log_tick < 1000) return;
    g_los_mesh_log_tick = tick;
    const los_overlay_header *h = &g_los_mesh_job.frame.header;
    sbuf b = SBUF(256);
    sb_s(&b,"dui: LOS mesh age_ms="); sb_u(&b,tick-h->started_tick);
    sb_s(&b," wall_ms="); sb_f(&b,(float)los_elapsed_us(g_los_work.began,g_los_work.ended)/1000,1);
    sb_s(&b," work_ms="); sb_f(&b,(float)LOS_GET(busy_us)/1000,1); sb_s(&b," threads="); sb_u(&b,g_los_work.threads);
    sb_s(&b," cells="); sb_u(&b,h->cells); sb_s(&b," eyes="); sb_u(&b,g_los_mesh_job.eyes);
    sb_s(&b," edges="); sb_u(&b,h->edge_count); sb_s(&b," overflow="); sb_u(&b,h->edge_overflow);
    sb_s(&b," smoke="); sb_u(&b,g_los_mesh_job.world.obstacles);
    sb_log(&b);
}

/* Whether the copy of the map can be used now; goes on with it while it is not complete. */
static int los_mesh_world(long long start)
{
    if (!los_world_begin()) return 0;
    if (!los_world_load(start,LOS_MESH_LOAD_US) || !los_world_obstacles()) return 0;
    return g_los_mesh_job.refused != g_los_world_of.maps;
}

/* Whether the view has moved a little while ago: the exact mesh is for one that stays. */
#define LOS_MESH_REST_MS 400             /* a helicopter that stops still changes its height for a while */
static int los_mesh_moving(const los_mesh_input *want, u32 tick, int gliding)
{
    static u32 id, map, moved;
    static float at[3];
    float still = want->units*LOS_GLIDE_STILL;
    int here = los_close(at[0],want->origin[0],still) && los_close(at[1],want->origin[1],still) && los_close(at[2],want->origin[2],still);
    if (id != want->id || map != want->maps) moved = tick-LOS_MESH_REST_MS;
    else if (!here || gliding) moved = tick;
    if (id != want->id || map != want->maps || !here) memcpy(at,want->origin,sizeof at);
    id = want->id; map = want->maps;
    return tick-moved < LOS_MESH_REST_MS;
}

/* A helicopter's sight range changes with its height, all the time on uneven ground. The lattice's points stay where they are
 * through small changes, so that one mesh can follow the other. */
#define LOS_MESH_REACH_LEAST .92f
#define LOS_MESH_REACH_SPARE 1.04f
static float los_mesh_reach(const los_mesh_input *asked, const los_mesh_input *want, int gliding)
{
    if (!los_mesh_follows(asked,want)) return want->radius;
    if (want->radius <= asked->reach && want->radius >= asked->reach*LOS_MESH_REACH_LEAST) return asked->reach;
    return gliding ? want->radius*LOS_MESH_REACH_SPARE : want->radius;
}

static int los_mesh_update(const los_unit *unit, const los_ground_context *ground, const los_detection_profile *detection,
                           float radius, long long start)
{
    static los_mesh_input want;
    const los_type_rules *rules = 0;
    los_mesh_collect();
    /* The view of a unit on the move glides; the mouse and a garrison's positions are taken as they are. */
    float now[LOS_GLIDE_VALUES] = {ground->snapshot[0],ground->snapshot[1],ground->snapshot[2],ground->range,radius,ground->forest}, at[LOS_GLIDE_VALUES];
    int gliding = 0;
    memcpy(at,now,sizeof at);
    if (g_los_sweep && ground->obstacles && radius > 0 && los_mesh_world(start)) {
        if (unit->id == LOS_CURSOR_ID || ground->garrison.count) g_los_glide.last = 0;
        else gliding = los_glide(unit->id,g_los_world_of.maps*4+detection->mode,now,los_units_per_metre(),start,at);   /* another mode is no change of the unit's */
        rules = los_world_rules_for(ground->kind,at[LOS_GLIDE_FOREST]);
    }
    if (!rules) {
        if (LOS_GET(running)) LOS_SET(cancelled,1);
        else { g_los_mesh_job.asked.maps = 0; g_los_mesh_job.have = g_los_mesh_job.pending = 0; }
        return 0;
    }
    u32 tick = GetTickCount();
    want.id = unit->id; want.cells = g_los_overlay_cells; want.maps = g_los_world_of.maps; want.epoch = g_los_world_of.obstacle_epoch;
    want.units = los_units_per_metre(); want.minimum = *g_los_overlay_minimum_range; want.radius = at[LOS_GLIDE_RADIUS];
    memcpy(want.origin,at,sizeof want.origin);
    want.ground = *ground; want.ground.spatial = 0;
    want.ground.range = at[LOS_GLIDE_RANGE]; want.ground.forest = at[LOS_GLIDE_FOREST];
    want.detection = *detection; want.rules = *rules;
    los_unit seen = *unit;
    for (u32 i = 0; i < 3; i++) {
        float d = at[i]-now[i];
        want.ground.snapshot[i] += d; want.ground.eye[i] += d; seen.position[i] += d; seen.eye[i] += d;
    }
    los_motion_report(tick);
    int moving = los_mesh_moving(&want,tick,gliding);
    want.reach = los_mesh_reach(&g_los_mesh_job.asked,&want,gliding);
    g_los_overlay_work.header.active = 0;        /* the engine's own sweep, if one was under way, is not continued */
    int follows = los_mesh_follows(&g_los_mesh_job.asked,&want), same = follows && los_mesh_same(&g_los_mesh_job.asked,&want);
    if (g_los_mesh_job.soft && !moving) same = 0;          /* arrived: once more, from exactly there and with its boundary */
    const los_overlay_header *shown = &g_los_overlay_published.header;
    if (g_los_mesh_job.have && !follows) g_los_mesh_job.have = g_los_mesh_job.pending = 0;
    /* Taken down in between (Alt let go) or replaced by the engine's sweep (MESH off), and nothing changed since. */
    if (g_los_mesh_job.have && same && !(shown->active && shown->mesh && shown->shooter_id == unit->id &&
        shown->started_tick == g_los_mesh_job.shown_started && shown->detection.mode == detection->mode))
        g_los_mesh_job.pending = 1;
    if (g_los_mesh_job.pending && los_overlay_publish_frame(&g_los_mesh_job.frame,tick,1,g_los_mesh_job.built)) {
        g_los_mesh_job.pending = g_los_mesh_job.built = 0; g_los_mesh_job.shown = g_los_mesh_job.asked;
        g_los_mesh_job.shown_started = g_los_mesh_job.started; g_los_motion_stats.shown++;
        los_mesh_report(tick);
    } else los_overlay_keep_alive(tick,unit->id);
    los_overlay_follow_published();
    if (LOS_GET(running)) {
        if (!follows) LOS_SET(cancelled,1);
    } else if (!same && !g_los_mesh_job.pending && (!follows || tick-g_los_mesh_job.started >= los_mesh_period())) {
        if (!los_mesh_start(&want,&seen,tick,moving,start)) { g_los_mesh_job.refused = g_los_world_of.maps; return 0; }
        g_los_motion_stats.starts++;
    }
    if (LOS_GET(running) && !g_los_work.threads) los_work_run(0,start,g_los_overlay_budget);
    return 1;
}
#endif
