/* Moving sweeps sample the coarse lattice, then patch midpoints.
 * Every coarse patch gets five probes (a 32-cell baseline for power-of-two grids).
 * Known visibility boundaries get a FIFO ahead of uniform/curved terrain work.
 * Only visibility/surface boundaries and bent hidden terrain subdivide further.
 * The fixed queue contains values only and is owned by the query worker. */
#ifndef WGMOD_LOS_ADAPTIVE_H
#define WGMOD_LOS_ADAPTIVE_H

#define LOS_ADAPTIVE_MAX_PATCHES (LOS_OVERLAY_MAX_CELLS * LOS_OVERLAY_MAX_CELLS / 3 + 1)
static u32 g_los_adaptive_queue[LOS_ADAPTIVE_MAX_PATCHES];
static u32 g_los_adaptive_head, g_los_adaptive_tail, g_los_adaptive_probe;
static u32 g_los_adaptive_normal_head, g_los_adaptive_normal_tail;
static u32 g_los_adaptive_boundary_head, g_los_adaptive_boundary_tail;
static u32 g_los_adaptive_current, g_los_adaptive_ready;

static void los_adaptive_enqueue(const los_overlay_frame *frame, u32 x, u32 y, u32 step)
{
    u32 stride = frame->header.cells+1, base = y*stride+x;
    u32 states = (1u << frame->points[base].state) | (1u << frame->points[base+step].state) |
        (1u << frame->points[base+step*stride].state) | (1u << frame->points[base+step*stride+step].state);
    int boundary = (states & 6u) == 6u; /* Both visible and hidden, not just the disk edge. */
    /* Two FIFOs grow from opposite ends. Every patch is enqueued only once;
     * even their lifetime totals fit in the original fixed quadtree bound. */
    u32 slot = boundary ? LOS_ADAPTIVE_MAX_PATCHES-1-g_los_adaptive_boundary_tail++ :
        g_los_adaptive_normal_tail++;
    g_los_adaptive_queue[slot] = x | (y << 9) | (step << 18);
    g_los_adaptive_tail++;
}

static void los_adaptive_begin(const los_overlay_frame *frame)
{
    g_los_adaptive_head = g_los_adaptive_tail = g_los_adaptive_probe = 0;
    g_los_adaptive_normal_head = g_los_adaptive_normal_tail = 0;
    g_los_adaptive_boundary_head = g_los_adaptive_boundary_tail = 0;
    g_los_adaptive_ready = 0;
    u32 step = los_overlay_frame_stride(frame);
    if (step == 1) return;
    for (u32 y = 0; y < frame->header.cells; y += step)
        for (u32 x = 0; x < frame->header.cells; x += step)
            los_adaptive_enqueue(frame,x,y,step);
}

static int los_adaptive_split(const los_overlay_frame *frame, u32 x, u32 y, u32 step)
{
    u32 stride = frame->header.cells+1, base = y*stride+x, half = step/2;
    u32 state = frame->points[base].state;
    /* A corner beyond the guard band means the patch misses the disk. */
    if (state == 4 || frame->points[base+step].state == 4 ||
        frame->points[base+step*stride].state == 4 || frame->points[base+step*stride+step].state == 4) return 0;
    float z00 = frame->points[base].position[2], z10 = frame->points[base+step].position[2];
    float z01 = frame->points[base+step*stride].position[2];
    float z11 = frame->points[base+step*stride+step].position[2];
    for (u32 j = 0; j <= step; j += half) for (u32 i = 0; i <= step; i += half) {
        const world_overlay_point *point = &frame->points[base+j*stride+i];
        if (point->state == 4) continue; /* Only children missing the disk use it. */
        if (point->state != state) return 1;
        if (state != 2) continue;
        float u = (float)i/step, v = (float)j/step;
        float expected = i+j <= step ? z00+(z10-z00)*u+(z01-z00)*v :
            z11+(z01-z11)*(1-u)+(z10-z11)*(1-v);
        if (!world_close(point->position[2],expected,13)) return 1;
    }
    return 0;
}

static int los_adaptive_sample(los_overlay_frame *frame, const los_ground_context *ground)
{
    if (!g_los_adaptive_ready) {
        /* begin() normally precedes coarse sampling. Reclassify the initial
         * patches now their corners exist, without spending engine queries. */
        los_adaptive_begin(frame);
        g_los_adaptive_ready = 1;
    }
    if (g_los_adaptive_head == g_los_adaptive_tail) return 1;
    if (!g_los_adaptive_probe) {
        u32 slot = g_los_adaptive_boundary_head < g_los_adaptive_boundary_tail ?
            LOS_ADAPTIVE_MAX_PATCHES-1-g_los_adaptive_boundary_head++ : g_los_adaptive_normal_head++;
        g_los_adaptive_current = g_los_adaptive_queue[slot];
    }
    u32 patch = g_los_adaptive_current;
    u32 x = patch & 511, y = (patch >> 9) & 511, step = patch >> 18, half = step/2;
    u32 probe = g_los_adaptive_probe++, px = x+half, py = y+half;
    if (probe < 2) py = y+probe*step;
    else if (probe < 4) px = x+(probe-2)*step;
    u32 index = py*(frame->header.cells+1)+px;
    if (!frame->points[index].state) los_overlay_sample(frame,index,ground);
    if (g_los_adaptive_probe == 5) {
        g_los_adaptive_probe = 0; g_los_adaptive_head++;
        if (half > 1 && los_adaptive_split(frame,x,y,step)) {
            los_adaptive_enqueue(frame,x,y,half);
            los_adaptive_enqueue(frame,x+half,y,half);
            los_adaptive_enqueue(frame,x,y+half,half);
            los_adaptive_enqueue(frame,x+half,y+half,half);
        }
    }
    return g_los_adaptive_head == g_los_adaptive_tail;
}

#endif
