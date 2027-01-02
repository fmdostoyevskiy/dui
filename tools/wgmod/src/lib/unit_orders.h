/* What a unit is told to do, read from the simulation: objects by id, the current order, the Shift queue, a target's
 * position. For the thread that owns the simulation's objects (battlefield.h), inside a module's guard. Only for the
 * player's own side: all of this is lockstep state that every client holds, so what an enemy is ordered to do must not
 * be shown. The layouts are described in modules/orders/orders.h and tools/re/order-display-notes.md. An installer
 * that reads any of it asks unit_orders_match first. */
#ifndef WGMOD_UNIT_ORDERS_H
#define WGMOD_UNIT_ORDERS_H

#include "lib/sim_modules.h"
#include "lib/world.h"

#define OD_NO_UNIT 0xFFFFFFFFu

/* A group's +D0 is its order's options (TOrderDescription-like block, ctor 0xB38390, serialised byte by byte by
 * 0xB3F470). The game's click feedback (0xD01130, Move case) picks FXFeedbackFastMove when byte +1 is 0 and
 * FXFeedbackMove otherwise, so byte +1 nonzero is a plain move. TMoveOrderParameters +14 (road policy, enum at
 * 0x1D85038: MustUseRoad 0, CannotUseRoad 1, MayUseRoad 2) does not tell them apart: a stack member's FollowFormation
 * had 2 under a Move and 1 under a Reverse (2026-12-13 test). */
#define OD_GROUP_OPTIONS  0xD0

#define OD_VT_STATE_ENGINE 0x019A26B4u
#define OD_VT_GROUPABLE    0x0199B350u
#define OD_VT_GROUP        0x0199B3F8u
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

static const char *const g_od_style_names[OD_STYLES] = {"none","move","quick move","reverse","hunt","attack","unload",
                                                       "load","altitude","evacuate","supply","other (gray)"};

/* The order queue a unit's Shift orders go to. The 2026-12-12 test found no groupable module on a selected unit (its
 * slot empty in a collection that has one): a unit follows its stack's orders (its state engine runs FollowFormation),
 * so the queue is looked for on the stack too, the company id at TCompanyUnitModule +10 (artillery.h). */
#define OD_VT_COMPANY_UNIT  0x019B2350u
#define OD_KEY_COMPANY_UNIT 0x148
/* stack: the company's id when the queue is, or would be, its; OD_NO_UNIT when it is the unit's own or there is none. */
static const u8 *od_queue_find(u32 id, u32 *stack)
{
    const u8 *queue = sim_module(0,0x80,id,OD_VT_GROUPABLE);
    *stack = OD_NO_UNIT;
    if (queue) return queue;
    const u8 *company = sim_module(0,OD_KEY_COMPANY_UNIT,id,OD_VT_COMPANY_UNIT);
    if (mapped_ptr(company,0x14)) *stack = *(const u32 *)(company+0x10);
    return *stack != OD_NO_UNIT ? sim_module(0,0x80,*stack,OD_VT_GROUPABLE) : 0;
}

static int unit_orders_match(void)
{
    static const wg_fingerprint guards[] = {
        /* Token singleton constructor: names and field offsets. */
        {0xB66DF7,0x2A9,0x6DDC817Cu},
        /* State engine setter: token +10, revision +14, parameters +18. */
        {0xB71550,0x16,0xC96CBD05u},
        /* Queue append: group key +88 in bank 1, groupable +1C/+20, two-span lookup. */
        {0xB36D10,0x1A0,0x7551769Bu},
        /* Object id resolution and the bank count loop. */
        {0xB006D0,0x27,0xAC4424CFu}, {0xAF868D,0x38,0xE856169Cu},
        /* LinkTeam module: constructor and owner resolution. */
        {0xAE0CBB,0x21,0xD4602CF0u}, {0xAEA1A0,0x22,0xB4117DB2u},
        /* TMoveOrderParameters copy and default constructors. */
        {0xCFA509,0x26,0x40306C80u}, {0xCFA775,0x28,0x1AC635C6u}
    };
    return images_match(guards,sizeof guards/sizeof guards[0]);
}

#endif
