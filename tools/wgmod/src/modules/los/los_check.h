/* [los] check=1: runs our own tracer (los_tracer.h) over points the engine has just answered and logs how often the two
 * agree, what each costs, and the first differences with their inputs. los_mesh_check.h does the same for the mesh on screen.
 * Off, nothing is allocated, copied or timed. Query thread only, after the update, on a time budget of its own. */
#ifndef WGMOD_LOS_CHECK_H
#define WGMOD_LOS_CHECK_H

#include "los_sweep_check.h"

#define LOS_CHECK_QUEUE 1024u
#define LOS_CHECK_BUDGET_US 1500
#define LOS_CHECK_DETAILS 60     /* differences logged in full, per map: */
#define LOS_CHECK_DETAIL_MS 1000 /* at most one of a kind in this time, so that they come from many places */
typedef struct {
    los_trace_query query;
    float forest, relief;        /* relief: the engine's distance to the terrain in the way, below 0 for none */
    u32 kind, state, epoch;
} los_check_item;
static struct {
    los_check_item item[LOS_CHECK_QUEUE];
    u32 head, tail, stamped;     /* head: next to write; items from stamped on have no epoch yet */
} g_los_checks;
/* Since the map was loaded. */
static struct {
    u32 map, points, agree, only_game, only_tracer, terrain, zones, within, waiting, skipped, stale, details;
    u32 game_calls, tracer_calls;
    /* waiting: came while the queue was full, which is normal; skipped: could not be traced, which is not. */
    long long game_ticks, tracer_ticks;   /* of the performance counter: a trace takes about a microsecond */
    double height_error;
    float height_worst;
    u32 detail_tick[2];          /* seen only by the game, seen only by the tracer */
} g_los_check_stats;
static u32 g_los_check_log_tick;
static int g_los_check_failed;

/* The engine's answer for one eye and one point; from los_ground_classify_from. */
static void los_check_note(const los_ground_context *ground, const float *eye, const float *endpoint, const float *offset,
                           u32 state, long long start)
{
    if (!g_los_check || state == 3 || !ground->obstacles) return;
    long long end;
    QueryPerformanceCounter(&end);
    g_los_check_stats.game_ticks += end-start;
    g_los_check_stats.game_calls++;
    los_sweep_note(ground);
    if (g_los_checks.head-g_los_checks.tail == LOS_CHECK_QUEUE) { g_los_check_stats.waiting++; return; }
    los_check_item *item = &g_los_checks.item[g_los_checks.head++ % LOS_CHECK_QUEUE];
    for (u32 i = 0; i < 3; i++) {
        item->query.eye[i] = eye[i];
        item->query.to[i] = endpoint[i]+offset[i];
    }
    item->query.range = ground->range;
    item->query.minimum = *g_los_overlay_minimum_range;
    item->query.relief = ground->relief;
    item->forest = ground->forest; item->kind = ground->kind;
    item->relief = g_los_trace_relief; item->state = state;
}

/* Average of n calls, in microseconds. */
static float los_check_average(long long ticks, u32 n)
{ return n ? (float)((double)ticks*1000000.0/(double)g_clock_frequency/(double)n) : 0; }

static void los_check_report(void)
{
    u32 tick = GetTickCount();
    if (tick-g_los_check_log_tick < 1000 || !(g_los_check_stats.points+g_los_check_stats.skipped)) return;
    g_los_check_log_tick = tick;
    float points = g_los_check_stats.points ? (float)g_los_check_stats.points : 1, units = world_units_per_metre();
    sbuf b = SBUF(512);
    sb_s(&b,"dui: LOS check points="); sb_u(&b,g_los_check_stats.points);
    sb_s(&b," same_pct="); sb_f(&b,100*(float)g_los_check_stats.agree/points,3);
    sb_s(&b," seen_only_by_game="); sb_u(&b,g_los_check_stats.only_game);
    sb_s(&b," seen_only_by_tracer="); sb_u(&b,g_los_check_stats.only_tracer);
    sb_s(&b," from_terrain="); sb_u(&b,g_los_check_stats.terrain);
    sb_s(&b," from_zones="); sb_u(&b,g_los_check_stats.zones);
    sb_s(&b," within_1m="); sb_u(&b,g_los_check_stats.within);
    sb_s(&b," game_us="); sb_f(&b,los_check_average(g_los_check_stats.game_ticks,g_los_check_stats.game_calls),2);
    sb_s(&b," tracer_us="); sb_f(&b,los_check_average(g_los_check_stats.tracer_ticks,g_los_check_stats.tracer_calls),2);
    sb_s(&b," skipped="); sb_u(&b,g_los_check_stats.skipped);
    if (g_los_check_stats.skipped && g_los_world_of.unfilled) { sb_s(&b," ("); sb_s(&b,g_los_world_of.unfilled); sb_s(&b,")"); }
    sb_s(&b," not_taken="); sb_u(&b,g_los_check_stats.waiting);
    sb_s(&b," smoke_changed="); sb_u(&b,g_los_check_stats.stale);
    sb_log(&b);
    if (!(units > 0)) return;
    sb_clear(&b);
    sb_s(&b,"dui: LOS world ground="); sb_u(&b,g_los_world.faces.ground);
    sb_s(&b," objects="); sb_u(&b,g_los_world.faces.count-g_los_world.faces.ground);
    sb_s(&b," water="); sb_f(&b,g_los_world.water,0);
    u32 pages = 0;
    for (u32 i = 0; i < g_los_world_load.trees; i++) pages += g_los_world_load.pages[i];
    sb_s(&b," pages="); sb_u(&b,pages);
    sb_s(&b," kb="); sb_u(&b,(g_los_world_of.face_capacity+g_los_world_of.start_capacity+g_los_world_of.list_capacity)/1024);
    sb_s(&b," load_ms="); sb_u(&b,g_los_world_load.load_us/1000); sb_s(&b," slices="); sb_u(&b,g_los_world_load.slices);
    sb_s(&b," zones="); sb_u(&b,g_los_world.zones.count);
    sb_s(&b," zones_ms="); sb_u(&b,g_los_world_of.copy_us/1000);
    sb_s(&b," smoke="); sb_u(&b,g_los_world.obstacles);
    /* How far our heights are from the engine's at the points asked about. */
    sb_s(&b," height_error_m="); sb_f(&b,(float)g_los_check_stats.height_error/points/units,3);
    sb_s(&b," worst="); sb_f(&b,g_los_check_stats.height_worst/units,2);
    sb_log(&b);
}

static void los_check_detail(const los_check_item *item, const los_trace_result *ours, int terrain, int within)
{
    u32 tick = GetTickCount(), *last = &g_los_check_stats.detail_tick[item->state != 1];
    if (g_los_check_stats.details >= LOS_CHECK_DETAILS || (*last && tick-*last < LOS_CHECK_DETAIL_MS)) return;
    g_los_check_stats.details++; *last = tick ? tick : 1;
    sbuf b = SBUF(512);
    sb_s(&b,"dui: LOS check differs: game="); sb_s(&b,item->state == 1 ? "seen" : "hidden");
    sb_s(&b,terrain ? " cause=terrain" : " cause=zones"); if (within) sb_s(&b," within_1m");
    sb_s(&b," eye="); for (u32 i = 0; i < 3; i++) { sb_f(&b,item->query.eye[i],2); sb_s(&b,i < 2 ? "," : " to="); }
    for (u32 i = 0; i < 3; i++) { sb_f(&b,item->query.to[i],2); sb_s(&b,i < 2 ? "," : " range="); }
    sb_f(&b,item->query.range,0);
    sb_s(&b," game_relief="); sb_f(&b,item->relief,1);
    sb_s(&b," tracer_relief="); sb_f(&b,ours->relief,1);
    sb_s(&b," tracer_range="); sb_f(&b,ours->range,1);
    sb_s(&b," kind="); sb_u(&b,item->kind); sb_s(&b," forest="); sb_f(&b,item->forest,3);
    sb_log(&b);
}

/* How far our height is from the one the engine gave for this point. */
static void los_check_height(const los_check_item *item)
{
    const float *to = item->query.to;
    float off = los_world_height(&g_los_world,to[0],to[1])+g_los_ground_offset[2]-to[2];
    if (off < 0) off = -off;
    g_los_check_stats.height_error += off;
    if (off > g_los_check_stats.height_worst) g_los_check_stats.height_worst = off;
}

/* Which half of the tracer a difference comes from, and whether a target 1 m higher or lower would settle it: then the
 * point lies on a boundary, not in the wrong area. */
static void los_check_explain(const los_check_item *item, const los_type_rules *rules, const los_trace_result *ours)
{
    los_trace_result with, moved;
    if (los_trace(&g_los_tracer,&g_los_world,rules,&item->query,&item->relief,&with) != LOS_TRACE_OK) return;
    int terrain = with.state == item->state, within = 0;
    float metre = world_units_per_metre();
    for (int side = -1; side <= 1 && !within; side += 2) {
        los_trace_query query = item->query;
        query.to[2] += metre*(float)side;
        within = los_trace(&g_los_tracer,&g_los_world,rules,&query,0,&moved) == LOS_TRACE_OK && moved.state == item->state;
    }
    if (terrain) g_los_check_stats.terrain++; else g_los_check_stats.zones++;
    if (within) g_los_check_stats.within++;
    los_check_detail(item,ours,terrain,within);
}

static void los_check_run(void)
{
    if (!g_los_check || (g_los_checks.head == g_los_checks.tail && !los_sweep_check_due())) return;
    int usable = los_world_begin();
    if (g_los_world_of.busy) return;
    if (g_los_check_stats.map != g_los_world_of.maps) {
        /* A new map: what the old one left in the queue means nothing here. */
        memset(&g_los_check_stats,0,sizeof g_los_check_stats);
        g_los_check_stats.map = g_los_world_of.maps;
        g_los_checks.tail = g_los_checks.stamped = g_los_checks.head;
        g_los_check_failed = 0;
        return;
    }
    long long start, now;
    QueryPerformanceCounter(&start);
    if (usable && !los_world_load(start,LOS_CHECK_BUDGET_US)) {
        if (!g_los_world_of.failed) { g_los_checks.tail = g_los_checks.stamped = g_los_checks.head; return; }   /* more next time */
        usable = 0;
    }
    if (!usable || !los_world_obstacles()) {
        if (!g_los_check_failed) {
            log_s("dui: LOS check off on this map: "); log_s(usable ? "smoke list not readable" : g_los_world_of.failed);
            if (!usable && g_los_world_of.refused_class) log_hex(" ",g_los_world_of.refused_class);
            else log_s("\n");
        }
        g_los_check_failed = 1;
        g_los_checks.tail = g_los_checks.stamped = g_los_checks.head;
        return;
    }
    while (g_los_checks.stamped != g_los_checks.head)
        g_los_checks.item[g_los_checks.stamped++ % LOS_CHECK_QUEUE].epoch = g_los_world_of.obstacle_epoch;
    los_sweep_check_run(start,LOS_CHECK_BUDGET_US);
    while (g_los_checks.tail != g_los_checks.head) {
        const los_check_item *item = &g_los_checks.item[g_los_checks.tail % LOS_CHECK_QUEUE];
        QueryPerformanceCounter(&now);
        if (elapsed_us(start,now) >= LOS_CHECK_BUDGET_US) break;
        /* Smoke came or went after the engine answered, while this waited. */
        if (item->epoch != g_los_world_of.obstacle_epoch) { g_los_check_stats.stale++; g_los_checks.tail++; continue; }
        const los_type_rules *rules = los_world_rules_for(item->kind,item->forest);
        if (!rules) { g_los_check_stats.skipped++; g_los_checks.tail++; continue; }
        los_trace_result ours;
        long long before, after;
        QueryPerformanceCounter(&before);
        int done = los_trace(&g_los_tracer,&g_los_world,rules,&item->query,0,&ours);
        QueryPerformanceCounter(&after);
        g_los_check_stats.tracer_ticks += after-before;
        g_los_check_stats.tracer_calls++;
        g_los_checks.tail++;
        if (done != LOS_TRACE_OK) { g_los_world_of.unfilled = "too many zones on one ray"; g_los_check_stats.skipped++; continue; }
        g_los_check_stats.points++;
        los_check_height(item);
        if (ours.state == item->state) { g_los_check_stats.agree++; continue; }
        if (item->state == 1) g_los_check_stats.only_game++; else g_los_check_stats.only_tracer++;
        los_check_explain(item,rules,&ours);
    }
    los_check_report();
}
#endif
