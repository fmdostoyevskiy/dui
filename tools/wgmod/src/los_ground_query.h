/* Ground-only form of B3B860. Uses the SAME terrain/obstacle/forest helpers,
 * without creating or registering a target unit. All pointers are callback-local.
 * Layouts/call sites and guards are documented in tools/re/los-notes.md. */
#ifndef WGMOD_LOS_GROUND_QUERY_H
#define WGMOD_LOS_GROUND_QUERY_H

#define LOS_GARRISON_MAX_POINTS 256
#define LOS_ENDPOINT_TOLERANCE 2.0f /* <8 cm, in engine units */
typedef struct {
    u32 district, count;
    float eye[LOS_GARRISON_MAX_POINTS][3];
} los_garrison;
typedef struct {
    u8 *spatial;
    float snapshot[13], eye[3], range, forest, optical_strength;
    u32 kind;
    int relief, obstacles;
    los_garrison garrison;
} los_ground_context;
typedef void *(THISCALL *fn_los_snapshot)(void *, void *);
typedef float (__attribute__((cdecl)) *fn_los_ground_range)(void *, void *, void *);
typedef u32 (THISCALL *fn_los_kind)(void *);
typedef float (__attribute__((cdecl)) *fn_los_altitude)(void *, float);
typedef void (THISCALL *fn_los_cells)(void *, void *, const float *, const float *);
typedef void (__attribute__((cdecl)) *fn_los_walk)(void *, const float *, const float *, void *,
    int, int, int, int, void *, void *);
typedef u8 *(THISCALL *fn_los_terrain_type)(void *, u32);
typedef u8 (THISCALL *fn_los_type_blocks)(void *, u32);
typedef float (THISCALL *fn_los_forest_cost)(void *, u32, u32, float);
typedef u8 (THISCALL *fn_los_map_add)(void *, const u32 *, u32 **);
typedef void (THISCALL *fn_los_cleanup)(void *);
typedef void (__attribute__((cdecl)) *fn_los_free)(u32, void *);
typedef void *(__attribute__((cdecl)) *fn_los_allocator)(void);
typedef void (THISCALL *fn_los_allocator_free)(void *, void *);

static fn_los_snapshot g_los_snapshot = (fn_los_snapshot)0xB97A20;
static fn_los_ground_range g_los_ground_range = (fn_los_ground_range)0xBAF220;
static fn_los_kind g_los_kind = (fn_los_kind)0xA72D10;
static fn_los_altitude g_los_altitude = (fn_los_altitude)0xBB12B0;
static const u8 *g_los_relief_enabled = (const u8 *)0x20263CD;
static const u8 *g_los_obstacles_enabled = (const u8 *)0x20263CE;
static void **g_los_cells_manager = (void **)0x20266C0;
static void **g_los_types_manager = (void **)0x2026174;
static fn_los_cells g_los_cells = (fn_los_cells)0xA7F590;
static fn_los_walk g_los_walk = (fn_los_walk)0xAEDCB0;
static fn_los_terrain_type g_los_type = (fn_los_terrain_type)0xAB06F0;
static fn_los_type_blocks g_los_type_blocks = (fn_los_type_blocks)0xAAC940;
/* Its second argument is the target's A72D10 kind. The ground fake of Fire Pos. has 3 (B9B27E: flag 104): between a flying
 * helicopter (4) and 1 or 3, either way round, the cost goes from +0C to +10 with the helicopter's height (BB12B0). */
#define LOS_TARGET_KIND 3
static fn_los_forest_cost g_los_forest_cost = (fn_los_forest_cost)0xAB01E0;
static fn_los_map_add g_los_map_add = (fn_los_map_add)0xAEAE70;
static fn_los_cleanup g_los_map_cleanup = (fn_los_cleanup)0xAEBC20;
static fn_los_free g_los_vector_free = (fn_los_free)0x528B40;
static fn_los_allocator g_los_allocator = (fn_los_allocator)0x52B2D0;
static fn_los_allocator_free g_los_allocator_free = (fn_los_allocator_free)0x52B230;

static const float g_los_reference_ground_sight = 260000.0f;

/* The registered unit's live scanner configuration (BB1CB0's lookup), or 0. */
static const u8 *los_ground_optics(u32 id) { return module_view(0xB4,id,0x40); }

/* Scanner configuration's live ground OpticalStrength, the value CAAAD0 uses
 * against ground targets (target kinds 2/3) for every observer, helicopters
 * included. The tool tracks ground only: OpticalStrengthAltitude (+34, against
 * helicopter targets) is never read. Supply helicopters and FOBs have scanner
 * configs without OpticalStrength, which the descriptor constructor (B5A0E0)
 * leaves at 0: they cannot spot ground units. Returns 0 for those, or no module. */
static float los_ground_optical_strength(u32 id)
{
    const u8 *optics = los_ground_optics(id);
    float strength = optics ? *(const float *)(optics+0x30) : 0;
    return los_finite(strength) && strength > 0 ? strength : 0;
}

#include "los_garrison.h"

static int los_ground_prepare(los_ground_context *out, void *shooter, const void *snapshot, u32 mode)
{
    los_unit unit;
    los_capture_unit(&unit, shooter, snapshot);
    if (!unit.has_position) return 0;
    memset(out, 0, sizeof *out);
    out->spatial = (u8 *)unit.spatial;
    /* BAF220 supports ground/ship and helicopter sight. Aircraft have a different
     * target category path; do not silently substitute ground optics for them. */
    if (unit.spatial_kind > 4) return 0;
    if (snapshot) memcpy(out->snapshot, snapshot, sizeof out->snapshot);
    else g_los_snapshot(out->snapshot, out->spatial);
    memcpy(out->eye, unit.eye, sizeof out->eye);
    for (u32 i = 0; i < 3; i++) if (!los_finite(out->eye[i]) || !los_finite(out->snapshot[i])) return 0;
    out->kind = g_los_kind(shooter);
    if (!los_garrison_prepare(&out->garrison,unit.id)) return 0;
    out->relief = unit.spatial_kind == 4 || *g_los_relief_enabled;
    out->obstacles = *g_los_obstacles_enabled != 0;
    out->forest = unit.spatial_kind == 4 ? g_los_altitude(out->spatial, out->snapshot[11]) : 0;
    if (!los_finite(out->forest)) return 0;
    /* Both detection modes need ground optics. Suppliers without them get only
     * their WPN resupply radius in los_update, without detection queries. */
    const u8 *optics = los_ground_optics(unit.id);
    out->optical_strength = los_ground_optical_strength(unit.id);
    if (!optics || !(out->optical_strength > 0)) return 0;
    /* Exposure depends on the selected unit's visibility, never its optics. */
    if (mode == LOS_MODE_EXPOSURE) { out->range = g_los_reference_ground_sight; return 1; }
    out->range = g_los_ground_range(out->spatial, out->snapshot, (u8 *)optics);
    if (!los_finite(out->range)) return 0;
    if (*g_los_overlay_minimum_range > out->range) out->range = *g_los_overlay_minimum_range;
    return out->range > 0;
}

/* Value-only ground observer: same geometry path, no registered simulation unit.
 * The shared cursor input supplies world XYZ even when its selection list is empty. */
static int los_ground_prepare_cursor(los_ground_context *out, los_unit *unit, const float *position)
{
    if (!position) return 0;
    for (u32 i = 0; i < 3; i++) if (!los_finite(position[i])) return 0;
    float height;
    if (!los_ground_height(position[0],position[1],&height)) return 0;
    memset(out,0,sizeof *out); memset(unit,0,sizeof *unit);
    unit->id = LOS_CURSOR_ID; unit->spatial_kind = 2; unit->has_position = 1;
    memcpy(unit->position,position,sizeof unit->position); unit->position[2] = height;
    memcpy(unit->eye,unit->position,sizeof unit->eye); unit->eye[2] += 520;
    memcpy(out->snapshot,unit->position,sizeof unit->position);
    memcpy(out->eye,unit->eye,sizeof out->eye);
    out->kind = 2; out->relief = *g_los_relief_enabled != 0;
    out->obstacles = *g_los_obstacles_enabled != 0;
    out->range = g_los_reference_ground_sight; out->optical_strength = 60;
    return 1;
}

/* Inline Eugen vectors: allocation flag/capacity +80, data +88, count +8C.
 * The cell iterator has one extra leading word and uses a different allocator. */
static void los_ground_vector_init(u8 *v, u32 capacity_offset)
{
    *(u32 *)(v + capacity_offset) = 0;
    *(u32 *)(v + capacity_offset + 8) = (u32)v;
    *(u32 *)(v + capacity_offset + 12) = 0;
}
static void los_ground_vector_release(u8 *v, u32 capacity_offset)
{
    if (*(u32 *)(v + capacity_offset))
        g_los_vector_free(0, (void *)*(u32 *)(v + capacity_offset + 8));
}

/* Of the last los_ground_trace: the distance to the terrain in the way, below 0 when there was none. For los_check.h. */
static float g_los_trace_relief;
static void los_check_note(const los_ground_context *ground, const float *eye, const float *endpoint, const float *offset,
                           u32 state, long long start);

/* The sight range from eye towards endpoint. decide: the caller only asks whether the endpoint is within it, so a
 * terrain hit that already settles that ends the query. The result is then the hit's distance, an upper bound: the
 * rest could only shorten it, and the minimum range is allowed for. Hidden ground behind relief is the common case
 * and the obstacle walk below is the expensive half of a query. */
static float los_ground_trace(const los_ground_context *context, const float *eye,
                              const float *endpoint, const float *target_offset, u8 *blocked, int decide)
{
    float to[3], length_squared = 0, range = context->range, cutoff = range;
    *blocked = 0;
    g_los_trace_relief = -1;
    for (u32 i = 0; i < 3; i++) {
        to[i] = endpoint[i] + target_offset[i];
        float delta = to[i] - eye[i];
        length_squared += delta*delta;
    }
    if (length_squared == 0 || !context->obstacles) return range;
    if (context->relief) {
        float hit[3];
        if (g_los_terrain(*g_los_terrain_manager, eye, to, hit, 0)) {
            float squared = 0;
            for (u32 i = 0; i < 3; i++) { float d = hit[i]-eye[i]; squared += d*d; }
            float distance = g_los_trace_relief = wg_sqrt(squared);
            if (distance < cutoff) { cutoff = distance; *blocked = 1; }
            float reach = cutoff, minimum = *g_los_overlay_minimum_range;
            if (los_finite(minimum) && minimum > reach) reach = minimum;
            reach += LOS_ENDPOINT_TOLERANCE;
            if (decide && *blocked && length_squared > reach*reach) return cutoff;
        }
    }
    u8 cells[0x94], scratch[0x300], runs[0x90], totals[0x208];
    memset(cells, 0, sizeof cells); memset(scratch, 0, sizeof scratch);
    memset(runs, 0, sizeof runs); memset(totals, 0, sizeof totals);
    *(u32 *)(cells+0x8C) = (u32)(cells+4);
    los_ground_vector_init(scratch, 0x80);
    los_ground_vector_init(scratch+0x90, 0x40);
    los_ground_vector_init(scratch+0xE0, 0x80);
    los_ground_vector_init(scratch+0x170, 0x180);
    los_ground_vector_init(runs, 0x80);
    *(u32 *)(totals+4) = (u32)(totals+8);
    g_los_cells(*g_los_cells_manager, cells, eye, to);
    /* Exactly B3BC24: relief, targetKind<4, 0, flags.bit0|2, 0, cells.
     * Ground fake kind=2, flags.bit0=0. Output and scratch vectors stay owned here. */
    g_los_walk(scratch, eye, to, runs, context->relief, 1, 0, 2, 0, cells);
    u32 count = *(u32 *)(runs+0x8C);
    const u32 *data = (const u32 *)*(u32 *)(runs+0x88);   /* lint: ok a vector in our own scratch */
    u32 last_clear = count ? count-1 : 0;
    while (last_clear && g_los_type(*g_los_types_manager, data[last_clear*2+1])[0x56]) last_clear--;
    int starts_in_cover = 1;
    float distance = 0;
    for (u32 i = 0; i < count; i++) {
        float length = ((const float *)data)[i*2];
        u32 type = data[i*2+1];
        u8 *descriptor = g_los_type(*g_los_types_manager, type);
        int costs_sight = g_los_type_blocks(descriptor, context->kind);
        int blocks = descriptor[0x56] != 0;
        if (!blocks) starts_in_cover = 0;
        else if (starts_in_cover || i >= last_clear) blocks = 0;
        if (blocks) { if (distance < cutoff) cutoff = distance; *blocked = 1; }
        if (blocks || costs_sight) {
            u32 *pair = 0;
            int inserted = g_los_map_add(totals, &type, &pair);
            if (inserted) { pair[0] = type; pair[1] = 0; }
            ((float *)pair)[1] += length;
        }
        distance += length;
    }
    count = *(u32 *)totals & 0x07FFFFFF;
    data = (const u32 *)*(u32 *)(totals+4);   /* lint: ok a vector in our own scratch */
    for (u32 i = 0; i < count; i++) {
        u8 *descriptor = g_los_type(*g_los_types_manager, data[i*2]);
        float cost = g_los_forest_cost(descriptor, context->kind, LOS_TARGET_KIND, context->forest);
        range -= cost * ((const float *)data)[i*2+1]; /* BAF2F0 is just multiplication. */
        if (range <= *g_los_overlay_minimum_range) { range = *g_los_overlay_minimum_range; break; }
    }
    if (cutoff < range) range = cutoff;
    g_los_map_cleanup(totals);
    los_ground_vector_release(runs,0x80);
    los_ground_vector_release(scratch+0x170,0x180);
    los_ground_vector_release(scratch+0xE0,0x80);
    los_ground_vector_release(scratch+0x90,0x40);
    los_ground_vector_release(scratch,0x80);
    if (*(u32 *)(cells+0x84) && *(u32 *)(cells+0x8C))
        g_los_allocator_free(g_los_allocator(), (void *)*(u32 *)(cells+0x8C));
    return range;
}

static inline float los_ground_test_from(const los_ground_context *context, const float *eye,
                                   const float *endpoint, const float *target_offset, u8 *blocked)
{ return los_ground_trace(context,eye,endpoint,target_offset,blocked,0); }

static u32 los_ground_classify_from(const los_ground_context *ground, const float *eye,
                                    const float *endpoint, const float *offset)
{
    u8 blocked;
    long long start = 0;
    if (g_los_check) QueryPerformanceCounter(&start);
    float range = los_ground_trace(ground,eye,endpoint,offset,&blocked,1);
    if (!los_finite(range) || range < 0) return 3;
    float minimum = *g_los_overlay_minimum_range;
    if (los_finite(minimum) && minimum > range) range = minimum;
    range += LOS_ENDPOINT_TOLERANCE;
    float squared = 0;
    for (u32 axis = 0; axis < 3; axis++) {
        float delta = endpoint[axis]+offset[axis]-eye[axis];
        squared += delta*delta;
    }
    u32 state = squared <= range*range ? 1 : 2;
    if (g_los_check) los_check_note(ground,eye,endpoint,offset,state,start);
    return state;
}

/* A garrison sees from every available district position, irrespective of its
 * current physical location. Visibility is their union: one clear ray suffices;
 * a hidden result requires testing every origin with its own distance/costs. */
static u32 los_ground_classify(const los_ground_context *ground, const float *endpoint,
                               const float *offset)
{
    const float *first = los_ground_eye(ground,endpoint,offset);
    u32 state = los_ground_classify_from(ground,first,endpoint,offset);
    if (state == 1) return 1;
    for (u32 i = 0; i < ground->garrison.count; i++) {
        const float *eye = ground->garrison.eye[i];
        if (eye == first) continue;
        u32 candidate = los_ground_classify_from(ground,eye,endpoint,offset);
        if (candidate == 1) return 1;
        if (candidate == 3) state = 3;
    }
    return state;
}

#endif
