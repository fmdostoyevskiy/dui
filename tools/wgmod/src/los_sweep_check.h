/* [los] check=1, second part: when the engine has finished a mesh, the radial sweep (los_sweep.h) works out the same one, a
 * slice per callback, and the two are compared at every point the engine answered: all of them for a unit or cursor that
 * stands still, a part while it moves. The overlay keeps showing the engine's. Query thread only; called from
 * los_check_run, which has the cached world ready. */
#ifndef WGMOD_LOS_SWEEP_CHECK_H
#define WGMOD_LOS_SWEEP_CHECK_H

#define LOS_SWEEP_SLICE 16       /* spokes between two looks at the clock */
#define LOS_SWEEP_DETAILS 12     /* differences away from any boundary logged with their place, per map */
static u8 g_los_sweep_game[LOS_OVERLAY_MAX_POINTS], g_los_sweep_ours[LOS_OVERLAY_MAX_POINTS];
static los_sweep_scratch g_los_sweep_scratch;
static struct {
    /* The sight context of the points the engine is answering: values, its spatial pointer cleared. */
    los_ground_context ground; float minimum;
    u32 noted;
    u32 watched, watched_epoch;  /* the engine's sweep in progress, and the smoke when it began */
    u32 compared;                /* the last one taken */
    int active, stale;
    u32 epoch, maps, eye, spoke, slices, moving;
    long long ticks;
    los_sweep_query query;
    u32 kind; float forest;
    float eyes[LOS_GARRISON_MAX_POINTS][3]; u32 eye_count;
} g_los_sweep_job;
static struct { u32 map, sweeps, dropped, points, same, details; } g_los_sweep_stats;

static void los_sweep_note(const los_ground_context *ground)
{
    g_los_sweep_job.ground = *ground; g_los_sweep_job.ground.spatial = 0;
    g_los_sweep_job.minimum = *g_los_overlay_minimum_range;
    g_los_sweep_job.noted = 1;
}

/* A finished mesh that has not been compared: started_tick tells one sweep from the next. */
static int los_sweep_check_due(void)
{
    const los_overlay_header *h = &g_los_overlay_work.header;
    return g_los_sweep_job.active || (g_los_sweep_job.noted && h->active && h->mesh && h->complete &&
                                      h->started_tick != g_los_sweep_job.compared);
}

static void los_sweep_take(void)
{
    const los_overlay_frame *frame = &g_los_overlay_work;
    const los_overlay_header *h = &frame->header;
    const los_ground_context *ground = &g_los_sweep_job.ground;
    los_sweep_query *q = &g_los_sweep_job.query;
    g_los_sweep_job.compared = h->started_tick;
    if (memcmp(ground->eye,h->eye,sizeof h->eye)) { g_los_sweep_stats.dropped++; return; }       /* the points noted last were another sweep's */
    if (g_los_sweep_job.watched != h->started_tick || g_los_sweep_job.watched_epoch != g_los_world_of.obstacle_epoch) {
        g_los_sweep_stats.dropped++; return;                    /* smoke changed under the engine's sweep */
    }
    memset(q,0,sizeof *q);
    for (u32 i = 0; i < 2; i++) { q->origin[i] = h->origin[i]; q->grid[i] = h->grid[i]; }
    q->density = LOS_SWEEP_DENSITY; q->step = h->step; q->cells = h->cells; q->stride = los_overlay_frame_stride(frame);
    q->radius = h->radius; q->range = ground->range; q->minimum = g_los_sweep_job.minimum; q->relief = ground->relief;
    g_los_sweep_job.kind = ground->kind; g_los_sweep_job.forest = ground->forest;
    g_los_sweep_job.eye_count = ground->garrison.count ? ground->garrison.count : 1;
    memcpy(g_los_sweep_job.eyes,ground->garrison.count ? ground->garrison.eye[0] : ground->eye,g_los_sweep_job.eye_count*12);
    u32 count = los_overlay_point_count(frame);
    for (u32 i = 0; i < count; i++) g_los_sweep_game[i] = (u8)frame->points[i].state;
    memset(g_los_sweep_ours,0,count);
    g_los_sweep_job.moving = h->adaptive;
    g_los_sweep_job.epoch = g_los_world_of.obstacle_epoch; g_los_sweep_job.maps = g_los_world_of.maps;
    g_los_sweep_job.eye = g_los_sweep_job.spoke = g_los_sweep_job.slices = 0; g_los_sweep_job.ticks = 0;
    g_los_sweep_job.active = 1;
}

static void los_sweep_detail(u32 index)
{
    if (g_los_sweep_stats.details >= LOS_SWEEP_DETAILS) return;
    g_los_sweep_stats.details++;
    const los_sweep_query *q = &g_los_sweep_job.query;
    int half = (int)q->cells/2;
    float x = q->grid[0]+(float)((int)(index%(q->cells+1))-half)*q->step, y = q->grid[1]+(float)((int)(index/(q->cells+1))-half)*q->step;
    sbuf b = SBUF(256);
    sb_s(&b,"dui: LOS sweep differs inside an area: game="); sb_s(&b,g_los_sweep_game[index] == 1 ? "seen" : "hidden");
    sb_s(&b," at="); sb_f(&b,x,0); sb_s(&b,","); sb_f(&b,y,0);
    sb_s(&b," eye="); for (u32 i = 0; i < 3; i++) { sb_f(&b,g_los_sweep_job.eyes[0][i],0); if (i < 2) sb_s(&b,","); }
    sb_log(&b);
}

static void los_sweep_compare(void)
{
    const u8 *game = g_los_sweep_game, *ours = g_los_sweep_ours;
    u32 width = g_los_sweep_job.query.cells+1, points = 0, same = 0, only_game = 0, edge = 0, unset = 0, hidden = 0;
    for (u32 y = 0; y < width; y++) for (u32 x = 0; x < width; x++) {
        u32 i = y*width+x;
        if (game[i] != 1 && game[i] != 2) continue;             /* not needed, or no ground there */
        if (ours[i] != 1 && ours[i] != 2) { unset++; continue; }
        points++; hidden += game[i] == 2;
        if (game[i] == ours[i]) { same++; continue; }
        only_game += game[i] == 1;
        int boundary = 0;
        for (u32 v = y ? y-1 : 0; v <= y+1 && v < width; v++) for (u32 u = x ? x-1 : 0; u <= x+1 && u < width; u++)
            boundary |= game[v*width+u] == 3-game[i] || ours[v*width+u] == game[i];   /* a moving mesh has few neighbours */
        if (boundary) edge++; else los_sweep_detail(i);
    }
    g_los_sweep_stats.sweeps++; g_los_sweep_stats.points += points; g_los_sweep_stats.same += same;
    if (!points) return;
    sbuf b = SBUF(512);
    sb_s(&b,"dui: LOS sweep ms="); sb_f(&b,(float)((double)g_los_sweep_job.ticks*1000/(double)g_los_frequency),1);
    sb_s(&b," cells="); sb_u(&b,g_los_sweep_job.query.cells); sb_s(&b," eyes="); sb_u(&b,g_los_sweep_job.eye_count);
    sb_s(&b," moving="); sb_u(&b,g_los_sweep_job.moving);
    sb_s(&b," points="); sb_u(&b,points); sb_s(&b," hidden_pct="); sb_f(&b,100*(float)hidden/(float)points,1);
    sb_s(&b," same_pct="); sb_f(&b,100*(float)same/(float)points,3);
    sb_s(&b," seen_only_by_game="); sb_u(&b,only_game);
    sb_s(&b," seen_only_by_sweep="); sb_u(&b,points-same-only_game);
    sb_s(&b," on_boundary="); sb_u(&b,edge); sb_s(&b," left_out="); sb_u(&b,unset);
    sb_s(&b," slices="); sb_u(&b,g_los_sweep_job.slices);
    sb_s(&b," smoke="); sb_u(&b,g_los_world.obstacles);
    sb_s(&b," all_sweeps="); sb_u(&b,g_los_sweep_stats.sweeps);
    sb_s(&b," all_same_pct="); sb_f(&b,100*(float)g_los_sweep_stats.same/(float)g_los_sweep_stats.points,3);
    sb_s(&b," dropped="); sb_u(&b,g_los_sweep_stats.dropped);
    sb_log(&b);
}

static void los_sweep_abandon(const char *why)
{
    g_los_sweep_job.active = 0; g_los_sweep_stats.dropped++;
    if (!why) return;
    log_s("dui: LOS sweep given up: "); log_s(why); log_s("\n");
}

/* Works until the budget from start is spent. */
static void los_sweep_check_run(long long start, int budget)
{
    if (g_los_sweep_stats.map != g_los_world_of.maps) {
        memset(&g_los_sweep_stats,0,sizeof g_los_sweep_stats);
        g_los_sweep_stats.map = g_los_world_of.maps;
        g_los_sweep_job.active = 0;
    }
    const los_overlay_header *h = &g_los_overlay_work.header;
    if (h->active && h->started_tick != g_los_sweep_job.watched) {
        g_los_sweep_job.watched = h->started_tick; g_los_sweep_job.watched_epoch = g_los_world_of.obstacle_epoch;
    }
    if (!g_los_sweep_job.active && los_sweep_check_due()) los_sweep_take();
    if (!g_los_sweep_job.active) return;
    if (g_los_sweep_job.epoch != g_los_world_of.obstacle_epoch) { los_sweep_abandon(0); return; }
    los_sweep_query *q = &g_los_sweep_job.query;
    const los_type_rules *rules = los_world_rules_for(g_los_sweep_job.kind,g_los_sweep_job.forest);
    if (!rules) { los_sweep_abandon(g_los_world_of.unfilled); return; }
    g_los_sweep_scratch.tracer = &g_los_tracer;
    g_los_sweep_job.slices++;
    long long now;
    for (;;) {
        QueryPerformanceCounter(&now);
        if (los_elapsed_us(start,now) >= (u32)budget) return;
        memcpy(q->eye,g_los_sweep_job.eyes[g_los_sweep_job.eye],sizeof q->eye);
        u32 end = g_los_sweep_job.spoke+LOS_SWEEP_SLICE, spokes = los_sweep_spokes(q);
        if (end > spokes) end = spokes;
        long long before = now;
        for (; g_los_sweep_job.spoke < end; g_los_sweep_job.spoke++)
            if (!los_sweep_spoke(&g_los_sweep_scratch,&g_los_world,rules,q,g_los_sweep_job.spoke,g_los_sweep_ours)) {
                los_sweep_abandon("too much on one line"); return;
            }
        if (end == spokes) los_sweep_centre(&g_los_tracer,&g_los_world,rules,q,g_los_sweep_ours);
        QueryPerformanceCounter(&now);
        g_los_sweep_job.ticks += now-before;
        if (end < spokes) continue;
        g_los_sweep_job.spoke = 0;
        if (++g_los_sweep_job.eye < g_los_sweep_job.eye_count) continue;
        g_los_sweep_job.active = 0;
        los_sweep_compare();
        return;
    }
}
#endif
