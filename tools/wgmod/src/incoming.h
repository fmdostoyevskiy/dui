/* Bought units on their way to the map ([orders] incoming): from the moment a purchase is placed until its units appear,
 * a dashed arrow from the place they will enter at to where they were sent, in the player's side's colour (blue or red,
 * as the rail's score). Part of the order display (orders.h): same thread, same published frame, own units only.
 *
 * RE (tools/re/order-display-notes.md, "Bought units"): the ghost standing at the destination is a unit with a
 * TGhostManager module (key +7C, vtable 19B3F18), whose +3C is its TProductionRenfort (19AD28C) until that is delivered
 * (0xC6F8F0 sets and clears it). The production: +38 its order, whose +8 is the buying player's team object; +3C the
 * stack that will come; +48 where it was sent; +A4 where it enters. The game picks the entry at once, when the unit is
 * bought (0xBD6480 -> 0xBD7EB0), so it is only read here.
 *
 * The route: the game asks its path finder when a unit sets off, so before that there is none to read. in_plan() puts the
 * same question for the unit that will drive, with the values 0xB81260 takes from it: the kind of ground it moves on, its
 * movement descriptor's numbers, roads allowed for a fast move only. The finder (0xB48700 on [world+2C], an object without
 * fields) answers in the caller's memory: what it has visited, its queue and the route are on its stack and in the result,
 * and the road and terrain graphs are only read (tools/re/order-display-notes.md). It is asked on the thread the sim's own units
 * ask it on, once per purchase and again when its destination moves. Without an answer the arrow is straight.
 *
 * A client makes ghosts for its own side only (0xB7FF70), so nothing of the enemy's purchases is here to be read. */
#define IN_KEY_GHOST     0x7C
#define IN_VT_GHOST      0x019B3F18u
#define IN_VT_PRODUCTION 0x019AD28Cu
#define IN_MAX           64
#define IN_SCAN_MS       250
#define IN_BLUE          (GP_PLAYER_SELF_LIGHT >> 8)
#define IN_RED           (GP_LINE_3 >> 8)

/* mover: the unit that will drive there, or ~0. */
static struct { u32 ghost, production, stack[3], mover; } g_in[IN_MAX];
/* The planned routes, by purchase. to, fast: what each was planned for. */
#define IN_POINTS  (OD_MAX_PATH-2)
typedef struct { u32 production, fast, n; float to[2], p[IN_POINTS][2]; } in_route;
static in_route g_in_route[IN_MAX];
static u32 g_in_planned;     /* one plan per refresh */
static u32 g_in_n, g_in_last;
static int g_in_ok;   /* the purchase code is the one the layouts come from (install_orders) */
static volatile int g_in_side = -1;   /* the local player's side as the rail shows it: 0 blue, 1 red, -1 unknown */

/* A ghost's production if it is player's, else 0. */
static const u8 *in_production(const u8 *ghost, const u8 *player)
{
    if (!mapped_ptr(ghost,0x54) || *(const u32 *)ghost != IN_VT_GHOST) return 0;
    const u8 *p = (const u8 *)*(const u32 *)(ghost+0x3C);
    if (!mapped_ptr(p,0xB4) || *(const u32 *)p != IN_VT_PRODUCTION) return 0;
    const u8 *order = (const u8 *)*(const u32 *)(p+0x38);
    return mapped_ptr(order,0x10) && (const u8 *)*(const u32 *)(order+8) == player ? p : 0;
}

/* A unit of stack `stack` that has a movement handler, or the stack's own id if that has one; ~0 for none. */
static u32 in_member(u32 stack)
{
    module_span spans[2];
    if (stack == ~0u) return ~0u;
    const u8 *own = module_of(0,0xA8,stack);
    if (mapped_ptr(own,12) && *(const u32 *)(own+8) == stack) return stack;
    if (!module_spans(module_collection(0,OD_KEY_COMPANY_UNIT),spans)) return ~0u;
    for (u32 s = 0; s < 2; s++)
        for (u32 k = 0; k < spans[s].n && k < 65536; k++) {
            const u8 *c = module_slot(&spans[s],k);
            if (mapped_ptr(c,0x14) && *(const u32 *)c == OD_VT_COMPANY_UNIT && *(const u32 *)(c+0x10) == stack) return *(const u32 *)(c+8);
        }
    return ~0u;
}

/* The ghosts to follow, one per purchase (each of its units has one). */
static void in_scan(const u8 *player, u32 tick)
{
    module_span spans[2];
    if (g_in_last && tick-g_in_last < IN_SCAN_MS) return;
    g_in_last = tick | 1; g_in_n = 0;
    if (!module_spans(module_collection(0,IN_KEY_GHOST),spans)) return;
    for (u32 s = 0; s < 2; s++) {
        if (spans[s].n > 65536 || !mapped_ptr((const void *)spans[s].p,spans[s].n*4)) continue;
        const u32 *list = (const u32 *)spans[s].p;
        for (u32 i = 0; i < spans[s].n && g_in_n < IN_MAX; i++) {
            const u8 *ghost = (const u8 *)list[i], *p = ghost ? in_production(ghost,player) : 0;
            u32 k = 0;
            if (!p) continue;
            while (k < g_in_n && g_in[k].production != (u32)p) k++;
            if (k < g_in_n) continue;
            g_in[g_in_n].ghost = *(const u32 *)(ghost+8);
            memcpy(g_in[g_in_n].stack,p+0x3C,12);
            /* As 0xBD7EB0: the order goes to the last of the three that is there, the transport if there is one. */
            u32 mover = g_in[g_in_n].stack[2] != ~0u ? g_in[g_in_n].stack[2] : g_in[g_in_n].stack[1] != ~0u ? g_in[g_in_n].stack[1] : g_in[g_in_n].stack[0];
            g_in[g_in_n].mover = in_member(mover);
            g_in[g_in_n++].production = (u32)p;
        }
    }
    for (u32 i = 0; i < IN_MAX; i++) {   /* routes of purchases that are over */
        u32 k = 0;
        while (k < g_in_n && g_in[k].production != g_in_route[i].production) k++;
        if (k == g_in_n) g_in_route[i].production = 0;
    }
}

/* Whether unit id belongs to a stack that has not come yet: its own orders are not drawn, they start off the map. */
static int in_waiting(u32 id)
{
    if (!g_in_n) return 0;
    const u8 *company = sim_module(0,OD_KEY_COMPANY_UNIT,id,OD_VT_COMPANY_UNIT);
    u32 stack = mapped_ptr(company,0x14) ? *(const u32 *)(company+0x10) : 0xFFFFFFFFu;
    for (u32 i = 0; i < g_in_n; i++) 
        for (u32 k = 0; k < 3; k++) if (g_in[i].stack[k] != 0xFFFFFFFFu && (g_in[i].stack[k] == id || g_in[i].stack[k] == stack)) return 1;
    return 0;
}

/* ---- the route ---- */

/* The path finder's question (0xB44380 fills it): two points with their ground flags, then what is moving. */
typedef struct { float x, y; u8 ground, road; unsigned short node; } in_place;
typedef struct {
    in_place from, to;
    u32 graph, at[2];          /* +18: worked out by the finder in its own copy */
    float weight, radius;      /* +24, +28 */
    u32 roads, kind;           /* +2C: 1 across country, 2 roads as well; +30: 0..4 */
    u8 direct, pad0[3];
    u32 mask;                  /* +38 */
    u8 amphibious, pad1[3];
} in_question;
/* Its answer (constructor 0xB42950, destructor 0xB42C90): segments of 0x20 bytes, each from +0 to +C. */
typedef struct { float length; u32 inside[33], capacity, spare; const u8 *segment; u32 count; } in_answer;
_Static_assert(sizeof(in_question) == 0x40 && __builtin_offsetof(in_question,weight) == 0x24 &&
               __builtin_offsetof(in_question,mask) == 0x38, "path question layout");
#if !defined(__x86_64__)
_Static_assert(__builtin_offsetof(in_answer,capacity) == 0x88 && __builtin_offsetof(in_answer,segment) == 0x90 &&
               __builtin_offsetof(in_answer,count) == 0x94, "path answer layout");
#endif
typedef void *(THISCALL *fn_in_open)(void *);
typedef u8 (THISCALL *fn_in_find)(void *, const void *, void *);
typedef const u8 *(THISCALL *fn_in_part)(const void *, const u32 *);
static fn_in_open g_in_open = (fn_in_open)0xB42950, g_in_close = (fn_in_open)0xB42C90;
static fn_in_find g_in_find = (fn_in_find)0xB48700;
static fn_in_part g_in_part = (fn_in_part)0xAFC450;      /* a descriptor's part by its key */
static const float *g_in_radius = (const float *)0x2026270;
static u8 *const *g_in_part_keys = (u8 *const *)0x2026170;

/* What the finder needs to know of unit id, as 0xB81260 collects it. 0 when it does not drive or is not understood. */
static int in_vehicle(u32 id, in_question *q)
{
    const u8 *unit = od_object(id), *h = sim_module(0,0xA8,id,OD_VT_LAND_HANDLER);
    if (!mapped_ptr(unit,0x2C) || !mapped_ptr(h,0x10)) return 0;
    const u8 *movement = (const u8 *)*(const u32 *)(h+4), *d = (const u8 *)*(const u32 *)(unit+0x28);
    const u8 *keys = *g_in_part_keys;
    if (!mapped_ptr(movement,0x38) || !mapped_ptr(d,0xFC) || !mapped_ptr(keys,0x94)) return 0;
    /* 0xB9C000: the descriptor's movement type as one of the finder's kinds */
    static const u8 kind[10] = {0,2,3,3,3,3,0,1,1,4};
    u32 type = *(const u32 *)(d+0xF8), key = *(const u32 *)(keys+0x90);
    q->kind = type < 10 ? kind[type] : 0;
    q->weight = *(const float *)(movement+0x20);
    q->amphibious = movement[0x34];
    const u8 *list = (const u8 *)*(const u32 *)(d+0x2C);
    u32 n = *(const u32 *)(d+0x30), found = 0;
    if (!n || n > 256 || !mapped_ptr(list,n*8)) return 0;
    for (u32 i = 0; i < n; i++) found |= *(const u32 *)(list+i*8) == key;
    const u8 *part = found ? g_in_part(d,&key) : 0;
    if (!mapped_ptr(part,0x20)) return 0;
    q->mask = *(const u32 *)(part+0x1C);
    return los_finite(q->weight) && q->weight >= 0;
}

static void in_place_set(in_place *p, const float *at)
{ p->x = at[0]; p->y = at[1]; p->ground = 0xFF; p->road = 3; p->node = 0xFFFF; }   /* 0xB210C0 */

/* Asks for the way of unit id and keeps its corners in r; r->n stays 0 when there is no answer. */
static void in_plan(in_route *r, u32 id, const float *from, const float *to)
{
    static u32 logged;
    in_question q;
    memset(&q,0,sizeof q);
    if (!in_vehicle(id,&q)) return;
    in_place_set(&q.from,from); in_place_set(&q.to,to);
    q.radius = *g_in_radius; q.roads = r->fast ? 2 : 1;
    const u8 *world = (const u8 *)*g_los_terrain_manager;
    const u8 *graphs = mapped_ptr(world,0x30) ? (const u8 *)*(const u32 *)(world+0x28) : 0;
    void *finder = graphs ? (void *)*(const u32 *)(world+0x2C) : 0;
    if (!mapped_ptr(graphs,0x2C) || !mapped_ptr(finder,4) || !mapped_ptr((const void *)*(const u32 *)(graphs+0x18+q.kind*4),0x20) ||
        (q.kind == 1 && !mapped_ptr((const void *)*(const u32 *)(graphs+0x18+3*4),0x20))) return;   /* it may turn to kind 3 */
    static in_answer a;
    long long t0 = 0, t1 = 0;
    QueryPerformanceCounter(&t0);
    g_in_open(&a);
    if (g_in_find(finder,&q,&a) && a.count && a.count <= 4096 && mapped_ptr(a.segment,a.count*0x20)) {
        u32 k = 0;
        memcpy(g_od_way[k++],a.segment,8);
        for (u32 i = 0; i < a.count; i++, k++) {
            memcpy(g_od_way[k],a.segment+i*0x20+0xC,8);
            if (!los_finite(g_od_way[k][0]) || !los_finite(g_od_way[k][1])) { k = 0; break; }
        }
        k = od_thin(g_od_way,k,IN_POINTS);
        r->n = k > IN_POINTS ? 0 : k;
        memcpy(r->p,g_od_way,r->n*sizeof r->p[0]);
        if (r->n < 2 || !los_finite(r->p[0][0]) || !los_finite(r->p[0][1])) r->n = 0;
    }
    u32 count = a.count;
    g_in_close(&a);
    QueryPerformanceCounter(&t1);
    if (logged < 12) {
        logged++;
        sbuf b = SBUF(200);
        sb_s(&b,"dui: orders: route of a bought unit planned, id "); sb_x(&b,id); sb_s(&b,", kind "); sb_u(&b,q.kind);
        sb_s(&b,r->fast ? ", fast" : ", not fast"); sb_s(&b,", segments "); sb_u(&b,count); sb_s(&b,", points "); sb_u(&b,r->n);
        if (g_los_frequency > 0) { sb_s(&b,", ms "); sb_f(&b,(float)((double)(t1-t0)*1000/(double)g_los_frequency),2); }
        sb_log(&b);
    }
}

/* The route of purchase i, planned if it is new or goes elsewhere now; 0 while there is none. */
static const in_route *in_route_of(u32 i, const u8 *p, const float *from, const float *to)
{
    in_route *r = 0, *spare = 0;
    const u8 *order = (const u8 *)*(const u32 *)(p+0x38);
    u32 fast = mapped_ptr(order,0x98) && !order[0x94];   /* the order's options byte +1 (OD_GROUP_OPTIONS) */
    for (u32 k = 0; k < IN_MAX && !r; k++) {
        if (g_in_route[k].production == g_in[i].production) r = &g_in_route[k];
        else if (!spare && !g_in_route[k].production) spare = &g_in_route[k];
    }
    if (r && r->to[0] == to[0] && r->to[1] == to[1] && r->fast == fast) return r->n ? r : 0;
    if (!r) r = spare;
    if (!r || g_in_planned || g_in[i].mover == ~0u) return r && r->production && r->n ? r : 0;
    g_in_planned = 1;
    r->production = g_in[i].production; r->fast = fast; r->n = 0; r->to[0] = to[0]; r->to[1] = to[1];
    in_plan(r,g_in[i].mover,from,to);
    return r->n ? r : 0;
}

static void in_draw(od_frame *f, const u8 *player)
{
    static u32 logged, last;
    static const od_look look = {0,1,1,0,1,110,0,0,2};
    g_in_planned = 0;
    for (u32 i = 0; i < g_in_n; i++) {
        const u8 *p = in_production(sim_module(0,IN_KEY_GHOST,g_in[i].ghost,IN_VT_GHOST),player);
        if (!p) continue;
        float from[3], to[3];
        static float path[IN_POINTS+2][2];
        u32 n = 2;
        memcpy(from,p+0xA4,12); memcpy(to,p+0x48,12);
        if (!los_finite(from[0]) || !los_finite(from[1]) || !los_finite(to[0]) || !los_finite(to[1])) continue;
        if (!(od_length(to[0]-from[0],to[1]-from[1]) > g_od_units*OD_ARROW_LENGTH_M)) continue;
        path[0][0] = from[0]; path[0][1] = from[1]; path[1][0] = to[0]; path[1][1] = to[1];
        const in_route *r = in_route_of(i,p,from,to);
        if (r) {   /* from the entry, through the route's corners, to the very point */
            n = r->n+1;
            memcpy(path[1],r->p,r->n*sizeof r->p[0]);
            if (od_length(to[0]-path[n-1][0],to[1]-path[n-1][1]) > g_od_units) { path[n][0] = to[0]; path[n++][1] = to[1]; }
        }
        od_emit_path(f,path,n,los_finite(to[2]) ? to[2] : 0,OD_ALPHA_CURRENT << 24 | (g_in_side == 1 ? IN_RED : IN_BLUE),&look,1,0);
        if (logged < 12 && g_in[i].stack[0] > last) {   /* each purchase once: stacks are numbered upwards */
            logged++; last = g_in[i].stack[0];
            sbuf b = SBUF(200);
            sb_s(&b,"dui: orders: bought units' way in, stack "); sb_x(&b,g_in[i].stack[0]);
            sb_s(&b,", from "); sb_f(&b,from[0]/g_od_units,0); sb_s(&b,","); sb_f(&b,from[1]/g_od_units,0);
            sb_s(&b," to "); sb_f(&b,to[0]/g_od_units,0); sb_s(&b,","); sb_f(&b,to[1]/g_od_units,0); sb_s(&b," m");
            sb_log(&b);
        }
    }
}

static void in_forget(void) { g_in_n = g_in_last = 0; for (u32 i = 0; i < IN_MAX; i++) g_in_route[i].production = 0; }

static const wg_fingerprint g_in_guards[] = {
    /* A production's order, team, destination and entry: worked out and stored when it is made. */
    {0xBD7EDD,0x52,0x099F9CC4u},
    /* Creation: the class, the entry unset, the stacks, then the call that fills it in. */
    {0xBD657F,0x58,0xC02D41FCu},
    /* The ghost's production set and cleared; its key in the module table; the delivery that clears it. */
    {0xC6F8F0,0x2C,0xE9ABB012u}, {0xBD6F29,0x2F,0xE01C8705u}, {0xBDF18E,0x7,0xFB164036u},
    /* Moving a ghost moves the destination. */
    {0xBD5333,0x56,0x32C408F1u},
    /* Ghosts are made for the local player's side only. */
    {0xBD6EAD,0x20,0x8A068F19u}, {0xB7FF70,0x63,0x3124AA1Du},
    /* The path finder: its front, the search and what it is made of, the question a real move puts, the answer's ends. */
    {0xB48700,0xBD,0xA89EF43Fu}, {0xB26990,0x4DA,0x6703E171u}, {0xB257E0,0x2D1,0xFF0CA372u}, {0xB21B00,0x1E2,0x8132E7E0u}, {0xB21CF0,0x2C0,0x2037158Fu}, {0xB23A10,0x17E,0x1BE3ECC0u},
    {0xB81260,0x146,0x7E58A7A3u}, {0xB44380,0xAF,0xE41D9B19u}, {0xB42950,0x2B,0xC22DF716u}, {0xB42C90,0x72,0xFC3C10F6u}, {0xB210C0,0x3F,0xA779CF71u}, {0xB42B70,0x32,0xDA38835Eu},
    {0xB9C000,0x6E,0x95942728u}, {0xB9C280,0x29,0x368D2B8Du}, {0xB1BFC0,0x7,0xE7717468u}, {0xB178B0,0x12,0x9BD0EBC3u}, {0xAFC450,0x37,0x6FE40223u}, {0xB12538,0x28,0x357947E9u},
    {0xBB330B,0xC,0x3F529473u}, {0x19A006C,0x8,0xFEFBF530u},
    /* Both vtables. */
    {0x19AD28C,0x50,0x682F071Bu}, {0x19B3F18,0x54,0x26A8FC35u},
};
