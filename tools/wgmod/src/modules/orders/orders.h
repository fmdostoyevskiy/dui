/* ------------------------------------------------------------------------------------------------ */
#ifndef WGMOD_ORDERS_H
#define WGMOD_ORDERS_H

/* Visible unit orders: WARNO's order display, reimplemented for build 131544                       */
/*
 * RE and design: tools/re/order-display-notes.md. Each of the local player's selected units shows its current order
 * and its Shift-queued orders as lines on the ground: the current move follows the unit's real route, queued legs
 * are straight (the game only plans a route when an order starts). A unit that leaves the selection keeps its lines
 * for OD_HOLD_MS, then they fade over OD_FADE_MS (WARNO's StartFadeAlphaAfterTimeInSeconds 1 and
 * AlphaFadeDurationInSeconds 2). With [orders] always=1 every own unit shows its orders, selected or not. Each order
 * type has WARNO's look (g_od_looks, from its OrderDisplay.ndf): colour, arrowhead or reversed arrowhead or none,
 * hatching, circles at the destination and start, and a line that fades in from the unit.
 *
 * Threads, as the LoS overlay: the producer (od_update) runs inside the LoS cursor hooks on the IA thread, which
 * owns the sim objects it reads, and publishes values only (positions, colours) through a try-lock exchange. The
 * renderer (od_render) runs in the LoS render task and submits quads through the same line batch, under the same
 * render lock. No game pointer crosses threads and nothing is written to game memory.
 *
 * Between two refreshes the renderer moves what belongs to a unit along with it (glide.h): a line's first leg runs from where
 * the unit is shown in this very frame, circles and artillery rings on a unit go with it. A flying unit's line starts at
 * the unit and comes down to the ground ahead of it (od_fly). Edges are soft (lib/world_draw.h).
 *
 * Sim state read (all lockstep state every client holds, hence the own-units-only rule):
 *  - module lookup: key [201E6A0]+k, collection [2026F10 + bank*404 + key*4], its virtual +40 fills two spans
 *    indexed by id & FFFF (0xB36D10 does exactly this for both modules below); a module's +8 is its owner's id;
 *  - TStateEngineModule (key +C8, vtable 19A26B4): +10 current order token, +18 its TOrderParameters (0xB71550);
 *  - TGroupableUnitModule (key +80, vtable 199B350): +1C/+20 the queue of group ids; [0] is the group being
 *    executed, [1..] the Shift orders, in order (0xB36D10 appends, 0xABE500 pops the front);
 *  - TGroupModule (key +88 in bank 1, vtable 199B3F8, indexed by group id): +88 token, +90 TOrderParameters;
 *  - TMouvementHandlerLandVehicle (key +A8, vtable 199F658): route waypoints, 0x34 bytes each, data +25C,
 *    count +260, index of the one being driven to +264, XY at +4 (0xB129C0, filled by 0xB15490);
 *  - TLinkTeamModule (key +98, vtable 199CB64): +10 the owning player's object id (0xAEA1A0 resolves it), the
 *    same TTeam the IA world [201D31C] gives as the viewing player at +64;
 *  - object ids resolve through the bank table at 2037D30 (+4 data, +8 count, 0x50 per bank, [20381F8] banks),
 *    as 0xB006D0; a unit's +20 is its id and +E4 (masked) its spatial module, position at +30;
 *  - order tokens are the u32 fields of [203AF20], named by its constructor 0xB66DA0 (Move +18, Attack +24 ...).
 * A target is drawn only while the local team sees it (visibility +28+16*team, as los_selection_identified), so an
 * attack line never tracks a unit that has gone out of sight.
 */

#include "lib/text.h"
#include "lib/sim_modules.h"

#define OD_MAX_UNITS      512     /* tracked units (selected or fading; every own one with always=1) */
#define OD_MAX_QUEUED     8       /* Shift orders drawn after the current one */
#define OD_MAX_WAY        4096    /* waypoints read of a route */
#define OD_MAX_PATH       512     /* route points per leg: the unit, then waypoints; od_thin leaves out the least of more */
#define OD_MAX_SAMPLES    2048    /* ground samples per leg */
#define OD_MAX_STRIPS     4096
#define OD_MAX_POINTS     131072
#define OD_MAX_TEXTS      64      /* artillery marker captions (artillery.h) */
#define OD_HOLD_MS        1000
#define OD_FADE_MS        2000
#define OD_PERIOD_MS      33      /* producer refresh */
#define OD_PROBE_US       4000    /* between two looks at whether a unit has moved ... */
#define OD_STEP_US        10000   /* ... which brings the next refresh forward, to this long after the last */
#define OD_MAX_FOLLOW     1024    /* things of a frame that move */
#define OD_MAX_AIMS       64      /* targets that do */
#define OD_FLY_SLOPE      6.0f    /* a flying unit's line is on the ground this many times its height ahead */
#define OD_EXPIRY_MS      1000    /* the renderer drops a frame this old */
#define OD_QUERIES        384     /* new terrain heights per refresh; the rest come from the cache */
#define OD_FINE_QUERIES   256     /* of them, all that a line may use up between its every OD_COARSEth sample */
#define OD_COARSE         16      /* a power of 2 */
#define OD_CACHE_BITS     16
#define OD_CACHE          (1u << OD_CACHE_BITS)
/* Kept from units that are not selected, so that always=1 with a whole army on the move cannot starve the selected
 * units (drawn first) or the artillery markers (drawn last) of room or of terrain heights. Half of the room is kept from the
 * selected units too, for the markers. */
#define OD_SPARE_STRIPS   512
#define OD_SPARE_POINTS   16384
#define OD_SPARE_QUERIES  96
#define OD_SCAN_MS        250     /* always=1: looking for own units; under OD_HOLD_MS, so they never start to fade */
/* Display choices in tactical metres (los_units_per_metre), not game rules. WARNO's sizes are kept as ratios: its
 * LineThickness 2000 is OD_HALF_WIDTH_M*2, CircleDestinationThickness 1000 half of that, CircleDestinationRadius
 * 2000 OD_RING_M (3000 and 4000 scale it). */
#define OD_SAMPLE_M       15.0f   /* ground sample spacing */
#define OD_HALF_WIDTH_M   2.5f
#define OD_RING_HALF_M    1.25f   /* a circle's stroke is half a line's (WARNO 1000 vs 2000) */
#define OD_ARROW_LENGTH_M 24.0f
#define OD_ARROW_HALF_M   9.0f
#define OD_REVERSE_HEADS  2       /* a reverse ends in "<<": two heads, wider than the forward one, pointing back */
#define OD_REVERSE_HALF_M 14.0f
#define OD_RING_M         14.0f
#define OD_RING_SEGMENTS  18      /* 20 degrees: a whole step of los_overlay_ring_direction */
#define OD_CACHE_M        2.0f    /* height cache cell */
#define OD_ROUTE_SLACK_M  600.0f  /* a route ending further than this from the order's goal is not this order's */
#define OD_GRADIENT_M     177.0f  /* WARNO MaxDistanceBetweenColorsGRU 500, at its 2.83 GRU per metre */
#define OD_DASH_M         45.0f   /* hatched (hunt) lines: dash, then OD_GAP_M of nothing, counted from the end */
#define OD_GAP_M          30.0f
#define OD_ALPHA_CURRENT  0xC0u   /* a line's full alpha, WARNO's ColorLineEnd 160 */
#define OD_OFF_MAP_M      200.0f  /* past the map's box by more: no order's place (a formation's slots can lie a little outside) */
#define OD_ALPHA_QUEUED   0x8Cu
#define OD_WARNO_ALPHA    160u    /* the WARNO alpha OD_ALPHA_* stand for; its other alphas scale by it */
/* Share of its camera distance each drawn vertex moves toward the eye (view.h). Along the eye's ray it stays on the
 * same pixel, only nearer in depth: zoomed out, the game draws coarser terrain that rises above the true ground by
 * more than the fixed 26-unit lift, and covered stretches of a ribbon looked like dashes. */
#define OD_PULL           0.01f
#define OD_PULL_FAR_M     1500.0f /* beyond this the share grows with the distance, up to twice */
/* Lines keep a width on screen when the camera is far: 5 m are less than a pixel then, and broke up. Arrowheads, circles
 * and dashes grow with them, in steps (od_zoom), so that a slow zoom does not lay a line out anew in every refresh. */
#define OD_MIN_HALF_PX    1.5f
#define OD_MIN_STROKE_PX  1.0f    /* half a circle's stroke */
#define OD_MAX_ZOOM       12.0f
#define OD_UNLOAD_GROWTH  .67f    /* the unload circle grows a third less than the rest (user, 2026-12-31) */
/* A group's +D0 is its order's options (TOrderDescription-like block, ctor 0xB38390, serialised byte by byte by
 * 0xB3F470). The game's click feedback (0xD01130, Move case) picks FXFeedbackFastMove when byte +1 is 0 and
 * FXFeedbackMove otherwise, so byte +1 nonzero is a plain move. TMoveOrderParameters +14 (road policy, enum at
 * 0x1D85038: MustUseRoad 0, CannotUseRoad 1, MayUseRoad 2) does not tell them apart: a stack member's FollowFormation
 * had 2 under a Move and 1 under a Reverse (2026-12-13 test). */
#define OD_GROUP_OPTIONS  0xD0

/* Point states in an order frame: bits 0-7 are 1 when the ground height is known (as LoS points' state 1), bits 8-15
 * the vertex alpha when OD_POINT_ALPHA is set (otherwise the strip's), and OD_POINT_GAP leaves out the quad from this
 * left/right pair to the next. */
#define OD_POINT_ALPHA    0x01000000u
#define OD_POINT_GAP      0x02000000u

#define OD_VT_STATE_ENGINE 0x019A26B4u
#define OD_VT_GROUPABLE    0x0199B350u
#define OD_VT_GROUP        0x0199B3F8u
#define OD_VT_LAND_HANDLER 0x0199F658u
#define OD_VT_LINK_TEAM    0x0199CB64u
/* TOrderParameters classes (notes, Order parameters). */
#define OD_VT_DESTINATION  0x019A05A0u
#define OD_VT_TARGET       0x019A05D0u
#define OD_VT_DEST_TARGET  0x019BAC34u
#define OD_VT_MOVE         0x019BAC64u
#define OD_VT_ATTACK       0x019BABA4u
#define OD_VT_SHOOT        0x019BABD4u
#define OD_VT_LOAD         0x019BAC04u

static u32 *g_od_tokens = (u32 *)0x0203AF20;     /* -> the order token singleton */
static u8 *g_od_objects = (u8 *)0x02037D30;       /* object id bank table */
static u32 *g_od_object_banks = (u32 *)0x020381F8;

enum { OD_NONE, OD_MOVE, OD_QUICK_MOVE, OD_REVERSE, OD_HUNT, OD_ATTACK, OD_UNLOAD, OD_LOAD, OD_ALTITUDE, OD_EVACUATE,
       OD_SUPPLY, OD_OTHER, OD_STYLES };

/* A strip's left/right pairs are as of the refresh. from, to: the od_follow (number + 1, 0 none) its start and its end move with.
 * lead: how many pairs its first, straight leg has; 0: no line but a thing that moves as a whole, with `to`. half, px: a line's
 * half width in world units, and its least in pixels; 0: what the pairs say. air: its start is as high as `from`. */
typedef struct { u32 start, pairs, colour, lead; float half, px; unsigned short from, to; u8 air, caps; } od_strip;
typedef struct { wg_glide way; float base[2]; } od_follow;      /* base: where it was when the strips were laid out */
typedef struct { u32 tick, strips, next, sequence, texts, orders, follows; } od_header;   /* strips [0,orders) are orders', the rest artillery's */
/* How a caption is sized. base: world units per layout unit (the layout is the 14 px font's) before it grows; size: percent, in
 * base already; scaling: percent of the growth that it takes to stay readable, 0 leaves it a fixed size on the ground.
 * edge: how far from the marker's centre the text starts, which its growth leaves alone. */
typedef struct { float at[3], axes[4], base, edge; u32 size, scaling; } ar_caption;
/* px, tall: what c was laid out with (artillery.h). */
typedef struct { los_overlay_point c[4]; u32 plate, to, rgb[3]; char s[24]; u8 colour[24]; float px, tall; ar_caption fit; } od_text;
typedef struct {
    od_header h;
    od_strip strip[OD_MAX_STRIPS];
    los_overlay_point p[OD_MAX_POINTS];    /* each strip: left/right pairs, state 1 = drawable */
    od_text text[OD_MAX_TEXTS];
    od_follow follow[OD_MAX_FOLLOW];
} od_frame;
static od_frame g_od_work, g_od_published, g_od_render;
static volatile u32 g_od_exchange;
static u32 g_od_sequence, g_od_last;

/* chosen: last selected; seen also counts the scan for always=1. picked, unit: valid during one refresh only */
typedef struct { u32 id, seen, chosen, picked; const u8 *unit; wg_glider glide; } od_track;
static od_track g_od_track[OD_MAX_UNITS];
static u32 g_od_tracked;
static struct { wg_glider glide; u32 refresh; } g_od_aim[OD_MAX_AIMS];   /* in use: of the last refresh */
static u32 g_od_refresh;
static long long g_od_now;             /* this refresh's moment */

typedef struct { u32 key; float z; u32 state; } od_height_entry;   /* state 1 terrain, 2 none (water/off map) */
static od_height_entry g_od_heights[OD_CACHE];
static const void *g_od_world;
static float g_od_units;
static u32 g_od_queries;
static view_lens g_od_lens;           /* the camera at this refresh */
static u32 g_od_unpicked;      /* 1 while drawing units that are not selected: OD_SPARE_* are kept back */
static u32 g_od_markers_due;   /* 1 while the artillery markers are still to come: half of that room is */
static u32 g_od_scanned;       /* tick of the last od_scan */

/* One line per milestone, as los_log_once. */
enum { OD_DIAG_PRODUCER, OD_DIAG_RENDER, OD_DIAG_OWN, OD_DIAG_DRAWN, OD_DIAG_ROUTE, OD_DIAG_QUEUE,
       OD_DIAG_QUEUE_MISSING, OD_DIAG_TARGET, OD_DIAG_FULL, OD_DIAG_MARKER, OD_DIAG_PULL, OD_DIAG_NO_PULL,
       OD_DIAG_QUEUE_UNIT, OD_DIAG_QUEUE_STACK, OD_DIAG_QUEUE_NO_STACK, OD_DIAG_PLACE, OD_DIAG_SLOT, OD_DIAG_ALWAYS,
       OD_DIAG_OTHER_ROUTE };
static volatile u32 g_od_diagnostics;
static void od_log_once(u32 stage, const char *message)
{
    if (first_time(&g_od_diagnostics,stage)) log_s(message);
}

/* Object id -> object, as 0xB006D0. */
static const u8 *od_object(u32 id)
{
    u32 bank = id >> 16, index = id & 0xFFFF;
    if (id == 0xFFFFFFFFu || bank >= 15 || bank >= *g_od_object_banks) return 0;
    const u8 *entry = g_od_objects+bank*0x50;
    const u32 *data = (const u32 *)*(const u32 *)(entry+4);
    if (index >= *(const u32 *)(entry+8) || !mapped_ptr(data+index,4)) return 0;
    const u8 *object = (const u8 *)data[index];
    return mapped_ptr(object,0x24) ? object : 0;
}

static int od_unit_position(const u8 *unit, u32 id, float out[3])
{
    if (!mapped_ptr(unit,0xE8) || *(const u32 *)(unit+0x20) != id) return 0;
    const u8 *spatial = (const u8 *)(*(const u32 *)(unit+0xE4) & ~3u);
    if (!mapped_ptr(spatial,0x3C)) return 0;
    memcpy(out,spatial+0x30,12);
    return los_finite(out[0]) && los_finite(out[1]) && los_finite(out[2]);
}

/* A helicopter or plane (spatial kind, los-notes.md). */
static int od_flies(const u8 *unit)
{
    const u8 *spatial = (const u8 *)(*(const u32 *)(unit+0xE4) & ~3u);   /* of a unit od_unit_position has read */
    return mapped_ptr(spatial,0xE8) && *(const u32 *)(spatial+0xE4) >= 4;
}

/* Notes what strips laid out around base (x, y) move with; the number for od_strip, 0 when there is no room. */
static u32 od_follow_add(od_frame *f, const wg_glide *way, const float *base)
{
    if (f->h.follows == OD_MAX_FOLLOW) return 0;
    od_follow *o = &f->follow[f->h.follows++];
    o->way = *way; o->base[0] = base[0]; o->base[1] = base[1];
    return f->h.follows;
}

/* The way of the target id, which is at `at` now; 0 when there are too many. */
static const wg_glide *od_aim_way(u32 id, const float *at)
{
    u32 slot = OD_MAX_AIMS;
    for (u32 i = 0; i < OD_MAX_AIMS; i++) {
        if (g_od_aim[i].glide.id == id && g_od_aim[i].refresh && g_od_refresh-g_od_aim[i].refresh <= 1) { slot = i; break; }
        if (slot == OD_MAX_AIMS && (!g_od_aim[i].refresh || g_od_refresh-g_od_aim[i].refresh > 1)) slot = i;
    }
    if (slot == OD_MAX_AIMS) return 0;
    if (!g_od_aim[slot].refresh || g_od_refresh-g_od_aim[slot].refresh > 1) g_od_aim[slot].glide.id = 0xFFFFFFFFu;
    g_od_aim[slot].refresh = g_od_refresh;
    glider_step(&g_od_aim[slot].glide,id,at,g_od_units,g_od_now);
    return &g_od_aim[slot].glide.way;
}

/* Strips first .. last laid out so far move with from and to (od_strip). */
static void od_bind(od_frame *f, u32 first, u32 from, u32 to, int air)
{
    for (u32 i = first; i < f->h.strips; i++) {
        od_strip *s = &f->strip[i];
        s->to = (unsigned short)(!s->lead || s->lead == s->pairs ? to : 0);
        if (s->lead) { s->from = (unsigned short)from; s->air = (u8)(from && air); }
    }
}

/* The team object of the player who owns unit id, or 0. */
static const u8 *od_owner(u32 id)
{
    const u8 *link = sim_module(0,0x98,id,OD_VT_LINK_TEAM);
    return mapped_ptr(link,0x14) ? od_object(*(const u32 *)(link+0x10)) : 0;
}

/* A target's position while the local team sees it. */
static int od_target_position(u32 id, u32 team, float out[3])
{
    const u8 *unit = od_object(id);
    if (!unit || team >= 25 || !od_unit_position(unit,id,out) || !mapped_ptr(unit,0x144)) return 0;
    const u8 *visibility = (const u8 *)(*(const u32 *)(unit+0x140) & ~3u);
    if (!mapped_ptr(visibility,0x28+25*16)) return 0;
    u8 state = visibility[0x28+team*16];
    return state == 1 || state == 2;
}

/* The aim point of target id: a ground target's position (an object without a team, as a fire position's), or a
 * unit's while the local team sees it. */
static int od_aim_point(u32 target, u32 team, float out[3], u32 *unit_target)
{
    const u8 *o = od_object(target);
    *unit_target = 0;
    if (!o || !od_unit_position(o,target,out)) return 0;
    if (sim_module(0,0x98,target,OD_VT_LINK_TEAM)) { *unit_target = 1; return od_target_position(target,team,out); }
    return 1;
}

/* Each order's look, from WARNO's OrderDisplay.ndf (TOrderDisplayDrawInfo per EOrderType). The default colours are
 * WARNO's own too (colors.h), except supply's, the game's supply yellow. */
typedef struct {
    u32 color;          /* CO_*: colors.h */
    u8 line;            /* a line from where the order starts (WARNO: ColorLineStart/End given) */
    u8 arrow;           /* 1 an arrowhead at its end, 2 reversed (ReverseArrow), OD_REVERSE_HEADS of them */
    u8 route;           /* the current order follows the unit's planned route (DisplayWaypoints) */
    u8 hatched;
    u8 start_alpha;     /* ColorLineStart alpha, of OD_WARNO_ALPHA at the line's end */
    u8 circle_alpha;    /* ColorCircleDestination alpha; 0 no circle at the destination */
    u8 circle_start;    /* MustDrawCircleStart: also one where the order starts */
    u8 radius;          /* CircleDestinationRadius in thousands */
} od_look;
static const od_look g_od_looks[OD_STYLES] = {
    [OD_MOVE]       = {CO_MOVE,     1,1,1,0, 50,  0,0,2},
    [OD_QUICK_MOVE] = {CO_FAST,     1,1,1,0, 50,  0,0,2},
    [OD_REVERSE]    = {CO_REVERSE,  1,2,1,0, 50,  0,0,2},
    [OD_HUNT]       = {CO_HUNT,     1,1,1,1, 50,  0,0,2},
    [OD_ATTACK]     = {CO_ATTACK,   1,0,0,0, 50,180,0,2},
    [OD_UNLOAD]     = {CO_UNLOAD,   1,0,1,0, 50,160,0,2},   /* in place: the circle alone */
    [OD_LOAD]       = {CO_LOAD,     1,0,1,0, 50,225,1,2},
    [OD_ALTITUDE]   = {CO_ALTITUDE, 1,0,1,0, 50,220,0,3},
    [OD_EVACUATE]   = {CO_EVACUATE, 0,0,0,0,  0,160,0,4},
    [OD_SUPPLY]     = {CO_SUPPLY,   1,1,1,0, 50,  0,0,2},   /* WARNO's move look, in the game's supply yellow */
    [OD_OTHER]      = {CO_OTHER,    1,1,1,0, 50,  0,0,2},
};

/* Token -> style, and its name for the log. WARNO draws SupplyUnit as a move and has no entry for AskForSupply or
 * GoGetSupply; all three take the supply yellow of the LoS supply ring and the refilling icons instead. */
static const struct { unsigned short offset; u8 style; const char *name; } g_od_tokens_map[] = {
    {0x10,OD_NONE,"None"}, {0x14,OD_NONE,"DoNothing"}, {0x1C,OD_NONE,"Stop"}, {0x20,OD_NONE,"StandBy"},
    {0x18,OD_MOVE,"Move"}, {0x2C,OD_MOVE,"FollowFormation"}, {0x68,OD_MOVE,"EnterDistrict"},
    {0x6C,OD_MOVE,"AirplanePatrol"}, {0x5C,OD_SUPPLY,"SupplyUnit"}, {0x60,OD_SUPPLY,"AskForSupply"},
    {0x64,OD_SUPPLY,"GoGetSupply"},
    {0x58,OD_REVERSE,"Reverse"}, {0x4C,OD_HUNT,"MoveAndAttack"},
    {0x24,OD_ATTACK,"Attack"}, {0x28,OD_ATTACK,"Attack2"}, {0x30,OD_ATTACK,"Shoot"},
    {0x70,OD_ATTACK,"AirplaneAttack"}, {0x88,OD_ATTACK,"AirplaneShoot"},
    {0x3C,OD_UNLOAD,"UnloadFromTransport"},
    {0x74,OD_LOAD,"LoadIntoTransport"}, {0x78,OD_LOAD,"LoadUnit"}, {0x7C,OD_LOAD,"GenericLoadUnit"},
    {0x40,OD_ALTITUDE,"Land"}, {0x44,OD_ALTITUDE,"GoUp"}, {0x48,OD_ALTITUDE,"GoDown"},
    {0x84,OD_EVACUATE,"AirplaneEvacuate"},
};
#define OD_TOKEN_MOVE   0x18
#define OD_TOKEN_FOLLOW 0x2C
#define OD_TOKEN_NONE   0x10
#define OD_TOKEN_UNLOAD 0x3C
/* A group's order id (+8C, the enum at 0x1D85488..0x1D855A8), from which its init rebuilds the token at +88. */
#define OD_GROUP_ORDER_ID  0x8C
#define OD_ORDER_ID_UNLOAD 0x0E

/* The token at field offset of the singleton, or 0 when it cannot be read. */
static u32 od_token(u32 offset)
{
    const u8 *tokens = (const u8 *)*g_od_tokens;
    return mapped_ptr(tokens,0x8C) ? *(const u32 *)(tokens+offset) : 0;
}

/* The order token of a group (mapped to OD_GROUP_OPTIONS+2). The game's id -> token switch (0xD2DB70) has no case for
 * UnloadFromTransport, so an unload's group holds the None token; its order id still says what it is. */
static u32 od_group_token(const u8 *g)
{
    u32 token = *(const u32 *)(g+0x88);
    if (*(const u32 *)(g+OD_GROUP_ORDER_ID) == OD_ORDER_ID_UNLOAD && token == od_token(OD_TOKEN_NONE)) {
        u32 unload = od_token(OD_TOKEN_UNLOAD);
        if (unload) return unload;
    }
    return token;
}

static u32 od_style(u32 token, u32 *offset, const char **name)
{
    *offset = 0; *name = "an unmapped";
    const u8 *tokens = (const u8 *)*g_od_tokens;
    if (!mapped_ptr(tokens,0x8C)) return OD_NONE;
    for (u32 i = 0; i < sizeof g_od_tokens_map/sizeof g_od_tokens_map[0]; i++)
        if (*(const u32 *)(tokens+g_od_tokens_map[i].offset) == token) {
            *offset = g_od_tokens_map[i].offset; *name = g_od_tokens_map[i].name;
            return g_od_tokens_map[i].style;
        }
    return OD_OTHER;
}

typedef struct { u32 has_dest, target; int road; float dest[3]; } od_params;
static void od_read_params(const u8 *p, od_params *out)
{
    memset(out,0,sizeof *out);
    out->target = 0xFFFFFFFFu;
    out->road = -1;
    if (!mapped_ptr(p,0x18)) return;
    u32 dest = 0, target = 0;
    switch (*(const u32 *)p) {
    case OD_VT_MOVE: out->road = *(const int *)(p+0x14); dest = 4; break;
    case OD_VT_DESTINATION: dest = 4; break;
    case OD_VT_TARGET: case OD_VT_ATTACK: case OD_VT_SHOOT: target = 4; break;
    case OD_VT_DEST_TARGET: target = 4; dest = 8; break;
    case OD_VT_LOAD: dest = 4; target = 0x10; break;
    default: return;
    }
    if (target) out->target = *(const u32 *)(p+target);
    if (dest) {
        memcpy(out->dest,p+dest,12);
        out->has_dest = los_finite(out->dest[0]) && los_finite(out->dest[1]);   /* +inf = unset */
    }
}

/* The box the game keeps every ordered point in (0xBB0B50, called on each order's click): [world+30], least x, y at +10 and
 * greatest at +18. known 0: not read, or not a box. */
static struct { const u8 *world; u32 tick; int known; float low[2], high[2]; } g_od_map;
static void od_map_read(const u8 *world, u32 tick)
{
    if (g_od_map.world == world && g_od_map.known && tick-g_od_map.tick < 1000) return;
    g_od_map.world = world; g_od_map.tick = tick; g_od_map.known = 0;
    const u8 *box = mapped_ptr(world,0x34) ? (const u8 *)*(const u32 *)(world+0x30) : 0;
    if (!mapped_ptr(box,0x20)) return;
    memcpy(g_od_map.low,box+0x10,8); memcpy(g_od_map.high,box+0x18,8);
    for (u32 i = 0; i < 2; i++)
        if (!los_finite(g_od_map.low[i]) || !los_finite(g_od_map.high[i]) ||
            !(g_od_map.high[i]-g_od_map.low[i] > g_od_units*OD_OFF_MAP_M)) return;
    g_od_map.known = 1;
}

/* Whether (x, y) can be where an order goes. */
static int od_on_map(const float *at)
{
    float slack = g_od_units*OD_OFF_MAP_M;
    if (!g_od_map.known) return 1;
    for (u32 i = 0; i < 2; i++)
        if (!(at[i] >= g_od_map.low[i]-slack && at[i] <= g_od_map.high[i]+slack)) return 0;
    return 1;
}

/* od_read_params without a destination off the map: nobody ordered that (user, 2027-01-01: a queued unload now and then drew
 * an arrow off the map). An unload is in place then, a queued movement goes to its slot or click point. */
static void od_order_params(const u8 *p, od_params *out)
{
    od_read_params(p,out);
    if (out->has_dest && !od_on_map(out->dest)) out->has_dest = 0;
}

/* Each distinct order seen (type, the stack's type a follower shows, parameter class, road policy, options byte +1)
 * once, so a test run shows what the game sends. */
static struct { u32 token, look, vt; int road, fast; } g_od_seen[48];
static u32 g_od_seen_count;
/* look_name: the order a follower shows (its stack's), or 0 when it shows its own. options1: the group's options byte
 * +1, -1 when the order has no group. */
static const char *const g_od_style_names[OD_STYLES] = {"none","move","quick move","reverse","hunt","attack","unload",
                                                       "load","altitude","evacuate","supply","other (gray)"};
static void od_log_order(u32 token, u32 look, const char *name, const char *look_name, const u8 *params, int road,
                         int options1, u32 style, int queued)
{
    u32 vt = mapped_ptr(params,4) ? *(const u32 *)params : 0;
    if (g_od_seen_count == sizeof g_od_seen/sizeof g_od_seen[0]) return;
    for (u32 i = 0; i < g_od_seen_count; i++)
        if (g_od_seen[i].token == token && g_od_seen[i].look == look && g_od_seen[i].vt == vt &&
            g_od_seen[i].road == road && g_od_seen[i].fast == options1) return;
    g_od_seen[g_od_seen_count].token = token; g_od_seen[g_od_seen_count].look = look;
    g_od_seen[g_od_seen_count].vt = vt; g_od_seen[g_od_seen_count].road = road;
    g_od_seen[g_od_seen_count++].fast = options1;
    sbuf b = SBUF(224);
    sb_s(&b,"dui: orders: "); sb_s(&b,queued ? "queued " : ""); sb_s(&b,name);
    sb_s(&b," order (token "); sb_x(&b,token); sb_s(&b,")");
    if (look_name) { sb_s(&b," following its stack's "); sb_s(&b,look_name); }
    sb_s(&b,", parameters "); sb_x(&b,vt);
    if (road >= 0) { sb_s(&b,", road policy "); sb_i(&b,road & 7); }
    if (options1 >= 0) { sb_s(&b,", options +1 = "); sb_i(&b,options1 > 9 ? 9 : options1); }
    sb_s(&b,", drawn as "); sb_s(&b,g_od_style_names[style < OD_STYLES ? style : OD_OTHER]); sb_log(&b);
}

/* Ground height at (x,y) through a cell cache: 1 terrain, 2 none, 0 not known yet (query budget spent). */
static u32 od_height(float x, float y, float *z)
{
    if (!los_finite(x) || !los_finite(y)) return 2;
    float q = g_od_units*OD_CACHE_M, fx = x/q, fy = y/q;
    int qx = (int)(fx+(fx >= 0 ? .5f : -.5f)), qy = (int)(fy+(fy >= 0 ? .5f : -.5f));
    if (qx < -32000 || qx > 32000 || qy < -32000 || qy > 32000) return 2;
    u32 key = ((u32)(qx+32768) << 16 | (u32)(qy+32768)) + 1;
    u32 h = (key*2654435761u) >> (32-OD_CACHE_BITS), slot = OD_CACHE;
    for (u32 i = 0; i < 8; i++) {
        od_height_entry *e = &g_od_heights[(h+i) & (OD_CACHE-1)];
        if (e->key == key) { *z = e->z; return e->state; }
        if (!e->key) { slot = (h+i) & (OD_CACHE-1); break; }
    }
    if (g_od_queries >= OD_QUERIES-(g_od_unpicked ? OD_SPARE_QUERIES : 0)) return 0;
    if (slot == OD_CACHE) slot = (h+(g_od_queries & 7)) & (OD_CACHE-1);
    g_od_queries++;
    od_height_entry *e = &g_od_heights[slot];
    e->key = key;
    e->state = world_ground_height(x,y,&e->z) ? 1 : 2;
    if (e->state == 2) e->z = 0;
    *z = e->z;
    return e->state;
}

/* Half a stroke's width at a point: `half`, or what `pixels` need there. */
static float od_half(float x, float y, float z, float half, float pixels)
{
    float need = view_pixel(&g_od_lens,x,y,z)*pixels;
    return !(need > half) ? half : need > half*OD_MAX_ZOOM ? half*OD_MAX_ZOOM : need;
}

/* How many times larger an arrowhead or circle at a point is drawn, to go with a line's width there. */
static float od_zoom(float x, float y, float z)
{
    static const float steps[] = {1,1.5f,2,3,4,6,8,OD_MAX_ZOOM};
    float half = g_od_units*OD_HALF_WIDTH_M, need = od_half(x,y,z,half,OD_MIN_HALF_PX)/half;
    for (u32 i = 0; i < sizeof steps/sizeof steps[0]; i++) if (need <= steps[i]) return steps[i];
    return OD_MAX_ZOOM;
}

/* What to multiply a style's circle radius by before od_zoom does, for an unload's slower growth. */
static float od_circle_share(u32 style, float x, float y, float z)
{
    if (style != OD_UNLOAD) return 1;
    float zoom = od_zoom(x,y,z);
    return (1+(zoom-1)*OD_UNLOAD_GROWTH)/zoom;
}

static int od_room(const od_frame *f, u32 pairs)
{
    u32 strips = OD_MAX_STRIPS-(g_od_unpicked ? OD_SPARE_STRIPS : g_od_markers_due ? OD_SPARE_STRIPS/2 : 0);
    u32 points = OD_MAX_POINTS-(g_od_unpicked ? OD_SPARE_POINTS : g_od_markers_due ? OD_SPARE_POINTS/2 : 0);
    if (f->h.strips < strips && f->h.next+pairs*2 <= points) return 1;
    od_log_once(OD_DIAG_FULL,"dui: orders: frame full; some order lines dropped\n");
    return 0;
}

static od_strip *od_strip_new(od_frame *f, u32 pairs, u32 colour)
{
    od_strip *s = &f->strip[f->h.strips++];
    memset(s,0,sizeof *s);
    s->start = f->h.next; s->pairs = pairs; s->colour = colour;
    return s;
}

static void od_point(los_overlay_point *p, float x, float y, float z, int known)
{ p->position[0] = x; p->position[1] = y; p->position[2] = z; p->state = known ? 1u : 0u; }

static float od_length(float x, float y) { return wg_sqrt(x*x+y*y); }

/* A circle of radius_m (centre of its stroke) around (x,y). Over water a point takes the height of the last ground
 * before it, as od_emit_path's; with none at all base_z. */
static void od_emit_ring(od_frame *f, float x, float y, float base_z, float radius_m, u32 colour)
{
    u32 pairs = OD_RING_SEGMENTS+1;
    if (!od_room(f,pairs)) return;
    float r = g_od_units*radius_m*od_zoom(x,y,base_z), w = od_half(x,y,base_z,g_od_units*OD_RING_HALF_M,OD_MIN_STROKE_PX);
    od_strip_new(f,pairs,colour);
    float at[OD_RING_SEGMENTS+1][3], last = base_z;
    u32 state[OD_RING_SEGMENTS+1], first = pairs;
    for (u32 i = 0; i < pairs; i++) {
        los_overlay_ring_direction((i%OD_RING_SEGMENTS)*(LOS_OVERLAY_RING/OD_RING_SEGMENTS),&at[i][0],&at[i][1]);
        at[i][2] = 0;
        state[i] = od_height(x+at[i][0]*r,y+at[i][1]*r,&at[i][2]);
        if (state[i] == 1 && first == pairs) { first = i; last = at[i][2]; }
    }
    for (u32 i = 0; i < pairs; i++) {
        float dx = at[i][0], dy = at[i][1], z = at[i][2];
        if (state[i] == 1) last = z; else z = last;
        int known = state[i] != 0 || first < pairs;      /* not looked up yet: as the ground beside it */
        od_point(&f->p[f->h.next++],x+dx*(r-w),y+dy*(r-w),z,known);
        od_point(&f->p[f->h.next++],x+dx*(r+w),y+dy*(r+w),z,known);
    }
}

/* A ground-draped ribbon along path[0..n-1] in look's style: its alpha rises from look->start_alpha at the start to the
 * colour's own over OD_GRADIENT_M (WARNO's ColorLineStart -> ColorLineEnd), hatched lines leave gaps, and the end has
 * an arrowhead (1; 2: OD_REVERSE_HEADS reversed ones), or stops trim_m short of it (where a circle takes the arrowhead's place). Samples
 * are anchored at each segment's far end, so a unit driving along a segment leaves its samples (and their cached
 * heights) where they are; dashes are counted from the end for the same reason. */
static void od_emit_path(od_frame *f, float (*path)[2], u32 n, float base_z, u32 colour, const od_look *look,
                         int arrow, float trim_m)
{
    static float c[OD_MAX_SAMPLES][3], along[OD_MAX_SAMPLES];
    static u8 known[OD_MAX_SAMPLES];
    float units = g_od_units, step = units*OD_SAMPLE_M, w = units*OD_HALF_WIDTH_M;
    float tip[2] = {path[n-1][0],path[n-1][1]}, dir[2] = {0,0};
    float zoom = od_zoom(tip[0],tip[1],base_z), dashes = zoom, head = units*OD_ARROW_LENGTH_M*zoom;
    trim_m *= zoom;       /* the circle there grows as much */
    u32 heads = arrow == 2 ? OD_REVERSE_HEADS : arrow ? 1 : 0;
    /* A route's last waypoints can lie closer together than the arrowhead is long: it takes their place. */
    float room = arrow ? head : units*trim_m;
    while (n > 2 && !(od_length(tip[0]-path[n-2][0],tip[1]-path[n-2][1]) > room)) {
        path[n-2][0] = tip[0]; path[n-2][1] = tip[1]; n--;
    }
    if (arrow || trim_m > 0) {
        float dx = path[n-1][0]-path[n-2][0], dy = path[n-1][1]-path[n-2][1], l = od_length(dx,dy);
        if (arrow && zoom > 1 && !(l > head*1.2f)) {              /* a short last leg keeps what fits */
            zoom = l/(units*OD_ARROW_LENGTH_M*1.2f);
            if (zoom < 1) zoom = 1;
            head = units*OD_ARROW_LENGTH_M*zoom;
        }
        while (heads > 1 && !(l > head*(float)heads)) heads--;
        float al = arrow ? head*(float)heads : units*trim_m;
        if (l > al) {
            dir[0] = dx/l; dir[1] = dy/l;
            path[n-1][0] = tip[0]-dir[0]*al; path[n-1][1] = tip[1]-dir[1]*al;
        } else arrow = 0;
    }
    /* Far away, or with very many lines, every second or fourth sample does. */
    if (dashes >= 3 || f->h.next > OD_MAX_POINTS/2) step *= 2;
    if (f->h.next > OD_MAX_POINTS/4*3) step *= 2;
    /* A line longer than the samples reach is sampled more coarsely, not cut short. */
    float total = 0, reach = step*(float)(OD_MAX_SAMPLES-n-2);
    for (u32 i = 0; i+1 < n; i++) total += od_length(path[i+1][0]-path[i][0],path[i+1][1]-path[i][1]);
    if (total > reach) step *= total/reach;
    u32 m = 0, lead = 0;
    for (u32 i = 0; i+1 < n && m < OD_MAX_SAMPLES; i++) {
        float ax = path[i][0], ay = path[i][1], bx = path[i+1][0], by = path[i+1][1];
        float dx = bx-ax, dy = by-ay, l = od_length(dx,dy);
        if (!(l > units*.01f)) continue;
        if (!m) { c[m][0] = ax; c[m][1] = ay; m++; }
        u32 k = (u32)(l/step);
        if ((float)k*step >= l-units) k = k ? k-1 : 0;    /* no sample within a metre of the start */
        for (; k >= 1 && m+1 < OD_MAX_SAMPLES; k--) {
            c[m][0] = bx-dx/l*step*(float)k; c[m][1] = by-dy/l*step*(float)k; m++;
        }
        c[m][0] = bx; c[m][1] = by; m++;
        if (!lead) lead = m;
    }
    if (m < 2 || !od_room(f,m)) return;
    /* Heights. Ground with no terrain (water) takes the nearest terrain height before it on this ribbon, else the
     * first one after it, else (all water) base_z, the unit's height. Heights not looked up yet (the budget) lie between
     * their neighbours', so a line has no holes while they come in; every OD_COARSEth is asked for first, and other lines'
     * details leave a share of the budget to it. */
    for (u32 pass = 0; pass < 2; pass++) for (u32 i = 0; i < m; i++) {
        int coarse = !(i & (OD_COARSE-1)) || i == m-1;
        if (coarse == (int)pass) continue;
        u32 spent = g_od_queries;
        if (pass && spent < OD_QUERIES && spent >= OD_FINE_QUERIES) g_od_queries = OD_QUERIES;
        known[i] = (u8)od_height(c[i][0],c[i][1],&c[i][2]);
        if (pass && spent < OD_QUERIES && spent >= OD_FINE_QUERIES) g_od_queries = spent;
    }
    u32 first = m, before = m;
    for (u32 i = 0; i < m; i++) {
        if (known[i] == 1 && first == m) first = i;
        along[i] = i ? along[i-1]+od_length(c[i][0]-c[i-1][0],c[i][1]-c[i-1][1]) : 0;
    }
    float last = first < m ? c[first][2] : base_z;
    for (u32 i = 0; i < m; i++) {
        if (known[i] == 1) last = c[i][2];
        else if (known[i] == 2) c[i][2] = last;
        else continue;
        for (u32 k = before < m ? before+1 : 0; k < i; k++) {
            float t = before < m && along[i] > along[before] ? (along[k]-along[before])/(along[i]-along[before]) : 1;
            c[k][2] = before < m ? c[before][2]+(c[i][2]-c[before][2])*t : c[i][2];
        }
        before = i;
    }
    for (u32 i = 0; i < m; i++) {
        if (before < m && i > before) c[i][2] = c[before][2];
        known[i] = before < m;
    }
    u32 full = colour >> 24, low = full*look->start_alpha/OD_WARNO_ALPHA;
    float ramp = units*OD_GRADIENT_M, dash = units*OD_DASH_M*dashes, period = units*(OD_DASH_M+OD_GAP_M)*dashes;
    if (ramp > along[m-1]/2) ramp = along[m-1]/2;       /* a short line reaches its colour too */
    od_strip *s = od_strip_new(f,m,colour);
    s->lead = lead; s->half = w; s->px = OD_MIN_HALF_PX;
    s->caps = (u8)(LOS_RIBBON_START | (arrow ? 0 : LOS_RIBBON_END));
    for (u32 i = 0; i < m; i++) {
        const float *a = c[i ? i-1 : 0], *b = c[i+1 < m ? i+1 : m-1];
        float tx = b[0]-a[0], ty = b[1]-a[1], l = od_length(tx,ty);
        float wide = od_half(c[i][0],c[i][1],c[i][2],w,OD_MIN_HALF_PX);
        float nx = l > 0 ? -ty/l*wide : 0, ny = l > 0 ? tx/l*wide : 0;
        float t = along[i] < ramp ? along[i]/ramp : 1;
        u32 alpha = low+(u32)((float)(full-low)*t+.5f), state = OD_POINT_ALPHA | alpha << 8;
        if (look->hatched && i+1 < m) {
            float back = along[m-1]-(along[i]+along[i+1])*.5f;
            if (back-(float)(int)(back/period)*period >= dash) state |= OD_POINT_GAP;
        }
        od_point(&f->p[f->h.next],c[i][0]+nx,c[i][1]+ny,c[i][2],known[i]);
        f->p[f->h.next++].state |= state;
        od_point(&f->p[f->h.next],c[i][0]-nx,c[i][1]-ny,c[i][2],known[i]);
        f->p[f->h.next++].state |= state;
    }
    if (!arrow) return;
    /* Forward: wide at the ribbon's end, the point at the tip. Reversed (Reverse): each head's point is nearer the unit
     * and its wide side nearer the tip, so the heads point back at the unit. */
    float hw = units*zoom*(arrow == 2 ? OD_REVERSE_HALF_M : OD_ARROW_HALF_M), nx = -dir[1]*hw, ny = dir[0]*hw;
    float from[3] = {path[n-1][0],path[n-1][1],c[m-1][2]};
    int from_ok = known[m-1];
    for (u32 k = 1; k <= heads && od_room(f,2); k++) {
        float left = head*(float)(heads-k), to[3] = {tip[0]-dir[0]*left,tip[1]-dir[1]*left,from[2]}, z;
        u32 st = od_height(to[0],to[1],&z);
        if (st == 1) to[2] = z;
        const float *wide = arrow == 2 ? to : from, *point = arrow == 2 ? from : to;
        int ok = from_ok;
        od_strip_new(f,2,colour)->caps = LOS_RIBBON_START;
        od_point(&f->p[f->h.next++],wide[0]+nx,wide[1]+ny,wide[2],ok);
        od_point(&f->p[f->h.next++],wide[0]-nx,wide[1]-ny,wide[2],ok);
        od_point(&f->p[f->h.next++],point[0],point[1],point[2],ok);
        od_point(&f->p[f->h.next++],point[0],point[1],point[2],ok);
        from[0] = to[0]; from[1] = to[1]; from[2] = to[2];
    }
}

/* Leaves out points of way[0..n-1] that lie within a metre of the line without them, or within 2, 4 ... until at most `most`
 * are left. From the end back, so that a unit on its way does not change the choice ahead of it. */
static float g_od_way[OD_MAX_WAY+2][2];
static u32 od_thin(float (*way)[2], u32 n, u32 most)
{
    for (float off = g_od_units; n > most && off < g_od_units*1e6f; off *= 2) {
        u32 to = n-1, from = n-1;       /* kept so far: way[to..n-1]; from: where the first of them was */
        while (from > 0) {
            u32 next = from-1;
            /* as far back as the line from `from` still passes everything skipped, 32 points at most */
            while (next > 0 && from-next < 32) {
                float dx = way[next-1][0]-way[from][0], dy = way[next-1][1]-way[from][1], l = od_length(dx,dy);
                int fits = l > 0;
                for (u32 k = next; fits && k < from; k++) {
                    float px = way[k][0]-way[from][0], py = way[k][1]-way[from][1];
                    float side = (px*dy-py*dx)/l, along = (px*dx+py*dy)/l;
                    if (side > off || side < -off || along < -off || along > l+off) fits = 0;
                }
                if (!fits) break;
                next--;
            }
            to--; way[to][0] = way[next][0]; way[to][1] = way[next][1];     /* to >= next: behind all that is still read */
            from = next;
        }
        n -= to;
        for (u32 i = 0; i < n; i++) { way[i][0] = way[to+i][0]; way[i][1] = way[to+i][1]; }
    }
    return n;
}

/* The remaining route of the unit's move towards goal: [start, waypoints being driven ... last]; 0 if none. */
static u32 od_route(u32 id, const float start[2], const float goal[2], float (*path)[2])
{
    const u8 *h = sim_module(0,0xA8,id,OD_VT_LAND_HANDLER);
    if (!mapped_ptr(h,0x268)) return 0;
    const u8 *wp = (const u8 *)*(const u32 *)(h+0x25C);
    u32 n = *(const u32 *)(h+0x260);
    int cur = *(const int *)(h+0x264);
    /* A stale count must not walk megabytes past a valid pointer. */
    if (!n || n > OD_MAX_WAY || cur < 0 || (u32)cur >= n || !mapped_ptr(wp,n*0x34)) return 0;
    const float *end = (const float *)(wp+(n-1)*0x34+4);
    float slack = g_od_units*OD_ROUTE_SLACK_M;
    if (!los_finite(end[0]) || !los_finite(end[1])) return 0;
    if (!(od_length(end[0]-goal[0],end[1]-goal[1]) <= slack)) {
        od_log_once(OD_DIAG_OTHER_ROUTE,"dui: orders: a planned route ends elsewhere than its order; a straight line instead\n");
        return 0;
    }
    u32 k = 0;
    g_od_way[k][0] = start[0]; g_od_way[k][1] = start[1]; k++;
    for (u32 i = (u32)cur; i < n; i++) {
        const float *w = (const float *)(wp+i*0x34+4);
        if (!los_finite(w[0]) || !los_finite(w[1])) continue;
        g_od_way[k][0] = w[0]; g_od_way[k][1] = w[1]; k++;
    }
    static u32 longest = 128;
    if (k > longest*2) {
        longest = k;
        sbuf b = SBUF(100);
        sb_s(&b,"dui: orders: a long route, points "); sb_u(&b,k); sb_log(&b);
    }
    k = od_thin(g_od_way,k,OD_MAX_PATH-1);
    if (k >= OD_MAX_PATH) return 0;
    memcpy(path,g_od_way,k*sizeof path[0]);
    od_log_once(OD_DIAG_ROUTE,"dui: orders: following a unit's planned route\n");
    return k;
}

/* An order that only marks a place, queued after a movement line: an unload where the unit will stand, or an aircraft's
 * evacuate (no destination in either). Its circle replaces that line's arrowhead; returns its style, else 0. */
static u32 od_end_marker(u32 token, const u8 *params)
{
    u32 offset;
    const char *name;
    u32 style = od_style(token,&offset,&name);
    if (style == OD_ALTITUDE) return style;
    if (style != OD_UNLOAD && style != OD_EVACUATE) return 0;
    od_params p;
    od_order_params(params,&p);
    return p.has_dest || p.target != 0xFFFFFFFFu ? 0 : style;
}

/* place: the unit's slot in a queued group (od_group_slot), else the group's position (TGroupModule +BC, XYZ, filled
 * from its creation property 0x4B, the order's click point, by the group's init 0xAC1A70 through 0xAB7800). A queued Move has no parameters (+90 null) until it starts,
 * so this is its destination; has_place 0 for the current order and when it is unset (+inf).
 * look: the token whose look is drawn, token itself unless the unit follows its stack (od_unit). options1: the
 * group's options byte +1 (OD_GROUP_OPTIONS; 0 a fast move), -1 when no group is known for the order. */
typedef struct { u32 token, look, alpha; const u8 *params; int current, has_place, options1; float place[3]; } od_order;

/* The first few such orders' own idea of a destination, for the notes. */
static void od_altitude_say(u32 id, const od_params *p, const od_order *o, const float *at)
{
    static u32 last, said;
    if (said >= 8 || id == last) return;
    last = id; said++;
    sbuf b = SBUF(220);
    sb_s(&b,"dui: orders: land/climb order of "); sb_x(&b,id); sb_s(&b,o->current ? ", current" : ", queued"); sb_s(&b,", metres from it: destination ");
    if (p->has_dest) sb_f(&b,od_length(p->dest[0]-at[0],p->dest[1]-at[1])/g_od_units,0); else sb_s(&b,"unset");
    sb_s(&b,", click ");
    if (o->has_place) sb_f(&b,od_length(o->place[0]-at[0],o->place[1]-at[1])/g_od_units,0); else sb_s(&b,"unset");
    sb_log(&b);
}

/* Where a destination off the map came from, and what an unload that has a destination is: neither is settled (notes, "A queued
 * unload's arrow off the map"). A few lines of each. */
static void od_place_say(u32 id, const od_order *o, const char *what, const float *place, const float *at)
{
    static struct { u32 id, token; const char *what; } last;
    static u32 said;
    if (said >= 24 || (last.id == id && last.token == o->token && last.what == what)) return;
    last.id = id; last.token = o->token; last.what = what; said++;
    sbuf b = SBUF(320);
    sb_s(&b,"dui: orders: "); sb_s(&b,what); sb_s(&b,", unit "); sb_x(&b,id); sb_s(&b,o->current ? ", current" : ", queued");
    sb_s(&b," token "); sb_x(&b,o->token); sb_s(&b," shown as "); sb_x(&b,o->look);
    sb_s(&b,", metres: place "); sb_f(&b,place[0]/g_od_units,0); sb_s(&b,","); sb_f(&b,place[1]/g_od_units,0);
    sb_s(&b,", from "); sb_f(&b,at[0]/g_od_units,0); sb_s(&b,","); sb_f(&b,at[1]/g_od_units,0);
    sb_s(&b,", map "); sb_f(&b,g_od_map.low[0]/g_od_units,0); sb_s(&b,","); sb_f(&b,g_od_map.low[1]/g_od_units,0);
    sb_s(&b," to "); sb_f(&b,g_od_map.high[0]/g_od_units,0); sb_s(&b,","); sb_f(&b,g_od_map.high[1]/g_od_units,0);
    sb_log(&b);
}

/* What the place a leg starts from moves with (od_follow_add), and whether that flies. */
typedef struct { u32 follow; int air; } od_start;

/* One order of unit id, from end (where the previous one leaves the unit), which it advances; alpha is the line's
 * full alpha (WARNO's 160). cap is the next order's marker style (od_end_marker) and cap_alpha its alpha: a line with
 * an arrowhead ends in that order's circle instead, and 1 is returned. marked: this order is such a circle, already
 * drawn by the previous one. */
static int od_leg(od_frame *f, u32 id, const od_order *o, float end[2], od_start *start, float base_z, u32 team, u32 cap, u32 cap_alpha,
                  int marked)
{
    static float path[OD_MAX_PATH][2];
    u32 offset, own_offset, alpha = o->alpha;
    const char *name, *own_name;
    u32 style = od_style(o->look,&offset,&name);
    od_style(o->token,&own_offset,&own_name);
    if (style == OD_NONE) return 0;
    od_params p;
    od_read_params(o->params,&p);
    if (p.has_dest && style != OD_ALTITUDE) {
        if (!od_on_map(p.dest)) { od_place_say(id,o,"a destination off the map left out",p.dest,end); p.has_dest = 0; }
        else if (style == OD_UNLOAD) od_place_say(id,o,"an unload with a destination",p.dest,end);
    }
    if (offset == OD_TOKEN_MOVE && o->options1 == 0) style = OD_QUICK_MOVE;
    od_log_order(o->token,o->look,own_name,o->look != o->token ? name : 0,o->params,p.road,o->options1,style,
                 !o->current);
    if (marked) return 0;
    const od_look *look = &g_od_looks[style];
    float target[3], goal[2];
    int in_place = 0;
    u32 unit_target, aim = 0;
    /* Landing, climbing and descending happen where the helicopter is. What such an order carries as a destination or click
     * point is no place to go to: drawn, the line ran to the edge of the map (user, 2026-12-31). */
    if (style == OD_ALTITUDE) { goal[0] = end[0]; goal[1] = end[1]; in_place = 1; od_altitude_say(id,&p,o,end); }
    else if (p.target != 0xFFFFFFFFu && od_aim_point(p.target,team,target,&unit_target)) {
        const wg_glide *way = unit_target ? od_aim_way(p.target,target) : 0;
        if (way) { glide_at(way,g_od_now,target); aim = od_follow_add(f,way,target); }
        goal[0] = target[0]; goal[1] = target[1];
        od_log_once(OD_DIAG_TARGET,"dui: orders: drawing an order to a visible target\n");
    } else if (p.has_dest) { goal[0] = p.dest[0]; goal[1] = p.dest[1]; }
    /* Unload where it stands. An evacuate shows only as the circle ending the line before it (cap). */
    else if (style == OD_UNLOAD) { goal[0] = end[0]; goal[1] = end[1]; in_place = 1; }
    /* A queued movement without parameters goes to the unit's slot, else its group's click point. */
    else if (o->has_place && style != OD_ATTACK && style != OD_LOAD && style != OD_EVACUATE) {
        goal[0] = o->place[0]; goal[1] = o->place[1];
        od_log_once(OD_DIAG_PLACE,"dui: orders: a queued order without parameters goes to its slot or click point\n");
    }
    else return 0;
    u32 colour = co_argb(alpha,look->color), n = 0;
    /* The land handler keeps the last move's route after it ends: an order in place has none of its own. */
    if (look->line && o->current && look->route && !in_place) n = od_route(id,end,goal,path);
    if (!n) {
        path[0][0] = end[0]; path[0][1] = end[1];
        path[1][0] = goal[0]; path[1][1] = goal[1];
        n = 2;
    }
    if (n > 2) aim = 0;      /* a route ends where it was planned to */
    else if (in_place) aim = start->follow;
    float last[2] = {path[n-1][0],path[n-1][1]};
    u32 first = f->h.strips;
    int away = od_length(last[0]-end[0],last[1]-end[1]) > g_od_units*3 || n > 2;
    int capped = 0;
    if (look->line && away) {
        const od_look *marker = &g_od_looks[cap];
        float cap_radius = OD_RING_M*(float)marker->radius/2*od_circle_share(cap,last[0],last[1],base_z);
        capped = cap && look->arrow;
        od_emit_path(f,path,n,base_z,colour,look,capped ? 0 : look->arrow,capped ? cap_radius : 0);
        od_bind(f,first,start->follow,aim,start->air);
        first = f->h.strips;
        od_log_once(OD_DIAG_DRAWN,"dui: orders: order line drawn\n");
        if (capped) {
            u32 a = cap_alpha*marker->circle_alpha/OD_WARNO_ALPHA;
            od_emit_ring(f,last[0],last[1],base_z,cap_radius,co_argb(a > 255 ? 255 : a,marker->color));
            od_log_once(OD_DIAG_MARKER,"dui: orders: a queued unload/evacuate ends the line before it\n");
        }
    }
    if (look->circle_alpha) {
        /* An unload with somewhere to go is WARNO's UnloadAtPosition, whose circle is stronger (225). */
        u32 circle = look->circle_alpha == 160 && style == OD_UNLOAD && away ? 225 : look->circle_alpha;
        u32 a = alpha*circle/OD_WARNO_ALPHA;
        u32 rc = co_argb(a > 255 ? 255 : a,look->color);
        float radius = OD_RING_M*(float)look->radius/2*od_circle_share(style,last[0],last[1],base_z);
        if (look->circle_start && away) {
            od_emit_ring(f,end[0],end[1],base_z,radius,rc);
            od_bind(f,first,0,start->follow,0);
            first = f->h.strips;
        }
        od_emit_ring(f,last[0],last[1],base_z,radius,rc);
    }
    od_bind(f,first,0,aim,0);
    /* An attack leaves the unit where it is (it closes in only as far as it must). */
    if (style != OD_ATTACK) {
        end[0] = last[0]; end[1] = last[1];
        if (!in_place) { start->follow = aim; start->air = 0; }
    }
    return capped;
}

/* Queue diagnostics (queued orders were not drawn in a test and nothing said why): why a unit's groupable module was
 * not found, once, with the values that failed; and each change of a unit's queue, capped, with every group's id and
 * order token, so one test shows what the game keeps there. */
static void od_queue_why(const char *what, u32 id)
{
    static u32 logged;
    if (logged >= 2) return;
    module_span spans[2];
    module_spans(module_collection(0,0x80),spans);
    const u8 *m = module_of(0,0x80,id);
    logged++;
    sbuf b = SBUF(224);
    sb_s(&b,"dui: orders: no queue module for "); sb_s(&b,what); sb_s(&b," "); sb_x(&b,id);
    sb_s(&b,": key "); sb_x(&b,module_key(0x80));
    sb_s(&b,", spans "); sb_x(&b,spans[0].n); sb_s(&b,"/"); sb_x(&b,spans[1].n);
    sb_s(&b,", module "); sb_x(&b,(u32)m);
    if (mapped_ptr(m,12)) {
        sb_s(&b," vtable "); sb_x(&b,*(const u32 *)m);
        sb_s(&b," owner "); sb_x(&b,*(const u32 *)(m+8));
    }
    sb_log(&b);
}

static void od_queue_log(u32 id, const u8 *queue, u32 current)
{
    /* 40 lines and 16 units were spent before a test reached its unloads (2026-12-13 log). */
    static struct { u32 id, count; } seen[48];
    static u32 units, lines;
    if (lines >= 160) return;
    u32 count = *(const u32 *)(queue+0x20);
    const u32 *group = (const u32 *)*(const u32 *)(queue+0x1C);
    u32 i = 0;
    while (i < units && seen[i].id != id) i++;
    if (i < units && seen[i].count == count) return;
    if (i == units) { if (units == sizeof seen/sizeof seen[0]) return; seen[units++].id = id; }
    seen[i].count = count;
    lines++;
    sbuf b = SBUF(224);
    sb_s(&b,"dui: orders: unit "); sb_x(&b,id); sb_s(&b," state "); sb_x(&b,current);
    sb_s(&b,", queue "); sb_x(&b,count); sb_s(&b,":");
    for (u32 k = 0; k < count && k < 4 && mapped_ptr(group+k,4); k++) {
        const u8 *g = sim_module(1,0x88,group[k],OD_VT_GROUP);
        sb_s(&b," "); sb_x(&b,group[k]);
        sb_s(&b,g ? "=" : "=missing"); if (mapped_ptr(g,0x8C)) sb_x(&b,*(const u32 *)(g+0x88));
        if (mapped_ptr(g,OD_GROUP_OPTIONS+2)) {
            sb_s(&b,"/"); sb_u(&b,g[OD_GROUP_OPTIONS+1] > 9 ? 9 : g[OD_GROUP_OPTIONS+1]);
            sb_s(&b,"/"); sb_x(&b,*(const u32 *)(g+OD_GROUP_ORDER_ID));
        }
    }
    sb_log(&b);
}

/* The order queue a unit's Shift orders go to. The 2026-12-12 test found no groupable module on a selected unit (its
 * slot empty in a collection that has one): a unit follows its stack's orders (its state engine runs FollowFormation),
 * so the queue is looked for on the stack too, the company id at TCompanyUnitModule +10 (artillery.h). */
#define OD_VT_COMPANY_UNIT  0x019B2350u
#define OD_KEY_COMPANY_UNIT 0x148
static const u8 *od_queue(u32 id)
{
    const u8 *queue = sim_module(0,0x80,id,OD_VT_GROUPABLE);
    if (queue) { od_log_once(OD_DIAG_QUEUE_UNIT,"dui: orders: the order queue is the unit's own\n"); return queue; }
    const u8 *company = sim_module(0,OD_KEY_COMPANY_UNIT,id,OD_VT_COMPANY_UNIT);
    u32 stack = mapped_ptr(company,0x14) ? *(const u32 *)(company+0x10) : 0xFFFFFFFFu;
    queue = stack != 0xFFFFFFFFu ? sim_module(0,0x80,stack,OD_VT_GROUPABLE) : 0;
    if (queue) { od_log_once(OD_DIAG_QUEUE_STACK,"dui: orders: the order queue is the unit's stack's\n"); return queue; }
    od_queue_why("unit",id);
    if (stack != 0xFFFFFFFFu) od_queue_why("its stack",stack);
    else od_log_once(OD_DIAG_QUEUE_NO_STACK,"dui: orders: a unit without a queue has no stack either\n");
    return 0;
}

/* Where a group sends unit id: its slot, filled when the group is created, queued or not (0xABC100): records at +70,
 * count +74, 0x1C bytes each, unit id +0, XYZ +4. After a right-click drag the slots start at the press point while
 * +BC is the release point. 0 when the group has no slot for the unit. */
static int od_group_slot(const u8 *g, u32 id, float place[3])
{
    const u8 *r = (const u8 *)*(const u32 *)(g+0x70);
    u32 n = *(const u32 *)(g+0x74);
    if (!n || n > 256 || !mapped_ptr(r,n*0x1C)) return 0;
    for (; n; n--, r += 0x1C) {
        if (*(const u32 *)r != id) continue;
        memcpy(place,r+4,12);
        if (!los_finite(place[0]) || !los_finite(place[1])) return 0;
        od_log_once(OD_DIAG_SLOT,"dui: orders: a queued order goes to the unit's own slot\n");
        return 1;
    }
    return 0;
}

static void od_unit(od_frame *f, od_track *t, u32 alpha, u32 team)
{
    const u8 *unit = t->unit;
    u32 id = t->id;
    float position[3];
    if (!od_unit_position(unit,id,position)) return;
    /* From where it is shown now, which it leaves towards where it is. */
    glider_step(&t->glide,id,position,g_od_units,g_od_now);
    glide_at(&t->glide.way,g_od_now,position);
    od_start start = {od_follow_add(f,&t->glide.way,position),od_flies(unit)};
    float end[2] = {position[0],position[1]};
    od_order orders[OD_MAX_QUEUED+1];
    u32 n = 0;
    const u8 *se = sim_module(0,0xC8,id,OD_VT_STATE_ENGINE);
    if (!mapped_ptr(se,0x1C)) se = 0;
    const u8 *queue = od_queue(id);
    if (!mapped_ptr(queue,0x24)) queue = 0;
    const u32 *group = queue ? (const u32 *)*(const u32 *)(queue+0x1C) : 0;
    u32 count = queue ? *(const u32 *)(queue+0x20) : 0;
    if (count > 256 || !mapped_ptr(group,count*4)) count = 0;
    if (queue) od_queue_log(*(const u32 *)(queue+8),queue,se ? *(const u32 *)(se+0x10) : 0xFFFFFFFFu);
    /* queue[0] is the group being executed. A stack member runs FollowFormation to its slot in the stack's order
     * (2026-12-13 log: FollowFormation under a Move group and under a Reverse group), so it takes the look of that
     * order, its destination still its own slot. Only movement looks: an attack or load drawn to a formation slot
     * would point at the wrong place. */
    const u8 *front = count ? sim_module(1,0x88,group[0],OD_VT_GROUP) : 0;
    if (!mapped_ptr(front,OD_GROUP_OPTIONS+2)) front = 0;
    if (se) {
        u32 token = *(const u32 *)(se+0x10), look = token, front_token = front ? od_group_token(front) : 0;
        if (front && token == od_token(OD_TOKEN_FOLLOW) && token) {
            u32 offset;
            const char *name;
            u32 style = od_style(front_token,&offset,&name);
            if (style == OD_MOVE || style == OD_REVERSE || style == OD_HUNT || style == OD_SUPPLY || style == OD_UNLOAD)
                look = front_token;
        }
        orders[n].token = token; orders[n].look = look;
        orders[n].params = (const u8 *)*(const u32 *)(se+0x18);
        orders[n].options1 = front && look == front_token ? front[OD_GROUP_OPTIONS+1] : -1;
        orders[n].current = 1; orders[n].has_place = 0; orders[n++].alpha = alpha*OD_ALPHA_CURRENT/255;
    }
    for (u32 i = 1; i < count && i <= OD_MAX_QUEUED; i++) {
        const u8 *g = sim_module(1,0x88,group[i],OD_VT_GROUP);
        if (!mapped_ptr(g,OD_GROUP_OPTIONS+2)) { od_log_once(OD_DIAG_QUEUE_MISSING,"dui: orders: a queued order's group was not found\n"); continue; }
        od_log_once(OD_DIAG_QUEUE,"dui: orders: drawing queued (Shift) orders\n");
        orders[n].token = orders[n].look = od_group_token(g);
        orders[n].params = (const u8 *)*(const u32 *)(g+0x90);
        orders[n].options1 = g[OD_GROUP_OPTIONS+1];
        if (!od_group_slot(g,id,orders[n].place) || !od_on_map(orders[n].place)) memcpy(orders[n].place,g+0xBC,12);
        orders[n].has_place = los_finite(orders[n].place[0]) && los_finite(orders[n].place[1]) && od_on_map(orders[n].place);
        orders[n].current = 0; orders[n++].alpha = alpha*OD_ALPHA_QUEUED/255;
    }
    int marked = 0;
    for (u32 i = 0; i < n; i++) {
        u32 cap = i+1 < n ? od_end_marker(orders[i+1].token,orders[i+1].params) : 0, offset;
        const char *name;
        /* a second landing in the same place: one circle */
        if (i && od_style(orders[i].token,&offset,&name) == OD_ALTITUDE && od_style(orders[i-1].token,&offset,&name) == OD_ALTITUDE) marked = 1;
        marked = od_leg(f,id,&orders[i],end,&start,position[2],team,cap,cap ? orders[i+1].alpha : 0,marked);
    }
}

static void od_track_unit(const u8 *unit, u32 picked, u32 tick, const u8 *player)
{
    if (!mapped_ptr(unit,0x24)) return;
    u32 id = *(const u32 *)(unit+0x20);
    for (u32 i = 0; i < g_od_tracked; i++)
        if (g_od_track[i].id == id) {
            g_od_track[i].seen = tick; g_od_track[i].picked |= picked; g_od_track[i].unit = unit;
            if (picked) g_od_track[i].chosen = tick;
            return;
        }
    if (g_od_tracked == OD_MAX_UNITS || !player || od_owner(id) != player) return;
    if (picked) od_log_once(OD_DIAG_OWN,"dui: orders: own unit selected\n");
    od_track *t = &g_od_track[g_od_tracked++];
    t->glide.id = 0xFFFFFFFFu;
    t->id = id; t->seen = tick; t->picked = picked; t->unit = unit;
    t->chosen = picked ? tick : tick-(OD_HOLD_MS+OD_FADE_MS);
}

/* always=1: every own unit joins the tracked ones, as if it had just been selected; turning the setting off then fades
 * them like a deselection. Goes by the TCompanyUnitModules (ar_scan): each unit of a stack has one, the stack itself,
 * which holds the same orders, has none. */
static void od_scan(u32 tick, const u8 *player)
{
    module_span spans[2];
    if (!module_spans(module_collection(0,OD_KEY_COMPANY_UNIT),spans)) return;
    for (u32 s = 0; s < 2; s++)
        for (u32 k = 0; k < spans[s].n && k < 65536; k++) {
            const u8 *company = module_slot(&spans[s],k);
            if (!mapped_ptr(company,0x14) || *(const u32 *)company != OD_VT_COMPANY_UNIT ||
                *(const u32 *)(company+0x10) == 0xFFFFFFFFu) continue;
            od_track_unit(od_object(*(const u32 *)(company+8)),0,tick,player);
        }
    if (g_od_tracked) od_log_once(OD_DIAG_ALWAYS,"dui: orders: showing every own unit's orders (always=1)\n");
}

#include "modules/artillery/artillery.h"
#include "incoming.h"

static void od_copy_frame(od_frame *to, const od_frame *from)
{
    to->h = from->h;
    memcpy(to->strip,from->strip,from->h.strips*sizeof from->strip[0]);
    memcpy(to->p,from->p,from->h.next*sizeof from->p[0]);
    memcpy(to->text,from->text,from->h.texts*sizeof from->text[0]);
    memcpy(to->follow,from->follow,from->h.follows*sizeof from->follow[0]);
}

static void od_publish(u32 tick)
{
    od_frame *f = &g_od_work;
    f->h.tick = tick;
    f->h.sequence = ++g_od_sequence;
    if (!__sync_bool_compare_and_swap(&g_od_exchange,0,1)) return;   /* the renderer is copying: next refresh */
    od_copy_frame(&g_od_published,f);
    __sync_lock_release(&g_od_exchange);
}

/* What the producer found this round. The guarded steps below hand it on through memory: a block that faults is
 * left from the middle, so it cannot assign locals the code after it reads (fault_guard.h). */
static struct { const u8 *world, *player; u32 team; } g_od_round;

/* Forgets everything that belongs to one match. The next can have its world at the same address, so an absent player
 * and a sim clock that went back mean a new one as well. */
static int g_od_clock;
static void od_match_over(void) { g_od_world = g_ar_world = 0; g_od_tracked = 0; g_od_clock = 0; in_forget(); }

/* The match's world, the local player and team; forgets tracked ids when the match or the distance scale changed.
 * Leaves g_od_round.player 0 when there is nothing to show. */
static void od_round_begin(void)
{
    const u8 *world = (const u8 *)*g_los_terrain_manager;
    float units = los_units_per_metre();
    const u8 *player = mapped_ptr(world,0x68) ? (const u8 *)*(const u32 *)(world+0x64) : 0;
    if (!mapped_ptr(player,0x60) || !(units > 0)) return;
    int clock = ar_ticks();
    if (clock >= 0) {
        if (clock < g_od_clock) od_match_over();
        g_od_clock = clock;
    }
    if (world != g_od_world || units != g_od_units) {
        /* A new match (or distance scale): heights and tracked ids belong to the old one. */
        memset(g_od_heights,0,sizeof g_od_heights);
        g_od_world = world; g_od_units = units; g_od_tracked = 0;
    }
    od_map_read(world,GetTickCount());
    g_od_round.world = world;
    g_od_round.team = *(const u32 *)(player+0x5C);
    g_od_round.player = player;
}

/* Of 255, this long after a unit was last seen. */
static u32 od_fade(u32 age)
{ return age <= OD_HOLD_MS ? 255 : age >= OD_HOLD_MS+OD_FADE_MS ? 0 : 255-(age-OD_HOLD_MS)*255/OD_FADE_MS; }

/* Emits the orders of the tracked units that are selected (picked 1) or are not (0). */
static void od_emit_units(od_frame *f, u32 picked, u32 tick, u32 team)
{
    for (u32 i = 0; i < g_od_tracked; i++) {
        od_track *t = &g_od_track[i];
        if (t->picked != picked) continue;
        u32 alpha = od_fade(tick-t->seen);
        if (g_orders_always) {   /* a deselected unit fades to the set strength, not away */
            u32 rest = 255*g_orders_always_opacity/100, own = od_fade(tick-t->chosen);
            if (own < rest) own = rest;
            if (own < alpha) alpha = own;
        }
        if (!in_waiting(t->id)) od_unit(f,t,alpha,team);
    }
}

/* The selected units join the tracked ones (with always=1 all own units do); every tracked unit's orders are emitted. */
static void od_orders(void *cursor, od_frame *f, u32 tick)
{
    const u8 *player = g_od_round.player;
    u32 team = g_od_round.team;
    for (u32 i = 0; i < g_od_tracked; i++) { g_od_track[i].unit = 0; g_od_track[i].picked = 0; }
    const u8 *selected = (const u8 *)*(const u32 *)((const u8 *)cursor+0x3C);
    if (mapped_ptr(selected,0x34)) {
        const u32 *list = (const u32 *)*(const u32 *)(selected+0x2C);
        u32 count = *(const u32 *)(selected+0x30);
        if (count <= 4096 && mapped_ptr(list,count*4))
            for (u32 i = 0; i < count; i++) od_track_unit((const u8 *)list[i],1,tick,player);
    }
    if (g_orders_always && tick-g_od_scanned >= OD_SCAN_MS) { g_od_scanned = tick; od_scan(tick,player); }
    if (g_orders_incoming && g_in_ok) in_scan(player,tick); else g_in_n = 0;
    for (u32 i = 0; i < g_od_tracked;) {
        od_track *t = &g_od_track[i];
        u32 age = tick-t->seen;
        if (!t->unit) t->unit = od_object(t->id);
        if (age >= OD_HOLD_MS+OD_FADE_MS || !t->unit || od_owner(t->id) != player) {   /* or given away */
            *t = g_od_track[--g_od_tracked]; continue; }
        i++;
    }
    od_emit_units(f,1,tick,team);
    in_draw(f,player);
    g_od_unpicked = 1;
    od_emit_units(f,0,tick,team);
}

/* IA thread, inside the LoS cursor hooks: rebuild the order lines of the tracked units. Orders and artillery are
 * guarded apart (a faulting one is skipped, or switched off, without the other), and publishing is not guarded:
 * it only copies our own buffers under the exchange flag. */
/* Whether anything the last refresh drew has moved since. Lines follow a step at once then: taken up only at the next refresh,
 * steps of 66 ms came after 33 one time and 99 the other. */
static int g_od_stepped;
static void od_steps(long long now)
{
    float at[3];
    for (u32 i = 0; i < g_od_tracked; i++) {
        od_track *t = &g_od_track[i];
        if (t->glide.id != t->id) continue;
        const u8 *unit = od_object(t->id);
        if (unit && od_unit_position(unit,t->id,at)) g_od_stepped |= glider_step(&t->glide,t->id,at,g_od_units,now);
    }
    for (u32 i = 0; i < OD_MAX_AIMS; i++) {
        if (!g_od_aim[i].refresh || g_od_aim[i].refresh != g_od_refresh) continue;
        u32 id = g_od_aim[i].glide.id;
        const u8 *unit = od_object(id);
        if (unit && od_unit_position(unit,id,at)) g_od_stepped |= glider_step(&g_od_aim[i].glide,id,at,g_od_units,now);
    }
}
static int od_due(u32 tick)
{
    static long long probed;
    long long now;
    QueryPerformanceCounter(&now);
    if (los_elapsed_us(probed,now) >= OD_PROBE_US) {
        probed = now;
        WG_GUARD(g_orders ? WF_ORDERS : WF_ARTILLERY) { od_steps(now); }
    }
    if (tick-g_od_last < OD_PERIOD_MS && !(g_od_stepped && los_elapsed_us(g_od_now,now) >= OD_STEP_US)) return 0;
    g_od_last = tick; g_od_now = now; g_od_stepped = 0;
    if (!++g_od_refresh) g_od_refresh = 2;
    return 1;
}

static void (*g_od_also)(void);   /* selection_sim.h's share of this thread; guards itself */
static void od_update(void *cursor)
{
    if (g_od_also) g_od_also();
    if (!g_orders && !g_artillery) return;
    u32 tick = GetTickCount();
    if (!od_due(tick)) return;
    od_log_once(OD_DIAG_PRODUCER,"dui: orders: producer reached\n");
    od_frame *f = &g_od_work;
    f->h.strips = f->h.next = f->h.texts = f->h.orders = f->h.follows = 0;
    view_lens_get(&g_od_lens,tick);
    g_od_queries = 0;   /* one budget per refresh, shared by both producers */
    g_od_round.player = 0;
    WG_GUARD(g_orders ? WF_ORDERS : WF_ARTILLERY) { od_round_begin(); }
    if (!g_od_round.player) { od_match_over(); od_publish(tick); return; }
    g_od_markers_due = g_artillery != 0;
    if (g_orders) { WG_GUARD(WF_ORDERS) { od_orders(cursor,f,tick); } }
    else g_od_tracked = 0;
    g_od_unpicked = g_od_markers_due = 0;   /* here, for od_orders may be left from the middle */
    f->h.orders = f->h.strips;
    if (g_artillery) {
        WG_GUARD(WF_ARTILLERY) { ar_update(f,g_od_round.world,g_od_round.player,g_od_round.team,tick); }
    }
    od_publish(tick);
}

/* Render thread: the eye od_render took for this frame's quads; g_od_pull 0 draws without the pull. */
static float g_od_eye[3];
static int g_od_pull;

static float od_pull(const float *v)
{
    float d[3] = {g_od_eye[0]-v[0],g_od_eye[1]-v[1],g_od_eye[2]-v[2]};
    float far = wg_sqrt(d[0]*d[0]+d[1]*d[1]+d[2]*d[2]), from = g_od_units*OD_PULL_FAR_M;
    return !(from > 0) || !(far > from) ? OD_PULL : far > 2*from ? 2*OD_PULL : OD_PULL*far/from;
}

static view_lens g_od_render_lens;   /* as g_od_lens, for the frame being drawn */
static long long g_od_render_now;
static los_ribbon_row g_od_row[OD_MAX_SAMPLES+1];      /* the strip being drawn, and its points' states */
static u32 g_od_row_state[OD_MAX_SAMPLES+1];

/* Where follower n (number + 1) is in this frame; off: how far that is from where the strips were laid out. */
static int od_followed(const od_frame *f, u32 n, float *at, float *off)
{
    off[0] = off[1] = 0;
    if (!n || n > f->h.follows) return 0;
    glide_at(&f->follow[n-1].way,g_od_render_now,at);
    for (u32 k = 0; k < 2; k++) off[k] = at[k]-f->follow[n-1].base[k];
    return 1;
}

/* A line's first leg between where its ends are now: its places keep their distances from the far end, those the unit has
 * passed go. Returns the row the line begins with. */
static u32 od_relay(const od_strip *s, const float *from, const float *to)
{
    los_ribbon_row *r = g_od_row;
    u32 far = s->lead-1, k = 1;
    float bx = r[far].at[0], by = r[far].at[1], px = r[0].at[0]+from[0], py = r[0].at[1]+from[1];
    float ex = bx+to[0], ey = by+to[1], dx = px-ex, dy = py-ey, l = od_length(dx,dy), behind = od_length(r[0].at[0]-bx,r[0].at[1]-by);
    if (!(l > g_od_units*.01f)) { r[far].at[0] = ex; r[far].at[1] = ey; return far; }
    dx /= l; dy /= l;
    for (; k < far; k++) {
        float off = od_length(r[k].at[0]-bx,r[k].at[1]-by);
        if (off < l-g_od_units*.5f) break;
        behind = off;
    }
    for (u32 i = k; i <= far; i++) {
        float off = od_length(r[i].at[0]-bx,r[i].at[1]-by);
        if (i == k) {        /* the unit's own place, on the ground between the ones around it */
            float t = behind > off ? (l-off)/(behind-off) : 1;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            r[k-1].at[2] = r[k].at[2]+(r[k-1].at[2]-r[k].at[2])*t;
        }
        r[i].at[0] = ex+dx*off; r[i].at[1] = ey+dy*off;
        if (i < far || s->lead == s->pairs) { r[i].across[0] = -dy; r[i].across[1] = dx; }
    }
    r[k-1].at[0] = px; r[k-1].at[1] = py; r[k-1].across[0] = -dy; r[k-1].across[1] = dx; r[k-1].colour = r[0].colour;
    return k-1;
}

/* Rows first .. n-1 of a flying unit's line: from the height it is at down to the ground, which the curve meets level. There it
 * passes over small dips instead of following each, never under the ground. */
static void od_fly(u32 first, u32 n, float height)
{
    static float over[OD_MAX_SAMPLES+1];      /* the highest of a row and the two beside it */
    los_ribbon_row *r = g_od_row;
    float above = height-r[first].at[2], total = 0, reach, along = 0, ground = r[n-1].at[2];
    if (!(above > g_od_units)) return;
    for (u32 i = first; i < n; i++) {
        over[i] = r[i].at[2];
        if (i > first && r[i-1].at[2] > over[i]) over[i] = r[i-1].at[2];
        if (i+1 < n && r[i+1].at[2] > over[i]) over[i] = r[i+1].at[2];
    }
    for (u32 i = first+1; i+1 < n; i++) r[i].at[2] = (over[i-1]+over[i]+over[i+1])/3;
    for (u32 i = first; i+1 < n; i++) total += od_length(r[i+1].at[0]-r[i].at[0],r[i+1].at[1]-r[i].at[1]);
    reach = above*OD_FLY_SLOPE < total ? above*OD_FLY_SLOPE : total;
    if (!(reach > 0)) return;
    for (u32 i = first; i+1 < n; i++) {
        float l = od_length(r[i+1].at[0]-r[i].at[0],r[i+1].at[1]-r[i].at[1]);
        if (along+l >= reach && l > 0) { ground = r[i].at[2]+(r[i+1].at[2]-r[i].at[2])*(reach-along)/l; break; }
        along += l;
    }
    along = 0;
    for (u32 i = first; i < n && along < reach; i++) {
        float left = 1-along/reach, z = ground+(height-ground)*left*left;
        if (i+1 < n) along += od_length(r[i+1].at[0]-r[i].at[0],r[i+1].at[1]-r[i].at[1]);
        if (z > r[i].at[2]) r[i].at[2] = z;
    }
}

static int od_row_drawn(u32 i)   /* the stretch from row i to the next */
{ return !(g_od_row_state[i] & OD_POINT_GAP) && (g_od_row_state[i] & 0xFF) == 1 && (g_od_row_state[i+1] & 0xFF) == 1; }

static int od_draw_strip(const od_frame *f, const od_strip *s)
{
    u32 n = s->pairs, first = 0;
    los_ribbon_row *r = g_od_row;
    if (n < 2 || n > sizeof g_od_row/sizeof g_od_row[0]) return 1;
    for (u32 i = 0; i < n; i++) {
        const los_overlay_point *p = &f->p[s->start+i*2];
        u32 st = p[0].state;
        g_od_row_state[i] = (st & ~0xFFu) | ((st & 0xFF) == 1 && (p[1].state & 0xFF) == 1);
        los_ribbon_pair(&r[i],p,st & OD_POINT_ALPHA ? ((st >> 8) & 0xFF) << 24 | (s->colour & 0xFFFFFF) : s->colour,0);
    }
    for (u32 i = 0; i < n; i++) if (!(r[i].half > 0)) {      /* an arrowhead's point */
        const los_ribbon_row *beside = &r[i ? i-1 : 1];
        r[i].across[0] = beside->across[0]; r[i].across[1] = beside->across[1];
    }
    float from[3], to[3], start[2], end[2];
    int moving = od_followed(f,s->from,from,start);
    moving |= od_followed(f,s->to,to,end);
    if (moving && !s->lead) for (u32 i = 0; i < n; i++) { r[i].at[0] += end[0]; r[i].at[1] += end[1]; }
    if (moving && s->lead > 1 && s->lead <= n) first = od_relay(s,start,end);
    if (moving && s->air) od_fly(first,n,from[2]);
    for (u32 i = first; i < n; i++) {
        const float *at = r[i].at;
        if (s->half > 0) {
            float need = view_pixel(&g_od_render_lens,at[0],at[1],at[2])*s->px;
            r[i].half = !(need > s->half) ? s->half : need > s->half*OD_MAX_ZOOM ? s->half*OD_MAX_ZOOM : need;
        }
        if (g_od_pull) r[i].pull = od_pull((const float [3]){at[0],at[1],at[2]+26});
    }
    for (u32 i = first, j; i+1 < n; i = j > i ? j : i+1) {
        for (j = i; j+1 < n && od_row_drawn(j); j++) {}
        /* A dash's ends are soft as well. */
        u32 caps = (i > first ? LOS_RIBBON_START : s->caps & LOS_RIBBON_START) | (j+1 < n ? LOS_RIBBON_END : s->caps & LOS_RIBBON_END);
        if (j > i && !los_ribbon(&r[i],j-i+1,caps)) return 0;
    }
    return 1;
}

/* Render thread, in the LoS render task: draw the newest published lines, queued legs under current ones. */
static void od_render(void *batch)
{
    g_los_text = 0;     /* a fault may have left it on */
    if ((!g_orders && !g_artillery) || !los_render_enter()) return;
    od_frame *f = &g_od_render;
    /* A busy exchange keeps this thread's previous copy, as los_render_overlay. */
    if (__sync_bool_compare_and_swap(&g_od_exchange,0,1)) {
        if (f->h.sequence != g_od_published.h.sequence) od_copy_frame(f,&g_od_published);
        __sync_lock_release(&g_od_exchange);
    }
    if ((f->h.strips || f->h.texts) && GetTickCount()-f->h.tick <= OD_EXPIRY_MS) {
        od_log_once(OD_DIAG_RENDER,"dui: orders: render received order lines\n");
        g_od_pull = view_eye(g_od_eye,GetTickCount());
        od_log_once(g_od_pull ? OD_DIAG_PULL : OD_DIAG_NO_PULL,g_od_pull ?
            "dui: orders: lines pulled toward the camera eye\n" :
            "dui: orders: no camera eye yet, lines drawn without the pull\n");
        /* Orders' ribbons and artillery's rings and captions are guarded apart, rings under the ribbons; the busy flag is released below either way.
         * The count lives in memory: a block that faults is left from the middle. */
        static u32 quads;
        quads = 0;
        view_lens_get(&g_od_render_lens,GetTickCount());
        QueryPerformanceCounter(&g_od_render_now);
        if (g_artillery) {
            WG_GUARD(WF_ARTILLERY) {
                los_ribbon_begin(batch,g_od_units);
                for (u32 i = f->h.strips; i-- > f->h.orders;) if (!od_draw_strip(f,&f->strip[i])) break;
                los_soft_flush();
            }
        }
        if (g_orders) {
            WG_GUARD(WF_ORDERS) {
                los_ribbon_begin(batch,g_od_units);
                for (u32 i = f->h.orders; i-- > 0;) if (!od_draw_strip(f,&f->strip[i])) break;
                los_soft_flush();
            }
        }
        if (g_artillery) {
            WG_GUARD(WF_ARTILLERY) {
                for (u32 i = 0; i < f->h.texts; i++) {
                    static od_text text;
                    float at[3], off[2];
                    text = f->text[i];
                    if (od_followed(f,text.to,at,off))
                        for (u32 k = 0; k < 4; k++) { text.c[k].position[0] += off[0]; text.c[k].position[1] += off[1]; if (k < 2) text.fit.at[k] += off[k]; }
                    if (!ar_draw_text(batch,&text,&quads)) { quads = 0; break; }
                }
            }
        }
        if (quads) { WG_GUARD(g_orders ? WF_ORDERS : WF_ARTILLERY) { los_overlay_flush(batch,quads); } }
    }
    __sync_lock_release(&g_los_overlay_render_busy);
}

/* Called from install_los once its hooks and render task are in: the orders reuse both. */
static void install_orders(void)
{
    /* Camera chain for the ribbons' pull toward the eye (camera.h): HUD getter, Space descriptor, camera
     * layouts and the world-to-clip matrix at camera +10. Without them lines keep the fixed lift only. */
    static const wg_fingerprint camera[] = {
        {0xBB7F70,0x30,0x8EA9FF17u}, {0x19873E8,0x2C,0x80C2781Au}, {0x19444EC,0x40,0xA5958296u},
        {0x195A6F0,0x40,0x4B20B20Eu}, {0x5A4030,0x185,0x03BE612Bu}
    };
    g_view_camera_ok = images_match(camera,sizeof camera/sizeof camera[0]);
    if (!g_view_camera_ok) log_s("dui: orders: camera layout fingerprint mismatch, lines not pulled toward the eye\n");
    if (!g_orders && !g_artillery) { if (!WG_FEATURE_OFF(WF_ORDERS) && !WG_FEATURE_OFF(WF_ARTILLERY)) log_s("dui: orders and artillery markers off in dui.ini\n"); return; }
    if (!g_los_overlay) { g_orders = g_artillery = 0; log_s("dui: orders off (they need the LoS hooks: [los] enabled=1)\n"); return; }
    static const wg_fingerprint guards[] = {
        /* Token singleton constructor: names and field offsets. */
        {0xB66DF7,0x2A9,0x6DDC817Cu},
        /* State engine setter: token +10, revision +14, parameters +18. */
        {0xB71550,0x16,0xC96CBD05u},
        /* Queue append: group key +88 in bank 1, groupable +1C/+20, two-span lookup. */
        {0xB36D10,0x1A0,0x7551769Bu},
        /* Land route consumer: waypoint data +25C, index +264, 0x34 stride. */
        {0xB129C0,0x40,0xC08FBE57u},
        /* Object id resolution and the bank count loop. */
        {0xB006D0,0x27,0xAC4424CFu}, {0xAF868D,0x38,0xE856169Cu},
        /* LinkTeam module: constructor and owner resolution. */
        {0xAE0CBB,0x21,0xD4602CF0u}, {0xAEA1A0,0x22,0xB4117DB2u},
        /* TMoveOrderParameters copy and default constructors. */
        {0xCFA509,0x26,0x40306C80u}, {0xCFA775,0x28,0x1AC635C6u}
    };
    if (!images_match(guards,sizeof guards/sizeof guards[0])) {
        log_s("dui: orders disabled (order/route layout fingerprint mismatch)\n");
        g_orders = g_artillery = 0; return;
    }
    if (g_artillery && !images_match(g_ar_guards,sizeof g_ar_guards/sizeof g_ar_guards[0])) {
        log_s("dui: artillery markers disabled (ammunition/projectile layout fingerprint mismatch)\n");
        g_artillery = 0;
    }
    g_in_ok = images_match(g_in_guards,sizeof g_in_guards/sizeof g_in_guards[0]);
    if (!g_in_ok) log_s("dui: orders: bought units' way in is off (purchase layout fingerprint mismatch)\n");
    if (g_artillery) log_s("dui: artillery: own and allied stacks' salvo markers on\n");
    if (!g_orders) return;
    log_s(g_orders_always ? "dui: orders: own units' current and queued orders always shown\n" :
                            "dui: orders: own units' current and queued orders shown while selected\n");
}

#endif
