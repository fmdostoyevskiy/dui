/* [los] check=1 while the mesh on screen is our own (los_mesh_job.h): asks the engine about points of it, picked at random
 * over the whole disk, and logs how often the picture is right. Each question also goes through the tracer (los_check.h). */
#ifndef WGMOD_LOS_MESH_CHECK_H
#define WGMOD_LOS_MESH_CHECK_H

#define LOS_MESH_CHECK_US 1000           /* per callback */
#define LOS_MESH_CHECK_DETAILS 40        /* differences away from any boundary logged with their place, per map */
static struct { u32 map, points, hidden, same, only_game, only_mesh, edge, seed, details, tick; } g_los_mesh_checked;

static int los_mesh_boundary(const los_overlay_frame *frame, u32 index)
{
    u32 width = frame->header.cells+1, x = index%width, y = index/width, other = 3-frame->points[index].state;
    for (u32 v = y ? y-1 : 0; v <= y+1 && v < width; v++) for (u32 u = x ? x-1 : 0; u <= x+1 && u < width; u++)
        if (frame->points[v*width+u].state == other) return 1;
    return 0;
}

/* Beyond the border, where nothing is drawn. */
static int los_mesh_off_map(const los_overlay_header *h, const float *p)
{
    return h->bordered && (p[0] < h->border[0][0] || p[1] < h->border[0][1] || p[0] > h->border[1][0] || p[1] > h->border[1][1]);
}

static void los_mesh_check_report(void)
{
    u32 tick = GetTickCount();
    if (!g_los_mesh_checked.points || tick-g_los_mesh_checked.tick < 1000) return;
    g_los_mesh_checked.tick = tick;
    float points = (float)g_los_mesh_checked.points;
    sbuf b = SBUF(256);
    sb_s(&b,"dui: LOS shown points="); sb_u(&b,g_los_mesh_checked.points);
    sb_s(&b," hidden_pct="); sb_f(&b,100*(float)g_los_mesh_checked.hidden/points,1);
    sb_s(&b," same_pct="); sb_f(&b,100*(float)g_los_mesh_checked.same/points,3);
    sb_s(&b," seen_only_by_game="); sb_u(&b,g_los_mesh_checked.only_game);
    sb_s(&b," seen_only_on_screen="); sb_u(&b,g_los_mesh_checked.only_mesh);
    sb_s(&b," on_boundary="); sb_u(&b,g_los_mesh_checked.edge);
    sb_s(&b," eyes="); sb_u(&b,g_los_mesh_job.eyes); sb_s(&b," smoke="); sb_u(&b,g_los_world.obstacles);
    sb_log(&b);
}

static void los_mesh_check(void)
{
    const los_overlay_frame *frame = &g_los_overlay_published;
    const los_mesh_input *of = &g_los_mesh_job.shown;
    /* Only the query thread writes the published frame. It has to be ours, and the smoke as it was. */
    if (!g_los_check || !frame->header.active || g_los_overlay_work.header.active || of->maps != g_los_world_of.maps ||
        of->epoch != g_los_world_of.obstacle_epoch || of->id != frame->header.shooter_id ||
        frame->header.started_tick != g_los_mesh_job.shown_started) return;
    if (g_los_mesh_checked.map != of->maps) {
        memset(&g_los_mesh_checked,0,sizeof g_los_mesh_checked);
        g_los_mesh_checked.map = of->maps; g_los_mesh_checked.seed = 1;
    }
    u32 count = los_overlay_point_count(frame);
    long long start, now;
    QueryPerformanceCounter(&start);
    for (u32 tries = 0; tries < 256; tries++) {
        u32 seed = g_los_mesh_checked.seed = g_los_mesh_checked.seed*1664525u+1013904223u, index = (seed >> 12)%count;
        const world_overlay_point *ours = &frame->points[index];
        if (ours->state != 1 && ours->state != 2) continue;
        if (los_mesh_off_map(&frame->header,ours->position)) continue;
        world_overlay_point game = *ours;
        los_overlay_classify_disk(&frame->header,&game,&of->ground,1);
        if (game.state != 1 && game.state != 2) continue;
        g_los_mesh_checked.points++; g_los_mesh_checked.hidden += game.state == 2;
        if (game.state == ours->state) g_los_mesh_checked.same++;
        else {
            int edge = los_mesh_boundary(frame,index);
            if (game.state == 1) g_los_mesh_checked.only_game++; else g_los_mesh_checked.only_mesh++;
            g_los_mesh_checked.edge += (u32)edge;
            if (!edge && g_los_mesh_checked.details++ < LOS_MESH_CHECK_DETAILS) {
                sbuf b = SBUF(256);
                sb_s(&b,"dui: LOS shown differs inside an area: game="); sb_s(&b,game.state == 1 ? "seen" : "hidden");
                sb_s(&b," at="); sb_f(&b,ours->position[0],0); sb_s(&b,","); sb_f(&b,ours->position[1],0);
                sb_s(&b," eye="); for (u32 i = 0; i < 3; i++) { sb_f(&b,of->ground.eye[i],0); if (i < 2) sb_s(&b,","); }
                sb_s(&b," eyes="); sb_u(&b,of->ground.garrison.count);
                sb_log(&b);
            }
        }
        QueryPerformanceCounter(&now);
        if (elapsed_us(start,now) >= LOS_MESH_CHECK_US) break;
    }
    los_mesh_check_report();
}
#endif
