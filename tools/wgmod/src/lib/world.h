/* The battlefield: distances, the map's border and the height of its ground. For the IA thread. */
#ifndef WGMOD_WORLD_H
#define WGMOD_WORLD_H

#include "lib/util.h"

/* Cursor distances first divide by 26 (BDE937), then the tactical proxy applies
 * GD's MultiplicateurMetreRTSVersDistanceFeedbackTactique (BD7607). The live
 * setting is copied from descriptor+244 to 1DA3F48 at B91FC2; stock GD uses .35.
 * Reading it on the query thread also respects data mods. */
static const float *g_los_distance_multiplier = (const float *)0x1DA3F48;
static float los_units_per_metre(void)
{
    float multiplier = *g_los_distance_multiplier;
    return multiplier >= 0.001f && multiplier <= 1000 ? 26.0f / multiplier : 0;
}
static int los_finite(float v) { return v > -1000000000.0f && v < 1000000000.0f; }
static int los_close(float a, float b, float tolerance)
{ return los_finite(a) && los_finite(b) && a-b <= tolerance && b-a <= tolerance; }

typedef u8 (THISCALL *fn_los_terrain)(void *, const float *, const float *, float *, int);
static fn_los_terrain g_los_terrain = (fn_los_terrain)0xBAED80;
static void **g_los_terrain_manager = (void **)0x201D31C;

static void **g_los_floor_root = (void **)0x201D318;     /* +1C the world, +2C its terrain (a TWorldFloor) */
static const u8 *los_floor_object(void)
{
    const u8 *root = *g_los_floor_root;
    if (!mapped_ptr(root,0x20)) return 0;
    const u8 *scene = (const u8 *)*(const u32 *)(root+0x1C);
    if (!mapped_ptr(scene,0x30)) return 0;
    const u8 *floor = (const u8 *)*(const u32 *)(scene+0x2C);
    return mapped_ptr(floor,0xB0) ? floor : 0;
}

/* The map's border, read again a few times a second: another map can have its objects at the same addresses. */
#define LOS_EDGES_MS 250
#define LOS_EDGE_INSET 1.0f       /* just inside: a ray down the very edge could miss it */
static struct { const void *manager; u32 tick; int known; float min[2], max[2]; } g_los_edges;
static void los_edges_refresh(void)
{
    u32 tick = GetTickCount();
    if (g_los_edges.manager == *g_los_terrain_manager && tick-g_los_edges.tick < LOS_EDGES_MS) return;
    g_los_edges.manager = *g_los_terrain_manager; g_los_edges.tick = tick; g_los_edges.known = 0;
    const u8 *floor = los_floor_object();
    if (!floor) return;
    memcpy(g_los_edges.min,floor+0x20,sizeof g_los_edges.min); memcpy(g_los_edges.max,floor+0x30,sizeof g_los_edges.max);
    for (u32 i = 0; i < 2; i++)
        if (!los_finite(g_los_edges.min[i]) || !los_finite(g_los_edges.max[i]) ||
            !(g_los_edges.max[i]-g_los_edges.min[i] > 4*LOS_EDGE_INSET)) return;
    g_los_edges.known = 1;
}
static float los_edges_clamp(float v, u32 axis)
{
    float low = g_los_edges.min[axis]+LOS_EDGE_INSET, high = g_los_edges.max[axis]-LOS_EDGE_INSET;
    return v < low ? low : v > high ? high : v;
}

/* The ground's height. Beyond the map's border it is the edge's, as in the game's own lookup (6B2930): a ray there meets
 * only the water, which can lie hundreds of metres below the edge. */
static int world_ground_height(float x, float y, float *height)
{
    if (!los_finite(x) || !los_finite(y) || !*g_los_terrain_manager) return 0;
    los_edges_refresh();
    if (g_los_edges.known) { x = los_edges_clamp(x,0); y = los_edges_clamp(y,1); }
    /* BAED80 converts XYZ to XZY internally. Keep game coordinates here. */
    float from[3] = {x,y,1000000}, to[3] = {x,y,-1000000}, hit[3];
    int found = g_los_terrain(*g_los_terrain_manager,from,to,hit,0);
    if (!found ||
        !los_close(hit[0],x,2) || !los_close(hit[1],y,2) || !los_finite(hit[2])) return 0;
    *height = hit[2];
    return 1;
}

/* A place on the ground. */
typedef struct {
    float position[3];
    /* 0 unknown, 1 visible, 2 hidden, 3 no terrain surface,
     * 4 beyond the guard band: no patch touching the disk can use it. */
    u32 state;
} los_overlay_point;

#define LOS_OVERLAY_RING 360
/* A whole degree's direction, 0 along +x, turning toward +y. */
static void los_overlay_ring_direction(u32 index, float *x, float *y)
{
    /* Producer-only immutable-after-fill lookup: one recurrence per angle,
     * rather than up to 359 rotations for every terrain vertex of every ring. */
    static float directions[LOS_OVERLAY_RING][2];
    static u32 ready;
    while (ready <= index) {
        float dx = ready ? directions[ready-1][0] : 1;
        float dy = ready ? directions[ready-1][1] : 0;
        directions[ready][0] = ready ? dx*0.9998476952f-dy*0.0174524064f : dx;
        directions[ready][1] = ready ? dy*0.9998476952f+dx*0.0174524064f : dy;
        float squared = directions[ready][0]*directions[ready][0]+directions[ready][1]*directions[ready][1];
        float length = wg_sqrt(squared);
        /* Keep rounding/recurrence drift inside the radius, including the
         * outer edge of the Poor-stealth ring. */
        directions[ready][0] *= 0.99999988f/length;
        directions[ready][1] *= 0.99999988f/length;
        ready++;
    }
    *x = directions[index][0]; *y = directions[index][1];
}

#endif
