/* Alt-held ground visibility for WarGame3.exe build 131544.
 * Query work stays on the existing IA cursor thread; rendering receives values only. */
#ifndef WGMOD_LOS_H
#define WGMOD_LOS_H

typedef short (WINAPI *fn_key_state)(int);
typedef void (THISCALL *fn_cursor_feedback)(void *, u32, void *, void *, int);
typedef u32 (THISCALL *fn_cursor_input)(void *, const float *, void *, void *, int, int);
typedef struct {
    u32 id, spatial, spatial_kind;
    int has_position;
    float position[3], eye[3];
} los_unit;
static fn_cursor_feedback orig_cursor_feedback;
static fn_cursor_input orig_cursor_input;
static fn_key_state g_los_key_state;
static long long g_los_frequency;
/* Reserved identity for a value-only cursor observer; never used for module lookup. */
#define LOS_CURSOR_ID 0xFFFFFFFEu
enum { LOS_MODE_NONE, LOS_MODE_SPOTTING, LOS_MODE_EXPOSURE };
#include "lib/util.h"
#include "lib/sim_modules.h"
#include "lib/game_palette.h"
#include "lib/colors.h"
#include "los_controls.h"
#include "lib/view.h"
#include "los_battle.h"
/* Left Alt (VK_LMENU) only. Right Alt is deliberately not read: generic
 * VK_MENU would include it, and AltGr reports as right Alt on some layouts. */
static int los_alt_held(void)
{ return (g_los_key_state(0xA4) & 0x8000) != 0; }

/* The key comes from the game's own key table, never from Windows. TUserInputAdapter_Win (singleton
 * pointer at 20159A0, stored by its constructor at 7C543F) keeps one byte per key at +18+1+key. Only its
 * message pump writes them, on the window thread (7CB140); 7CB3C0 keeps A4 (left Alt) in step with
 * GetKeyboardState after every key message and 7CB4E0 clears every key when the window loses focus.
 * A byte read is safe from the render and cursor threads and makes LoS free of Windows calls.
 * GetAsyncKeyState was polled there before; a thread's first USER32 call makes it a Windows input
 * thread, the suspected reason an IME took over one tester's keyboard whenever LoS was enabled. */
static u8 *const *g_los_input_adapter = (u8 *const *)0x020159A0;
static short WINAPI los_game_key_state(int key)
{
    const u8 *adapter = *g_los_input_adapter;
    return key > 0 && key < 256 && heap_ptr(adapter) && adapter[0x18+1+key] ? (short)0x8000 : 0;
}

/* Double tap. A tap is a left Alt press released within LOS_TAP_MS; a press that starts within
 * LOS_DOUBLE_TAP_MS of a tap's release flips LOS_CONTROL_LATCHED, so the session stays open after
 * Alt is let go (on) or closes on this release as usual (off). Edges are seen as often as any
 * thread asks for the input state (at least once a frame), like the session itself. One thread
 * at a time tracks them; a thread that finds the tracker busy just uses the key as it reads it.
 * The press that flips the latch can't start the next double tap, so a triple tap toggles once.
 * [los] alt_double_tap=0 turns it off (a latch already set still closes with the next match). */
enum { LOS_TAP_MS = 250, LOS_DOUBLE_TAP_MS = 350 };
static struct { volatile int lock; int down, flipped; u32 down_at, tap_at; } g_los_tap;

static int los_tap_track(void)
{
    if (!g_los_alt_double_tap || __sync_lock_test_and_set(&g_los_tap.lock,1)) return los_alt_held();
    int held = los_alt_held();
    u32 now = GetTickCount();
    if (held && !g_los_tap.down) {
        g_los_tap.down = 1; g_los_tap.down_at = now;
        g_los_tap.flipped = g_los_tap.tap_at && now - g_los_tap.tap_at <= LOS_DOUBLE_TAP_MS;
        if (g_los_tap.flipped) __sync_fetch_and_xor(&g_los_controls,LOS_CONTROL_LATCHED);
        g_los_tap.tap_at = 0;
    } else if (!held && g_los_tap.down) {
        g_los_tap.down = 0;
        /* 0 means "no tap"; a tap released exactly at tick 0 is simply not remembered. */
        g_los_tap.tap_at = !g_los_tap.flipped && now - g_los_tap.down_at <= LOS_TAP_MS ? now : 0;
    }
    __sync_lock_release(&g_los_tap.lock);
    return held;
}

/* The tool exists while Alt is held or latched. Pressing Alt starts a session with the
 * toggles the previous session ended with (mesh only the first time); the rail
 * buttons change it while the session lasts; releasing Alt (or unlatching once it is
 * up) saves the toggles and hides them, discarding any stray toggle made without Alt.
 * Every thread that asks for the input state runs this, so whichever sees the
 * key change first applies it. Returns the session's toggles, 0 when released.
 * Outside a battle (armory, menus) Alt and the latch count as released. */
static u32 los_controls_sync(void)
{
    int battle = g_los_battle != 0, key = battle && los_tap_track();
    for (;;) {
        u32 before = los_controls_raw(), after = before;
        int held = key || (battle && (before & LOS_CONTROL_LATCHED));
        if (!held)
            after = los_controls_ended(before);
        else if (!(before & LOS_CONTROL_HELD))
            after = (before & (LOS_CONTROL_SAVED | LOS_CONTROL_LATCHED)) | LOS_CONTROL_HELD |
                (before & LOS_CONTROL_SAVED) >> LOS_CONTROL_SAVED_SHIFT;
        if (after == before || __sync_bool_compare_and_swap(&g_los_controls,before,after))
            return held ? after & LOS_CONTROL_TOGGLES : 0;
    }
}

static u32 los_input_mode(void)
{
    u32 controls = los_controls_sync();
    if (controls & LOS_CONTROL_STEALTH) return LOS_MODE_EXPOSURE;
    if (controls & (LOS_CONTROL_OPTICS | LOS_CONTROL_MESH)) return LOS_MODE_SPOTTING;
    return LOS_MODE_NONE;
}

/* Alt held or latched: the rail shows the LoS buttons even when every toggle is off. */
static int los_input_active(void)
{ los_controls_sync(); return (los_controls_state() & LOS_CONTROL_HELD) != 0; }

/* One line per runtime milestone/reason, shared safely by query and render threads.
 * Hook installation alone does not establish that either callback is running. */
enum {
    LOS_DIAG_CURSOR, LOS_DIAG_ALT, LOS_DIAG_INACTIVE, LOS_DIAG_SELECTION,
    LOS_DIAG_SELECTED, LOS_DIAG_QUERY, LOS_DIAG_RING, LOS_DIAG_PUBLISHED,
    LOS_DIAG_PROXY, LOS_DIAG_MANAGER, LOS_DIAG_RESOURCE, LOS_DIAG_TASK,
    LOS_DIAG_TASK_FAILED, LOS_DIAG_RENDER, LOS_DIAG_RENDER_ALT,
    LOS_DIAG_BATCH, LOS_DIAG_FRAME, LOS_DIAG_EMPTY, LOS_DIAG_SUBMITTED,
    LOS_DIAG_ALLOCATION, LOS_DIAG_IDENTIFICATION, LOS_DIAG_WATCH, LOS_DIAG_NO_OPTICS,
    LOS_DIAG_INPUT, LOS_DIAG_CURSOR_OBSERVER
};
static volatile u32 g_los_diagnostics;
static void los_log_once(u32 stage, const char *message)
{
    if (first_time(&g_los_diagnostics,stage)) log_s(message);
}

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

static void los_capture_unit(los_unit *out, u8 *unit, const float *position_override)
{
    memset(out, 0, sizeof *out);
    if (!mapped_ptr(unit,0xE8)) return;
    out->id = *(u32 *)(unit + 0x20);
    u8 *spatial = (u8 *)(*(u32 *)(unit + 0xE4) & ~3u);
    out->spatial = (u32)spatial;
    if (!mapped_ptr(spatial,0xE8)) return;
    out->spatial_kind = *(u32 *)(spatial + 0xE4);
    memcpy(out->position, spatial + 0x30, sizeof out->position);
    memcpy(out->eye, position_override ? (const void *)position_override : spatial + 0x30,
           sizeof out->eye);
    u8 *descriptor = (u8 *)(*(u32 *)(spatial + 4));
    if (!mapped_ptr(descriptor,0x40)) return;
    /* Exactly B54390/B50790: base position + descriptor's sight-point offset. */
    for (int i = 0; i < 3; i++) out->eye[i] += ((float *)(descriptor + 0x34))[i];
    out->has_position = 1;
}

typedef u8 (THISCALL *fn_los_terrain)(void *, const float *, const float *, float *, int);
static fn_los_terrain g_los_terrain = (fn_los_terrain)0xBAED80;
static void **g_los_terrain_manager = (void **)0x201D31C;
#include "los_profile.h"
#include "lib/glide.h"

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
static int los_ground_height(float x, float y, float *height)
{
    if (!los_finite(x) || !los_finite(y) || !*g_los_terrain_manager) return 0;
    los_edges_refresh();
    if (g_los_edges.known) { x = los_edges_clamp(x,0); y = los_edges_clamp(y,1); }
    /* BAED80 converts XYZ to XZY internally. Keep game coordinates here. */
    float from[3] = {x,y,1000000}, to[3] = {x,y,-1000000}, hit[3];
    long long start = los_profile_begin();
    int found = g_los_terrain(*g_los_terrain_manager,from,to,hit,0);
    los_profile_end(start,&g_los_profile_query.terrain_us,&g_los_profile_query.terrain_calls);
    if (!found ||
        !los_close(hit[0],x,2) || !los_close(hit[1],y,2) || !los_finite(hit[2])) return 0;
    *height = hit[2];
    return 1;
}

#include "los_selection.h"
#include "los_follow.h"
#include "los_overlay.h"
#include "los_contour.h"
#include "los_adaptive.h"
#include "los_extras.h"
#include "los_update.h"
#include "los_mesh.h"
#include "los_world.h"
#include "los_tracer.h"
#include "los_sweep.h"
#include "los_workers.h"
#include "los_world_load.h"
#include "los_mesh_job.h"
#include "los_check.h"
#include "los_mesh_check.h"

/* The selected-feedback observer's update: a stack or a mouse override samples the mouse, one unit follows the
 * feedback position. */
static void los_feedback_update(void *cursor, void *position)
{
    u8 *c = cursor, *selected = (u8 *)*(u32 *)(c+0x3C);
    /* Calls nested in shared input only forward: that hook owns the worker.
     * A stack or a mouse override uses the cursor observer, so sample the mouse. */
    u32 count = mapped_ptr(selected,0x34) ? *(u32 *)(selected+0x30) : 0;
    if (!mapped_ptr(selected,0x34) || count)
        los_update(cursor,count != 1 || los_controls_raw() & LOS_CONTROL_FOLLOW_MOUSE ? c+0x0C : position);
}

static void THISCALL hk_cursor_feedback(void *cursor, u32 event, void *order, void *position, int flag)
{
    if (g_los_overlay) los_log_once(LOS_DIAG_CURSOR,"dui: LOS cursor callback reached\n");
    /* Reentrant/competing calls forward normally and never touch the producer. */
    if (!g_los_overlay || !__sync_bool_compare_and_swap(&g_los_overlay_worker,0,1)) {
        orig_cursor_feedback(cursor,event,order,position,flag); return;
    }
    orig_cursor_feedback(cursor,event,order,position,flag);
    WG_GUARD(WF_LOS) { los_feedback_update(cursor,position); los_mesh_check(); los_check_run(); }
    od_update(cursor);   /* guards its own steps */
    __sync_lock_release(&g_los_overlay_worker);
}

static u32 THISCALL hk_cursor_input(void *cursor, const float *position, void *units,
                                   void *targets, int flag, int feedback)
{
    int worker = g_los_overlay && __sync_bool_compare_and_swap(&g_los_overlay_worker,0,1);
    u32 result = orig_cursor_input(cursor,position,units,targets,flag,feedback);
    if (!worker) return result;
    los_log_once(LOS_DIAG_INPUT,"dui: LOS shared cursor input reached\n");
    /* BE00B9..BE00D4 dispatches empty input through vtable+38 instead of
     * vtable+34, bypassing BE0130 and therefore BDE0D0. The shared input
     * has already copied/clamped the mouse's world XYZ into cursor+0C. */
    /* Produce once for either observer, after the under-mouse list is refreshed.
     * Selected feedback can carry a unit/order position instead of mouse XYZ. */
    WG_GUARD(WF_LOS) { los_update(cursor,(const float *)((u8 *)cursor+0x0C)); los_mesh_check(); los_check_run(); }
    od_update(cursor);   /* guards its own steps */
    __sync_lock_release(&g_los_overlay_worker);
    return result;
}

static void install_los(void)
{
    if (!g_los_overlay) {
        if (!WG_FEATURE_OFF(WF_LOS)) log_s("dui: LOS off in dui.ini\n");
        if (g_orders) { g_orders = 0; log_s("dui: orders off (they need the LoS hooks: [los] enabled=1)\n"); }
        return;
    }
    /* Guard the recovered game layouts and every query/task entry before hooking. */
    static const wg_fingerprint guards[] = {
        {0xB3B860,0x743,0x7B5BE5AAu}, {0xBDE0D0,0x24D,0x70079FADu},
        /* Shared input: raw world XYZ storage and empty-selection dispatch. */
        {0xBDFEF0,0x240,0x2C5CD5D0u},
        /* Selected-unit feedback caller: world XYZ is the third argument. */
        {0xBE0787,0x19,0xC23BBCB0u},
        {0xB91FC2,0x10,0xF02D4954u}, {0xBD7607,0x20,0x3286B4CAu},
        {0xBAF300,0x19A,0x76DE387Du}, {0xBAF220,0xCB,0x326B7FCFu},
        {0xBA9DF0,0x34,0x4736A88Bu}, {0xBB0DCE,0x1C,0x1693863Du},
        {0x70AC20,0x4,0xA0F7EE44u}, {0xBD5A40,0x26,0x82B5D782u},
        {0xBA9AE0,0x8A,0x8F97A0B5u}, {0xBA6C60,0x300,0x523E6356u},
        {0x11E0339,0x26,0x2150027Eu},
        {0xCAAAD0,0x2DE,0x4F67E7D4u}, {0xB91654,0x10,0xEBE92D0Cu},
        {0xB97A20,0x8F,0xBA5104CCu}, {0xBAED80,0xD1,0x399755F7u},
        {0xBAEE60,0xB1,0x59A30DFEu}, {0x1308E30,0x2D9,0xAF79F7A2u},
        {0xA72D10,0x35,0x7AE3EA01u}, {0xBB12B0,0x120,0x1E75EBF0u},
        {0xA7F590,0x40,0x8576C479u}, {0xAEDCB0,0x7C2,0x16C7E228u},
        {0xAB06F0,0x30,0xE00065C6u}, {0xAAC940,0x40,0xE8E45290u},
        {0xAB01E0,0x6A,0xEE2A4529u}, {0xAEAE70,0x40,0x91E63871u},
        {0xAEBC20,0x3F,0x4C4C3E69u}, {0x528B40,0x30,0x295C7185u},
        {0x52B2D0,0x20,0xB744D952u}, {0x52B230,0x30,0x78B8D4B4u},
        {0x130AA30,0x1AB,0x00B144DDu}, {0x1305750,0xFD,0x3714CD2Bu},
        {0x1308160,0x20E,0x2F8D8EC7u}, {0x588D00,0x40,0x2C7A2E40u},
        {0x58D630,0x40,0xDE56FAF9u}, {0x1305390,0x34,0x9A6AB12Au},
        {0x58E490,0x49,0x45A7C8F6u},
        /* Garrison firing positions, LinkToDistrict layout and vector cleanup. */
        {0xB3A080,0x311,0x5308B5E2u}, {0xC824B0,0x270,0x7E9D611Eu},
        {0xB388F0,0x80,0x97E4B178u}, {0xC80627,0xF,0x0C6EB355u},
        {0xC85A00,0x8,0x91473025u},
        {0x1304F50,0x24,0x0A4313E8u}, {0x1304F80,0x40,0xE893B81Au},
        /* Cached world: how heights are clamped and looked up, the pages of terrain triangles (acquire, unpack, release),
         * the zone map and its layout, and every step of the sight walk los_tracer.h repeats. */
        {0x6B2930,0x56,0x8B1DD760u}, {0x53DD70,0x18,0xB68F2640u}, {0xF99FD0,0x2F,0xA6B3EE9Du},
        {0x690560,0xC1,0x56CC4DC0u}, {0x691000,0x11D,0x5E1EA7C5u}, {0x690C40,0x20A,0x87A855D7u},
        {0x68FB10,0x2D0,0x59B6E68Au}, {0x68FDE0,0x5C,0x373BB07Eu}, {0x68F510,0x10,0xE8B446DEu},
        {0x68F883,0xA5,0x0B9A5088u}, {0x19E1E40,0x4,0x946BB1F1u},
        /* The terrain's parts: the alias, the union (ray, heights, set-up) and the flat water. */
        {0x19E1D2C,0x4,0xE81F12A4u}, {0x19E1D4C,0x4,0x550E3011u}, {0xF98030,0x2C,0xEEA8437Bu},
        {0xF99F30,0xB,0xE2233526u}, {0x1956AE4,0x4,0xA3498810u}, {0x1956B04,0x4,0x2ACFFEBBu},
        {0x6B4660,0x10D,0xCCBDC654u}, {0x6B6700,0x242,0x77C237E5u}, {0x6B2550,0x211,0x227D19BBu},
        {0x19E1DC8,0x4,0x0D1BFBE1u}, {0xF99F40,0x87,0xE42B845Du},
        {0xF6C020,0x4A,0x0E9C9510u}, {0xF6E810,0x27,0x8A15F759u},
        {0xF6EB60,0x217,0x65E0832Du}, {0xF6EDB0,0x2A6,0x1C604F69u}, {0xF693D0,0x456,0x4B3FEF01u},
        {0xF6FFF0,0x8C2,0x39C9F264u}, {0xF708C0,0x10F,0xFE18EED6u}, {0xF6D060,0x21D,0x3A5423F4u},
        {0xF6D280,0x1F1,0xF0F1E216u}, {0xF6DAF0,0x76,0xF1FDA376u}, {0xF6CA10,0x123,0x888468B4u},
        {0xF6F630,0x557,0x46E1E425u}, {0xF66CD0,0xA2,0x49A21CFBu}, {0xF6B2F0,0x414,0x5CE2A635u},
        {0xAF0680,0x251,0x817765DEu}, {0xAEF4B0,0xBE,0xEC5691A9u}, {0xAEFFB0,0xBC,0x7C06BA52u},
        {0xDEBCB0,0x16,0xA2598391u}, {0xDEBCD0,0x3BD,0x0C0DE5F2u}, {0x537C50,0x28D,0xBF3AE11Bu},
        {0x537EE0,0x179,0x5CE6905Cu},
        /* Weapon module lookup/layout, ammunition properties and hull sector. */
        {0xA80670,0x1C,0xC5046CB6u}, {0xDA0225,0x38,0xDD9AEE07u},
        {0xDAF925,0x20,0x75C4F904u}, {0xC2F81D,0x79,0x73D41E8Eu},
        {0xB51F70,0xB0,0x6524A5E0u}, {0xB54BE3,0x21,0x8BFC900Bu},
        {0xCBA3C3,0x67,0x8B321400u}, {0xC84320,0x5D,0xAECE2C8Bu},
        /* Weapon ring names: the panel entry at W+34 and its +4 name handle. */
        {0x6368C0,0x4,0x6466375Au}, {0xD8A5F4,0x1B,0xF50AF200u}, {0xD8683D,0x10,0xE376E424u},
        /* Front armor: damage module key, the game's own descriptor walk, and
         * the NDF property offsets it relies on. */
        {0xA7F9F6,0xE,0xB439BF52u}, {0xCA09C9,0x12,0xD4CFCFE6u},
        {0xA752A6,0xE,0x062471B9u}, {0xC9D5D7,0xE,0x1C7E0171u},
        {0xC9D7D8,0xE,0x6FD8456Fu}, {0xC9D857,0xE,0x9A2528A2u},
        /* Supply module key/value view, resolved radius and instance identity. */
        {0xA80408,0x1C,0x0047D67Bu}, {0xBE6496,0x32,0x806FFB3Cu},
        {0xCF33C4,0x47,0xBFBBB44Fu}, {0xCE4F34,0x19,0x7970301Au},
        {0x19B9F60,0x54,0x329B4C9Cu},
        /* Armed order: singleton store, arm/cancel in TCubeOrderAction, launch and clear. */
        {0xA7C3EB,0x14,0xB90F02A3u}, {0xA81E00,0x30,0x9968D599u}, {0xA81E9B,0x8,0x502AC66Fu},
        {0xA7F210,0x3D,0x5298D706u}, {0x13017BE,0xA,0x868866E5u}, {0x1301829,0x11,0xB578E0FBu},
        /* Key table: input adapter singleton, its use by the window procedure, the
         * keyboard object at +18 and the left Alt byte the pump keeps current. */
        {0x7C543F,0x6,0xA576FCEBu}, {0x7D1B00,0x24,0xCCA18B88u},
        {0x7CBE95,0xA,0xB4CBD34Fu}, {0x7CB3C0,0x79,0xD7893AF0u},
        {0x7CC2E4,0x10,0x05F4C091u},
        /* WM_SYSCOMMAND: both range checks, the shared swallow-or-default block and the F100 tables. */
        {0x7D1C0D,0x2E,0xD64D37FBu}, {0x7D1C90,0x1C,0x0BF3D2B8u}, {0x7D1CD6,0xC,0xC42614E3u},
        {0x7D1DB8,0x10,0x2EC2385Du}, {0x7D1DC8,0x71,0x961509D5u},
        /* Battle and armory UI roots: ctors, battle dtor body, and both one-argument ctor calls. */
        {0x11E8A60,0x38,0x8FCE7610u}, {0x11EA500,0x20,0x57559927u}, {0x12C9600,0x37,0x3096F354u},
        {0x11FF5B7,0x1F,0x2F95CC15u}, {0x12C9B10,0x10,0x8097C974u}
    };
    if (!images_match(guards,sizeof guards/sizeof guards[0])) {
        log_s("dui: LOS disabled (query/task helper fingerprint mismatch)\n");
        g_los_overlay = 0; return;
    }

    g_los_key_state = los_game_key_state;
    if (!QueryPerformanceFrequency(&g_los_frequency) || g_los_frequency <= 0) {
        log_s("dui: LOS disabled (timer unavailable)\n");
        g_los_overlay = 0; return;
    }
    static const u8 prologue[5] = {0x55,0x8B,0xEC,0x6A,0xFF};
    hook(0xBDE0D0,prologue,5,(void *)hk_cursor_feedback,&orig_cursor_feedback);
    if (!orig_cursor_feedback) { g_los_overlay = 0; return; }
    hook(0xBDFEF0,prologue,5,(void *)hk_cursor_input,&orig_cursor_input);
    if (!orig_cursor_input) { g_los_overlay = 0; return; }
    if (!install_los_battle()) { g_los_overlay = 0; return; }
    install_los_render_task();
    install_orders();
    if (g_los_overlay) {
        log_s("dui: LOS enabled; hold left Alt or double-tap it to latch (rail SLT/OPT/WPN/FA/MESH); cursor or selected unit\n");
        log_s("dui: LOS reads left Alt from the game's key table (no Windows key polling)\n");
        log_s("dui: LOS contour renderer; white grid = hidden, white line = visibility boundary\n");
        log_s("dui: LOS runtime diagnostics v1 (each milestone/reason logged once)\n");
        /* Releasing Alt alone sends WM_SYSCOMMAND/SC_KEYMENU; the window procedure swallows it only in
         * fullscreen (7D1CD6), so a window enters menu mode and the next keys go to the system menu. Left Alt
         * is the LoS key, so route SC_KEYMENU to the return-0 case SC_SCREENSAVE uses: 7D1DC8[0] 0 -> 2. */
        static const u8 swallow = 2;
        patch_bytes(0x7D1DC8,&swallow,1);
        log_s("dui: Alt menu command ignored in windowed mode too (left Alt is the LoS key)\n");
    }
}

#endif
