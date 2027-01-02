/* ------------------------------------------------------------------------------------------------ */
#ifndef WGMOD_ARTILLERY_H
#define WGMOD_ARTILLERY_H

/* Artillery salvo marker: own and allied stacks firing indirect weapons, drawn on the ground       */
/*
 * Design and RE: the user's canvas "Artillery order marker" (artillery_ring.h has its rules) and
 * tools/re/shell-flight-notes.md. A stack (company) always gets one order, so a marker is one stack's order to
 * one target: up to four guns, each with its own aim, salvo and rounds. An order fires one salvo. Ground
 * targets' ids are recycled, so an order ends for a gun once the gun is seen off it (g->left), not by its id. Allies' orders are lockstep state their
 * own clients show too; nothing of the enemy is read, and a target unit is used only while the local team sees it.
 *
 * Runs inside the order display (orders.h): the producer on the IA thread from od_update, its quads and captions in
 * the same published frame, drawn by od_render. Nothing is written to game memory and no game function is called.
 *
 * Sim state read (offsets in the notes):
 *  - stacks: TCompanyUnitModule (key [201E6A0]+148, vtable 19B2350) on each unit, its stack's company id at +10
 *    (0xC5A87A resolves it through 0xB006D0); every unit with one is enumerated from that module's collection;
 *  - the order: state engine token Attack / Attack2 / Shoot (+24/+28/+30 of the token singleton), its parameters'
 *    target id; a ground order targets a ground fake object, whose position is the aim point;
 *  - the gun: weapon manager (key +208, vtable 19BF3A8) +20 turrets; turret T +80 the active weapon W, +84 state
 *    (2 aiming), +2C/+28 aim start/end. (+74 is not the last shot's radius: it read 0 in game; the shot context
 *    0xC9FDE0 fills is a local of the turret's fire function, 0xD881AF);
 *    W +14 -> +C the TAmmunition A (+F1 TirIndirect, +AC PhysicalDamages, +10C SmokeDescriptor, +58 TempsDeVisee,
 *    +D8 NbrProjectilesSimultanes, dispersion +98/+9C/+A0/+A4, ground ranges +6C/+70), +6C its stock S
 *    (+0 reserve, +8 left in the salvo, +10 per shot, +14 shots per salvo; panel-notes.md);
 *  - rounds: the projectile manager [203C328], 0x68-byte records at +2C, count +30, serial counter +40. A record's
 *    +08 is the firing unit's id (0xCDF0C4: turret +B8 is the unit, its +20 the id), +4C the impact tick, +5C its
 *    serial, +60 the flight time, +20 the impact point. A shell lands at its tick: there is no projectile;
 *  - owners: TLinkTeamModule +10 the player's team object (+5C its number); allies by the alliance table
 *    [[2025F94]+24][a*5+3][b] == 1, as 0xA635C0 (the label's relation test 0xC02320 -> 0xB3A060).
 */

#include "lib/text.h"
#include "artillery_ring.h"
#include "lib/view.h"
#ifndef PF_FIRST
#include "lib/panel_font.h"
#endif
#ifndef GF_SIZES
#include "lib/ground_font.h"   /* the caption font past 28 px (ar_caption_font) */
#endif

#define AR_MAX_MARKERS   16
#define AR_TICK_S        0.2f      /* seconds per sim tick (clock +D0) */
#define AR_SCAN_MS       200       /* looking for new orders; markers already up refresh with every frame */
#define AR_FINISHED      64        /* guns whose finished salvo's order is still up */
#define AR_FINISHED_MS   5000      /* a finished order not seen this long is forgotten */
#define AR_MOVED         50.0f     /* a ground target this far from its marker's aim is a new order's */
#define AR_STALE_TICKS   3000      /* a marker that never progresses is dropped after this much match time (10 min) */
#define AR_AIM_MAX_S     600       /* longest aim shown; also keeps a junk float out of the integer conversions */
#define AR_MAX_RECORDS   16384
#define AR_SEGMENT_DEG   3.0f
#define AR_LONG_RANGE_M  10000.0f  /* displayed metres of ground range from which the ring's band is AR_LONG_THICK x */
#define AR_BAND_THICK    1.875f    /* every ring's band over the design's width: the old 10 km band (user, 2026-12-13) */
#define AR_LONG_THICK    1.5f      /* a 10 km stack's band over that (user, 2026-12-13) */
#define AR_TEXT_SCALE    1.5f      /* the captions' size, over the original ring-relative size (user, 2026-12-12) */
#define AR_LIFT          3.0f      /* native units between layers, so they never fight for depth */
#define AR_MAX_TAG       4
/* The shot planner's hit-roll factor and the unit's own multipliers (shell-flight-notes.md, Scatter radius): measured
 * in game 2026-12-12 as 0.80 of 0xC961B0's corrected radius (DispersionAtMin/Max 7800/7800, no corrected multiplier)
 * at default experience; impacts sit up to that radius, many right at it. Rounds landing wider widen the ring. */
#define AR_HIT_ROLL      0.8f
/* How long a smoke cloud lasts, in sim ticks (5 a second): TSmokeModuleDescriptor TimeToLive, 70 s for every stock
 * smoke round and incendiary/napalm cloud (gfx/everything.ndfbin, build 131544; only an AI test cloud has 40). Read
 * from the files, not the sim: the descriptor's in-memory layout is not mapped. */
#define AR_SMOKE_TICKS   (70*5)

#define AR_VT_COMPANY_UNIT   0x019B2350u
#define AR_VT_WEAPON_MANAGER 0x019BF3A8u
#define AR_KEY_COMPANY_UNIT  0x148
#define AR_KEY_WEAPON_MANAGER 0x208
#ifndef AR_PROJECTILES
#define AR_PROJECTILES   ((u8 *const *)0x0203C328u)
#endif
#ifndef AR_SIM_CLOCK  /* tests/orders.c points it at a mock */
#define AR_SIM_CLOCK     ((u8 *const *)0x0201D318u)
#endif
#ifndef AR_ALLIANCE   /* tests/fuzz-orders.c points it at a mock */
#define AR_ALLIANCE      ((u8 *const *)0x02025F94u)
#endif
#ifndef AR_SCATTER_G
#define AR_SCATTER_G     ((const float *)0x0203DD08u)
#endif

/* Team names for allies' tags, written by the roster (rail.h, UI thread) and read here (IA thread). */
typedef struct { volatile u32 seq; char name[AR_MAX_TAG+1]; } ar_team_name;
static ar_team_name g_ar_team_names[20];
static void ar_team_name_put(int number, const char *name)
{
    if (number < 0 || number >= 20 || !name) return;
    char tag[AR_MAX_TAG+1];
    u32 n = 0;
    for (const char *s = name; *s && n < AR_MAX_TAG; s++) {
        char c = *s;
        if (c >= 'a' && c <= 'z') c = (char)(c-32);
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) tag[n++] = c;
    }
    tag[n] = 0;
    ar_team_name *t = &g_ar_team_names[number];
    u32 i = 0;
    while (i <= n && t->name[i] == tag[i]) i++;
    if (i > n) return;
    t->seq++; __sync_synchronize();
    for (i = 0; i <= n; i++) t->name[i] = tag[i];
    __sync_synchronize(); t->seq++;
}
static void ar_team_name_get(u32 number, char *out)
{
    out[0] = 0;
    if (number >= 20) return;
    ar_team_name *t = &g_ar_team_names[number];
    for (int tries = 0; tries < 4; tries++) {
        u32 a = t->seq;
        if (a & 1) continue;
        __sync_synchronize();
        for (u32 i = 0; i <= AR_MAX_TAG; i++) out[i] = t->name[i];
        __sync_synchronize();
        if (t->seq == a) { out[AR_MAX_TAG] = 0; return; }
    }
    out[0] = 0;
}

/* ---- logging ---- */

enum { AR_DIAG_SCAN, AR_DIAG_ORDER, AR_DIAG_NO_AIM, AR_DIAG_FULL, AR_DIAG_ROUND, AR_DIAG_UNMATCHED, AR_DIAG_LOST,
       AR_DIAG_DRAWN, AR_DIAG_DONE, AR_DIAG_MANY, AR_DIAG_NO_QUEUE, AR_DIAG_NAME, AR_DIAG_WIDER, AR_DIAG_REUSED,
       AR_DIAG_MOVED, AR_DIAG_SMOKE, AR_DIAG_SMOKE_GONE, AR_DIAG_NO_RELATION };
static volatile u32 g_ar_diagnostics;
static int ar_once(u32 stage) { return first_time(&g_ar_diagnostics,stage); }
static u32 g_ar_logged_markers, g_ar_logged_rounds, g_ar_logged_salvos;

/* ---- maths ---- */

static void ar_sincos(float degrees, float *s, float *c)
{
    while (degrees > 180) degrees -= 360;
    while (degrees < -180) degrees += 360;
    float x = degrees*0.017453292f;
    /* sin on [-pi/2, pi/2] (sin(pi - y) = sin y); cos is sin a quarter turn on. */
    float cx = x+1.5707963f;
    if (cx > 3.14159265f) cx -= 6.2831853f;
    float r[2] = {x, cx}, out[2];
    for (int k = 0; k < 2; k++) {
        float y = r[k];
        if (y > 1.5707963f) y = 3.14159265f-y;
        else if (y < -1.5707963f) y = -3.14159265f-y;
        float y2 = y*y;
        out[k] = y*(1-y2/6*(1-y2/20*(1-y2/42*(1-y2/72*(1-y2/110)))));
    }
    *s = out[0]; *c = out[1];
}

/* ---- sim reads (IA thread) ---- */

/* Team a's relation to team b as 0xA635E0 reads it: 0 neutral, 1 allied (0xA635C0), 2 enemy (0xA635E0); AR_NO_RELATION
 * when it cannot be read. The table ([+0x24], [+0x28] rows of 20 bytes, sized as 0xA64F30 copies it) has a row per team
 * the game knows, and more than 20: a ground target's owner is team 0x17. Each row is [+0xC], [+0x10] entries. */
#define AR_NO_RELATION 0xFFFFFFFFu
static u32 ar_relation(u32 a, u32 b)
{
    const u8 *relations = *AR_ALLIANCE;
    if (!mapped_ptr(relations,0x2C)) return AR_NO_RELATION;
    const u8 *table = (const u8 *)*(const u32 *)(relations+0x24);
    u32 rows = *(const u32 *)(relations+0x28);
    if (!heap_ptr(table) || a >= rows || rows > 256 || !mapped_ptr(table+a*20,20)) return AR_NO_RELATION;
    const u8 *entry = table+a*20;
    const u32 *row = (const u32 *)*(const u32 *)(entry+0xC);
    u32 n = *(const u32 *)(entry+0x10);
    return heap_ptr(row) && b < n && n <= 256 && mapped_ptr(row+b,4) ? row[b] : AR_NO_RELATION;
}
static int ar_allied(u32 a, u32 b) { return ar_relation(a,b) == 1; }

/* Whether the shots of team's guns at target are corrected, as 0xA737B0 decides for each shot: yes unless the
 * target's owner is team's enemy, or else while team sees it (its visibility +28+16*team >= 1; own and allied
 * owners of the visibility count as seen, 0xBA5850). -1 when the target cannot be read. Only own and allied
 * teams are asked, so this is what their side sees. */
typedef struct { int corrected; u32 owner_team, relation, sight; } ar_correction;
static ar_correction ar_corrected(u32 target, u32 team)
{
    /* Each object is copied out in one guarded read (probe_copy) and read from the copy: the sim frees and recycles
     * these between a check and a later read, so a pointer found mapped is not trusted to stay so. */
    ar_correction c = {-1,0xFFFFFFFFu,0,0xFFFFFFFFu};
    const u8 *tp = od_object(target);
    u8 t[0x144], owner[0x60], vis[0x28+20*16], side[0x40];
    if (!heap_ptr(tp) || !probe_copy(t,tp,sizeof t) || *(const u32 *)(t+0x20) != target || team >= 20) return c;
    const u8 *op = od_object(*(const u32 *)(t+0x24));
    if (!heap_ptr(op) || !probe_copy(owner,op,sizeof owner)) return c;
    c.owner_team = *(const u32 *)(owner+0x5C);
    c.relation = ar_relation(c.owner_team,team);
    if (c.relation == AR_NO_RELATION) return c;   /* not known: the ring keeps the wider, uncorrected radius */
    if (c.relation != 2) { c.corrected = 1; return c; }
    const u8 *vp = (const u8 *)*(const u32 *)(t+0x140);
    if (!heap_ptr(vp)) { c.corrected = 0; return c; }
    if (!probe_copy(vis,vp,sizeof vis)) return c;   /* being torn down: unknown, the marker keeps what it had */
    const u8 *sp = (const u8 *)*(const u32 *)(vis+0x10);
    if (heap_ptr(sp) && probe_copy(side,sp,sizeof side)) {
        u32 seer = *(const u32 *)(side+0x3C);
        if (seer == team || ar_allied(team,seer)) { c.sight = 2; c.corrected = 1; return c; }
    }
    c.sight = vis[0x28+team*16];
    c.corrected = c.sight >= 1;
    return c;
}

/* Unit id's current order if it is an attack (Attack, Attack2, Shoot): its target id, and the token's offset. */
static u32 ar_order_target(u32 id, u32 *token_offset)
{
    const u8 *se = sim_module(0,0xC8,id,OD_VT_STATE_ENGINE);
    if (!mapped_ptr(se,0x1C)) return 0xFFFFFFFFu;
    u32 token = *(const u32 *)(se+0x10);
    static const u32 attack[3] = {0x24,0x28,0x30};
    u32 i = 0;
    while (i < 3 && od_token(attack[i]) != token) i++;
    if (i == 3 || !token) return 0xFFFFFFFFu;
    od_params p;
    od_read_params((const u8 *)*(const u32 *)(se+0x18),&p);
    if (token_offset) *token_offset = attack[i];
    return p.target;
}

/* A gun in place on an attack on a unit: the game gives the gun DoNothing (0xD52D00) and keeps Attack2 on its stack. */
static u32 ar_gun_target(u32 id, u32 company, u32 *token_offset)
{
    u32 target = ar_order_target(id,token_offset), token = 0;
    if (target != 0xFFFFFFFFu) return target;
    const u8 *se = sim_module(0,0xC8,id,OD_VT_STATE_ENGINE);
    if (!mapped_ptr(se,0x1C) || *(const u32 *)(se+0x10) != od_token(0x14)) return 0xFFFFFFFFu;
    target = ar_order_target(company,&token);
    if (token != 0x28) return 0xFFFFFFFFu;
    if (token_offset) *token_offset = token;
    return target;
}

typedef struct { const u8 *T, *W, *ammo, *S; } ar_weapon;

/* The unit's turret whose active weapon fires indirectly. */
static int ar_weapon_of(u32 id, ar_weapon *out)
{
    /* Checked by class only: the weapon manager keeps no owner id. */
    const u8 *m = module_of(0,AR_KEY_WEAPON_MANAGER,id);
    if (!mapped_ptr(m,0x28) || *(const u32 *)m != AR_VT_WEAPON_MANAGER) return 0;
    const u32 *turrets = (const u32 *)*(const u32 *)(m+0x20);
    u32 count = *(const u32 *)(m+0x24);
    if (count > 16 || (count && !mapped_ptr(turrets,count*4))) return 0;
    for (u32 t = 0; t < count; t++) {
        const u8 *T = (const u8 *)turrets[t];
        if (!mapped_ptr(T,0x88)) continue;
        const u8 *W = (const u8 *)*(const u32 *)(T+0x80);
        if (!mapped_ptr(W,0x70)) continue;
        const u8 *mounted = (const u8 *)*(const u32 *)(W+0x14);
        if (!mapped_ptr(mounted,0x10)) continue;
        const u8 *ammo = (const u8 *)*(const u32 *)(mounted+0xC);
        if (!mapped_ptr(ammo,0x110) || !ammo[0xF1] || !*(const u32 *)(ammo+0xEC)) continue;   /* the last field read: SmokeDescriptor +10C */
        const u8 *S = (const u8 *)*(const u32 *)(W+0x6C);
        if (!mapped_ptr(S,0x18)) continue;   /* every later read of the weapon is inside what was checked here */
        out->T = T; out->W = W; out->ammo = ammo; out->S = S;
        return 1;
    }
    return 0;
}

/* The rounds this salvo will have: what is left in a started salvo, else a full one, as far as the ammo goes. */
static u32 ar_salvo_rounds(const ar_weapon *w)
{
    if (!heap_ptr(w->S)) return 0;
    int reserve = *(const int *)w->S, left = *(const int *)(w->S+8), per = *(const int *)(w->S+0x10);
    int shots = *(const int *)(w->S+0x14);
    if (per <= 0 || reserve < 0 || left < 0 || shots < 0) return 0;
    int n = left > 0 ? left/per : reserve/per;
    if (left <= 0 && n > shots) n = shots;
    int k = *(const int *)(w->ammo+0xD8);
    if (k < 1) k = 1;
    if (k > 4) k = 4;
    n *= k;
    return n < 0 ? 0 : n > AR_MAX_ROUNDS ? AR_MAX_ROUNDS : (u32)n;
}

/* The scatter radius 0xC961B0 gives (shell-flight-notes.md, Scatter radius): corrected shots x
 * CorrectedShotDispersionMultiplier x G (x 1 without one), uncorrected x G. Without the unit's own multipliers and
 * the shot planner's hit roll, which AR_HIT_ROLL stands for. */
static float ar_predicted_radius(const u8 *ammo, float distance, int correct)
{
    float hi = *(const float *)(ammo+0x6C), lo = *(const float *)(ammo+0x70);
    float dmin = *(const float *)(ammo+0x9C), dmax = *(const float *)(ammo+0xA0), tan = *(const float *)(ammo+0x98);
    float corrected = *(const float *)(ammo+0xA4), g = *AR_SCATTER_G;
    if (!los_finite(hi) || !los_finite(lo) || !los_finite(dmin) || !los_finite(dmax) || !los_finite(tan)) return 0;
    float band = hi-lo > 1 ? hi-lo : 1, f = (distance-lo)/band;
    if (f < 0) f = 0;
    if (f > 1) f = 1;
    float r = dmin+(dmax-dmin)*f+tan*distance;
    if (!(g > 0 && g < 100)) g = 1;
    if (!correct) r *= g;
    else if (corrected > 0 && corrected < 100) r *= corrected*g;
    return r > 0 && los_finite(r) ? r : 0;
}

static int ar_ticks(void)   /* the sim clock, or -1 */
{
    const u8 *c = *AR_SIM_CLOCK;
    return mapped_ptr(c,0xD4) ? *(const int *)(c+0xD0) : -1;
}

/* ---- markers ---- */

typedef struct { u32 serial; int impact; float flight; u32 present; } ar_round;
typedef struct {
    u32 id, total, fired, cut, start_serial, aim_units, aim_phase, lost;   /* aim_phase: 0 not yet, 1 aiming, 2 aimed */
    float aim_start, aim_span;            /* the turret's aim began and lasts (s of the sim clock), while aim_phase is 1 */
    u32 left;                             /* seen off this order (none, another target, the target moved): any
                                             order it has from then on is a new one, even on the same target id */
    float radius_predicted, seen, position[3];   /* the planner's radius before the hit roll; widest impact off aim */
    int last_left;                        /* stock units left in the salvo at the last refresh */
    u32 drops, pending_ms;                /* rounds the stock says were fired; since when more than were matched */
    ar_round round[AR_MAX_ROUNDS];
} ar_gun;
typedef struct {
    u32 used, company, target, token, mine, team, guns, he, ap, smoke, unit_target;
    u32 long_range;                       /* a gun reaches AR_LONG_RANGE_M or more: the ring is drawn thicker */
    u32 logged, last_remaining;
    int changed_tick;                     /* the sim clock when it last progressed */
    u32 hidden;                           /* a unit target out of the local team's sight: the aim is where it was last seen */
    int corrected;                        /* the target's shots now: 1 corrected, 0 not, -1 not known yet */
    u32 puffed, lingering;                /* a smoke round matched; the salvo landed and the ring counts down */
    int first_puff;                       /* the earliest impact tick of the smoke salvo's rounds */
    float radius;                         /* the ring's radius at the last refresh, kept while it counts down */
    float aim[3];
    char tag[AR_MAX_TAG+1];
    ar_gun gun[AR_MAX_PIECES];
} ar_marker;
static ar_marker g_ar_markers[AR_MAX_MARKERS];
/* Guns whose salvo landed while they still had its order: that order is not shown again. Kept per gun, as an order
 * is told apart from the next only by the gun leaving it: the game recycles ground targets' ids (a new ground
 * order often gets the last one's id), so stack and target id do not name an order. */
static struct { u32 id, target, unit_target, seen_ms; float aim[3]; } g_ar_finished[AR_FINISHED];
static u32 g_ar_finished_count, g_ar_last_scan;
static const void *g_ar_world;

static int ar_moved(const float a[3], const float b[3])
{
    float dx = a[0]-b[0], dy = a[1]-b[1], dz = a[2]-b[2];
    return !(dx*dx+dy*dy+dz*dz <= AR_MOVED*AR_MOVED);
}

/* The marker gun id's order at target belongs to: the one it is in, unless it left that one, else one of its
 * stack's at that target it is not in yet. */
static ar_marker *ar_find(u32 company, u32 target, u32 id)
{
    ar_marker *open = 0;
    for (u32 i = 0; i < AR_MAX_MARKERS; i++) {
        ar_marker *m = &g_ar_markers[i];
        if (!m->used || m->lingering || m->company != company || m->target != target) continue;   /* a countdown's order is over */
        u32 g = 0;
        while (g < m->guns && m->gun[g].id != id) g++;
        if (g == m->guns) { if (!open) open = m; continue; }
        if (!m->gun[g].left) return m;
    }
    return open;
}
static void ar_forget(u32 i) { g_ar_finished[i] = g_ar_finished[--g_ar_finished_count]; }
/* Whether gun id's order (target, at its aim) is one whose salvo already landed; any other order forgets that. */
static int ar_finished(u32 id, u32 target, u32 unit_target, const float *aim, u32 ms)
{
    for (u32 i = 0; i < g_ar_finished_count; i++) {
        if (g_ar_finished[i].id != id) continue;
        if (g_ar_finished[i].target == target && g_ar_finished[i].unit_target == unit_target
            && (unit_target || !aim || !ar_moved(aim,g_ar_finished[i].aim))) {   /* no aim: cannot tell, keep it */
            g_ar_finished[i].seen_ms = ms; return 1;
        }
        ar_forget(i);
        return 0;
    }
    return 0;
}
static void ar_finish(const ar_marker *m, u32 ms)
{
    if (m->unit_target) return;   /* the guns fire on until the target is gone: the next scan opens the next salvo's */
    for (u32 g = 0; g < m->guns; g++) {
        if (m->gun[g].left || m->gun[g].lost) continue;   /* off the order already: what it gets next is new */
        if (g_ar_finished_count == AR_FINISHED) ar_forget(0);
        u32 n = g_ar_finished_count++;
        g_ar_finished[n].id = m->gun[g].id; g_ar_finished[n].target = m->target;
        g_ar_finished[n].unit_target = m->unit_target; g_ar_finished[n].seen_ms = ms;
        memcpy(g_ar_finished[n].aim,m->aim,sizeof m->aim);
    }
}

static void ar_log_marker(const ar_marker *m, const ar_weapon *w)
{
    if (g_ar_logged_markers >= 12) return;
    g_ar_logged_markers++;
    sbuf b = SBUF(400);
    sb_s(&b,"dui: artillery: marker, ");
    sb_s(&b,m->mine ? "own" : "ally"); sb_s(&b," stack "); sb_x(&b,m->company);
    sb_s(&b,", team "); sb_u(&b,m->team);
    sb_s(&b,", order token +"); sb_x(&b,m->token);
    sb_s(&b,m->token == 0x24 ? " Attack" : m->token == 0x28 ? " Attack2" : " Shoot");
    sb_s(&b,", target "); sb_x(&b,m->target);
    sb_s(&b,m->unit_target ? " (a unit)" : " (ground)"); sb_s(&b," object vtable ");
    const u8 *o = od_object(m->target);
    sb_x(&b,o ? *(const u32 *)o : 0);
    sb_s(&b,", HE "); sb_u(&b,m->he); sb_s(&b,", AP "); sb_u(&b,m->ap); sb_s(&b," (PhysicalDamages "); sb_f(&b,*(const float *)(w->ammo+0xAC),2);
    sb_s(&b,")"); if (m->smoke) sb_s(&b,", smoke");
    sb_s(&b,", aim "); sb_f(&b,*(const float *)(w->ammo+0x58),2);
    sb_s(&b," s, speed "); sb_f(&b,*(const float *)(w->ammo+0xBC),2);
    sb_s(&b,", drag "); sb_f(&b,*(const float *)(w->ammo+0xC0)*100,2); sb_s(&b,"/100");
    sb_log(&b);
}

static void ar_log_round(const ar_marker *m, const ar_gun *g, const u8 *r, int now)
{
    if (g_ar_logged_rounds >= 48) return;
    g_ar_logged_rounds++;
    const float *launch = (const float *)(r+0x14), *impact = (const float *)(r+0x20);
    float dx = impact[0]-m->aim[0], dy = impact[1]-m->aim[1];
    sbuf b = SBUF(400);
    sb_s(&b,"dui: artillery: round, gun "); sb_x(&b,g->id);
    sb_s(&b," +04 "); sb_x(&b,*(const u32 *)(r+4)); sb_s(&b," +08 "); sb_x(&b,*(const u32 *)(r+8));
    sb_s(&b,", serial "); sb_u(&b,*(const u32 *)(r+0x5C));
    sb_s(&b,", lands in "); sb_u(&b,(u32)(*(const int *)(r+0x4C)-now)); sb_s(&b," ticks, flight ");
    sb_f(&b,*(const float *)(r+0x60),2); sb_s(&b," s, distance "); sb_f(&b,*(const float *)(r+0x44),2);
    sb_s(&b,", dz "); sb_f(&b,impact[2]-launch[2],2);
    sb_s(&b,", off aim "); sb_f(&b,ar_sqrt(dx*dx+dy*dy),2);
    sb_s(&b,", planner radius "); sb_f(&b,g->radius_predicted,2);
    sb_s(&b," (x"); sb_f(&b,AR_HIT_ROLL,2); sb_s(&b," = "); sb_f(&b,g->radius_predicted*AR_HIT_ROLL,2); sb_s(&b,")");
    if (m->smoke) sb_s(&b,", smoke");
    sb_log(&b);
}

/* The code the layouts above come from; a mismatch turns the markers off (install_orders). */
static const wg_fingerprint g_ar_guards[] = {
    /* TAmmunition property registration: TirIndirect +F1, PhysicalDamages +AC, SmokeDescriptor +10C, TempsDeVisee
     * +58, NbrProjectilesSimultanes +D8, dispersion +94/+9C/+A0/+A4, ground ranges +6C/+70. */
    {0xC2F780,0x8E0,0x00DD5AD2u},
    /* TCompanyUnitModule: the company id at +10 and its collection under key +148. */
    {0xC5A87A,0x1A,0x9ADC6813u}, {0xC5B1A9,0x1C,0x7E82BEE4u},
    /* TWeaponManagerModule's collection under key +208. */
    {0xDA0225,0x38,0xDD9AEE07u},
    /* Turret: active weapon +80, state +84 (3 and 6 aimed). */
    {0xD8E020,0x31,0xD9FBB8AFu},
    /* Projectile manager append: the sim clock +D0, serial +40 and the record it fills. */
    {0xCF801D,0xE3,0xF2887DDEu},
    /* Alliance table: allied (1) and enemy (2). */
    {0xA635C0,0x1F,0x099EC715u}, {0xA635E0,0x1F,0x1AB79FE8u},
    /* Scatter radius: corrected x CorrectedShotDispersionMultiplier x G (or x 1), uncorrected x G; the corrected
     * test (enemy owner, else the shooter's side sees the target) and its visibility read. */
    {0xC96356,0xC9,0x11C83355u}, {0xA737B0,0x3C,0xFB6313A7u}, {0xBA5850,0x38,0xA65BABF0u},
    /* Shot planner: the hit-roll factor (1 - min(1, p)) x 10 that AR_HIT_ROLL stands for. */
    {0xC9FE4E,0x2B,0xED60137Bu}
};

/* A marker's target turning corrected or not (the first answer included). */
static u32 g_ar_logged_corrections;
static void ar_log_correction(const ar_marker *m, const ar_correction *c)
{
    if (g_ar_logged_corrections >= 24) return;
    g_ar_logged_corrections++;
    sbuf b = SBUF(400);
    sb_s(&b,"dui: artillery: stack "); sb_x(&b,m->company); sb_s(&b,", target "); sb_x(&b,m->target);
    sb_s(&b,c->corrected ? ": shots corrected" : ": shots NOT corrected (x G)");
    sb_s(&b,"; target owner team "); sb_x(&b,c->owner_team); sb_s(&b,", relation to the shooter "); sb_u(&b,c->relation);
    sb_s(&b,", sight "); sb_x(&b,c->sight); sb_s(&b,", G "); sb_f(&b,*AR_SCATTER_G,2);
    sb_log(&b);
}

/* A finished salvo: its widest impact against the planner's radius, per gun, to check AR_HIT_ROLL. */
static void ar_log_salvo(const ar_marker *m)
{
    if (g_ar_logged_salvos >= 16) return;
    g_ar_logged_salvos++;
    sbuf b = SBUF(400);
    sb_s(&b,"dui: artillery: salvo landed, stack "); sb_x(&b,m->company);
    sb_s(&b,m->unit_target ? ", unit target" : ", ground");
    sb_s(&b,m->corrected == 1 ? ", corrected" : m->corrected == 0 ? ", not corrected" : ", correction unknown");
    for (u32 i = 0; i < m->guns; i++) {
        const ar_gun *g = &m->gun[i];
        sb_s(&b,"; gun "); sb_x(&b,g->id); sb_s(&b," "); sb_u(&b,g->fired); sb_s(&b,"/"); sb_u(&b,g->total);
        sb_s(&b," rounds"); if (g->cut) sb_s(&b," (cut)");
        sb_s(&b,", widest "); sb_f(&b,g->seen,2); sb_s(&b," of planner "); sb_f(&b,g->radius_predicted,2);
        if (g->radius_predicted > 0) { sb_s(&b," = x"); sb_f(&b,g->seen/g->radius_predicted,2); }
    }
    sb_log(&b);
}

/* A slot for the player's own order in a full table: an ally's marker goes, one only counting its smoke down first.
 * AR_MAX_MARKERS when all are the player's. */
static u32 ar_evict(void)
{
    u32 slot = AR_MAX_MARKERS;
    for (u32 i = 0; i < AR_MAX_MARKERS; i++) {
        if (g_ar_markers[i].mine) continue;
        if (g_ar_markers[i].lingering) return i;
        slot = i;
    }
    return slot;
}
/* The oldest smoke countdown, anyone's: it makes room for any new order. */
static u32 ar_evict_countdown(void)
{
    u32 slot = AR_MAX_MARKERS;
    for (u32 i = 0; i < AR_MAX_MARKERS; i++)
        if (g_ar_markers[i].used && g_ar_markers[i].lingering
            && (slot == AR_MAX_MARKERS || g_ar_markers[i].first_puff-g_ar_markers[slot].first_puff < 0)) slot = i;
    return slot;
}

/* Look for stacks starting an indirect-fire attack: own and allied units only. */
static void ar_scan(const u8 *player, u32 team, u32 ms)
{
    module_span spans[2];
    if (!module_spans(module_collection(0,AR_KEY_COMPANY_UNIT),spans)) return;
    const u8 *projectiles = *AR_PROJECTILES;
    u32 serial = mapped_ptr(projectiles,0x44) ? *(const u32 *)(projectiles+0x40) : 0;
    for (u32 s = 0; s < 2; s++) {
        if (spans[s].n > 65536 || !mapped_ptr((const void *)spans[s].p,spans[s].n*4)) continue;
        const u32 *list = (const u32 *)spans[s].p;
        for (u32 i = 0; i < spans[s].n; i++) {
            const u8 *cm = (const u8 *)list[i];
            if (!mapped_ptr(cm,0x14) || *(const u32 *)cm != AR_VT_COMPANY_UNIT) continue;
            u32 id = *(const u32 *)(cm+8), company = *(const u32 *)(cm+0x10);
            if (company == 0xFFFFFFFFu) continue;
            u32 token = 0, target = ar_gun_target(id,company,&token);
            if (target == 0xFFFFFFFFu) {   /* no attack order: a finished one is over */
                for (u32 k = 0; k < g_ar_finished_count; k++) if (g_ar_finished[k].id == id) { ar_forget(k); break; }
                continue;
            }
            const u8 *owner = od_owner(id);
            if (!mapped_ptr(owner,0x60)) continue;
            u32 owner_team = *(const u32 *)(owner+0x5C);
            int mine = owner == player;
            if (!mine && !ar_allied(team,owner_team)) continue;
            ar_weapon w;
            if (!ar_weapon_of(id,&w)) continue;
            float aim[3];
            u32 unit_target;
            int aimed = od_aim_point(target,team,aim,&unit_target);
            if (ar_finished(id,target,unit_target,aimed ? aim : 0,ms)) continue;
            ar_marker *m = ar_find(company,target,id);
            if (m) {
                u32 g = 0, firing = 0;
                while (g < m->guns && m->gun[g].id != id) firing |= m->gun[g++].fired;
                for (u32 k = g; k < m->guns; k++) firing |= m->gun[k].fired;
                if (g < m->guns || firing) continue;   /* known; a salvo under way takes no newcomer */
                if (m->guns == AR_MAX_PIECES) {
                    if (ar_once(AR_DIAG_MANY)) log_s("dui: artillery: a stack has more than four guns firing; extra guns not shown\n");
                    continue;
                }
            } else {
                if (!aimed) {
                    if (ar_once(AR_DIAG_NO_AIM)) log_hex("dui: artillery: an order's target has no usable position; target ",target);
                    continue;
                }
                u32 slot = 0;
                while (slot < AR_MAX_MARKERS && g_ar_markers[slot].used) slot++;
                if (slot == AR_MAX_MARKERS) slot = ar_evict_countdown();
                if (slot == AR_MAX_MARKERS && mine) slot = ar_evict();
                if (slot == AR_MAX_MARKERS) {
                    if (ar_once(AR_DIAG_FULL)) log_s("dui: artillery: marker table full; a stack's order not shown\n");
                    continue;
                }
                m = &g_ar_markers[slot];
                memset(m,0,sizeof *m);
                m->used = 1; m->company = company; m->target = target; m->token = token;
                m->mine = (u32)mine; m->team = owner_team; m->unit_target = unit_target;
                memcpy(m->aim,aim,sizeof m->aim);
                float he = *(const float *)(w.ammo+0xAC);
                m->he = los_finite(he) && he > 0 ? (u32)(he+.5f) : 0;
                /* A rocket's bomblets carry no HE of their own (PhysicalDamages is the stock 1) and an armour-piercing
                 * value instead, coded in the damage family, Arme +E8 (ar_card_ap). */
                m->ap = m->he <= 1 ? ar_card_ap(*(const u32 *)(w.ammo+0xE8)) : 0;
                if (m->ap) m->he = 0;
                m->smoke = *(const u32 *)(w.ammo+0x10C) != 0;
                if (!mine) ar_team_name_get(owner_team,m->tag);
                m->changed_tick = ar_ticks();
                m->corrected = -1;
                if (ar_once(AR_DIAG_ORDER)) log_s("dui: artillery: a stack's indirect-fire order found\n");
                for (u32 k = 0; k < AR_MAX_MARKERS; k++)
                    if (&g_ar_markers[k] != m && g_ar_markers[k].used && g_ar_markers[k].company == company
                        && g_ar_markers[k].target == target && ar_once(AR_DIAG_REUSED)) {
                        log_hex("dui: artillery: a new order reuses the target id of its stack's last one, whose "
                                "rounds are still in the air; both shown. Target ",target);
                        break;
                    }
            }
            /* Arcs in unit id order, so they keep their places. */
            u32 at = m->guns;
            while (at > 0 && m->gun[at-1].id > id) { m->gun[at] = m->gun[at-1]; at--; }
            ar_gun *g = &m->gun[at];
            memset(g,0,sizeof *g);
            m->guns++;
            g->id = id; g->total = ar_salvo_rounds(&w); g->start_serial = serial;
            g->last_left = heap_ptr(w.S) ? *(const int *)(w.S+8) : -1;
            float t = *(const float *)(w.ammo+0x58);
            g->aim_units = los_finite(t) && t >= 1 ? (u32)((t < AR_AIM_MAX_S ? t : AR_AIM_MAX_S)+.5f) : 1;
            if (m->guns == 1) ar_log_marker(m,&w);
        }
    }
}

/* Every refresh: each gun's aim, rounds and order. */
static void ar_refresh_marker(ar_marker *m, u32 team, int ticks, u32 ms)
{
    if (!m->unit_target) {   /* the game moves or recycles a ground target for a new order */
        float at[3];
        u32 unit;
        if (od_aim_point(m->target,team,at,&unit) && (unit || ar_moved(at,m->aim))) {
            u32 any = 0;
            for (u32 i = 0; i < m->guns; i++)
                if (!m->gun[i].left) { m->gun[i].left = m->gun[i].cut = 1; any = 1; }
            if (any && ar_once(AR_DIAG_MOVED))
                log_hex("dui: artillery: a marker's ground target moved (a new order on the same id); target ",m->target);
        }
    }
    /* Asked only while a gun is still on the order: its rounds in the air keep what they were fired with, and the
     * target's id may have become another target's by then. */
    u32 on_order = 0;
    for (u32 i = 0; i < m->guns; i++) on_order |= !m->gun[i].left;
    if (on_order || m->corrected < 0) {
        ar_correction c = ar_corrected(m->target,m->team);
        if (c.corrected >= 0 && c.corrected != m->corrected) {
            m->corrected = c.corrected;
            ar_log_correction(m,&c);
        }
        if (c.relation == AR_NO_RELATION && ar_once(AR_DIAG_NO_RELATION))
            log_hex("dui: artillery: a target owner's relation is outside the relation table; ring assumes uncorrected. Owner team ",
                    c.owner_team);
    }
    for (u32 i = 0; i < m->guns; i++) {
        ar_gun *g = &m->gun[i];
        ar_weapon w;
        const u8 *unit = od_object(g->id);
        int alive = unit && *(const u32 *)(unit+0x20) == g->id && ar_weapon_of(g->id,&w);
        if (!alive) {   /* after its last round this is only the turret moving on; before it, the gun is gone */
            if (!g->cut && g->fired < g->total && ar_once(AR_DIAG_LOST))
                log_s("dui: artillery: a gun left its salvo before its last round (lost or out of its weapon)\n");
            g->cut = 1; g->lost = 1; g->left = 1; continue;
        }
        od_unit_position(unit,g->id,g->position);
        if (!g->left) {   /* after its last round too: off the order now, any order later is a new one */
            u32 token;
            if (ar_gun_target(g->id,m->company,&token) != m->target) g->cut = g->left = 1;
        }
        if (!g->left || !(g->radius_predicted > 0)) {   /* a gun driving off does not change where its rounds land */
            float dx = m->aim[0]-g->position[0], dy = m->aim[1]-g->position[1], dz = m->aim[2]-g->position[2];
            g->radius_predicted = ar_predicted_radius(w.ammo,ar_sqrt(dx*dx+dy*dy+dz*dz),m->corrected == 1);
        }
        float reach = *(const float *)(w.ammo+0x6C);   /* PorteeMaximale, native units; /units = the card's metres */
        if (g_od_units > 0 && los_finite(reach) && reach >= AR_LONG_RANGE_M*g_od_units) m->long_range = 1;
        int state = *(const int *)(w.T+0x84);
        float start = *(const float *)(w.T+0x2C), end = *(const float *)(w.T+0x28);
        if (state == 2 && los_finite(start) && los_finite(end) && end > start) {
            u32 u = (u32)((end-start < AR_AIM_MAX_S ? end-start : AR_AIM_MAX_S)+.5f);
            g->aim_units = u ? u : 1;
            g->aim_start = start; g->aim_span = end-start;
            g->aim_phase = 1;
        } else if (state >= 3 && state <= 6) g->aim_phase = 2;
        else g->aim_phase = 0;
        /* Rounds the stock says were fired, against the rounds matched in the queue: more for 3 s means the shooter
         * field is not what we think. (The queue is read before this, so a shot shows up here a frame late.) */
        int left = heap_ptr(w.S) ? *(const int *)(w.S+8) : -1, per = heap_ptr(w.S) ? *(const int *)(w.S+0x10) : 0;
        if (left >= 0 && g->last_left > left && per > 0 && !g->cut) {
            int k = *(const int *)(w.ammo+0xD8);
            g->drops += (u32)((g->last_left-left)/per*(k < 1 ? 1 : k > 4 ? 4 : k));
        }
        g->last_left = left;
        u32 owed = g->drops < g->total ? g->drops : g->total;
        if (owed <= g->fired || g->cut) g->pending_ms = 0;
        else if (!g->pending_ms) g->pending_ms = ms ? ms : 1;
    }
    (void)ticks;
}

/* Every refresh: the queue's rounds that belong to tracked guns. */
static void ar_read_rounds(int ticks)
{
    const u8 *pm = *AR_PROJECTILES;
    if (!mapped_ptr(pm,0x34)) { if (ar_once(AR_DIAG_NO_QUEUE)) log_s("dui: artillery: projectile manager not found\n"); return; }
    const u8 *data = (const u8 *)*(const u32 *)(pm+0x2C);
    u32 count = *(const u32 *)(pm+0x30);
    if (count > AR_MAX_RECORDS || (count && !mapped_ptr(data,count*0x68))) return;
    for (u32 mi = 0; mi < AR_MAX_MARKERS; mi++) {
        ar_marker *m = &g_ar_markers[mi];
        if (!m->used) continue;
        for (u32 gi = 0; gi < m->guns; gi++)
            for (u32 r = 0; r < m->gun[gi].fired; r++) m->gun[gi].round[r].present = 0;
    }
    for (u32 i = 0; i < count; i++) {
        const u8 *r = data+i*0x68;
        u32 shooter = *(const u32 *)(r+8), serial = *(const u32 *)(r+0x5C);
        for (u32 mi = 0; mi < AR_MAX_MARKERS; mi++) {
            ar_marker *m = &g_ar_markers[mi];
            if (!m->used) continue;
            for (u32 gi = 0; gi < m->guns; gi++) {
                ar_gun *g = &m->gun[gi];
                if (g->id != shooter || (int)(serial-g->start_serial) <= 0) continue;
                u32 k = 0;
                while (k < g->fired && g->round[k].serial != serial) k++;
                if (k < g->fired) { g->round[k].present = 1; g->round[k].impact = *(const int *)(r+0x4C); continue; }
                if (g->cut || g->fired >= g->total || *(const u32 *)(r+4) != m->target) continue;
                ar_round *n = &g->round[g->fired++];
                n->serial = serial; n->impact = *(const int *)(r+0x4C); n->flight = *(const float *)(r+0x60);
                n->present = 1;
                if (m->smoke && (!m->puffed || (int)(n->impact-m->first_puff) < 0)) { m->first_puff = n->impact; m->puffed = 1; }
                if (!m->unit_target) {   /* a unit target moves and adds its size: only a ground aim measures scatter */
                    const float *at = (const float *)(r+0x20);
                    float dx = at[0]-m->aim[0], dy = at[1]-m->aim[1], off = ar_sqrt(dx*dx+dy*dy);
                    if (los_finite(off) && off > g->seen) g->seen = off;
                }
                if (ar_once(AR_DIAG_ROUND)) log_s("dui: artillery: rounds matched to their gun (record +08 = shooter id)\n");
                ar_log_round(m,g,r,ticks);
            }
        }
    }
}

/* A stock drop that no record matched: log the records nearest the gun, for the shooter field. */
static void ar_check_unmatched(const ar_gun *g, u32 ms)
{
    if (!g->pending_ms || ms-g->pending_ms < 3000 || !ar_once(AR_DIAG_UNMATCHED)) return;
    const u8 *pm = *AR_PROJECTILES;
    sbuf b = SBUF(400);
    sb_s(&b,"dui: artillery: gun "); sb_x(&b,g->id); sb_s(&b," fired (stock) but no queue record has it at +08");
    if (mapped_ptr(pm,0x34)) {
        const u8 *data = (const u8 *)*(const u32 *)(pm+0x2C);
        u32 count = *(const u32 *)(pm+0x30);
        float best = 1e30f;
        const u8 *near = 0;
        for (u32 i = 0; count <= AR_MAX_RECORDS && mapped_ptr(data,count*0x68) && i < count; i++) {
            const float *l = (const float *)(data+i*0x68+0x14);
            float dx = l[0]-g->position[0], dy = l[1]-g->position[1], d = dx*dx+dy*dy;
            if (d < best) { best = d; near = data+i*0x68; }
        }
        if (near) {
            sb_s(&b,"; nearest launch "); sb_f(&b,ar_sqrt(best),2); sb_s(&b," away has +04 "); sb_x(&b,*(const u32 *)(near+4));
            sb_s(&b," +08 "); sb_x(&b,*(const u32 *)(near+8)); sb_s(&b," +0C "); sb_x(&b,*(const u32 *)(near+0xC));
        }
        sb_s(&b,", records "); sb_u(&b,count);
    }
    sb_log(&b);
}

/* The sim clock in ticks with a fraction: the sim steps every 0.2 s, the ring is redrawn every 33 ms, so between two
 * steps the wall clock carries it on. It never runs more than one tick past the last step seen (a pause or a slow
 * sim holds it there), and a step that comes early is taken as it comes. */
static int g_ar_tick_seen = -1;
static u32 g_ar_tick_ms;
static float ar_smooth_ticks(int ticks, u32 ms)
{
    if (ticks != g_ar_tick_seen) { g_ar_tick_seen = ticks; g_ar_tick_ms = ms; return (float)ticks; }
    float part = (float)(ms-g_ar_tick_ms)/(AR_TICK_S*1000);
    return (float)ticks+(part < .999f ? part : .999f);
}

/* The ring's per-gun state from a marker; ticks: the sim clock, at: ar_smooth_ticks of it. */
static void ar_pieces(const ar_marker *m, int ticks, float at, ar_piece *p)
{
    for (u32 i = 0; i < m->guns; i++) {
        const ar_gun *g = &m->gun[i];
        p[i].total = g->total; p[i].fired = g->fired; p[i].cut = g->cut;
        p[i].aim_units = g->aim_units;
        if (g->aim_phase == 2) p[i].aim_done = (float)g->aim_units;
        else if (g->aim_phase == 1) {   /* the smoothed clock, so the fill grows with every refresh, not a second at a time */
            float frac = (at*AR_TICK_S-g->aim_start)/g->aim_span;
            p[i].aim_done = frac <= 0 ? 0 : frac >= 1 ? (float)g->aim_units : frac*(float)g->aim_units;
        }
        for (u32 r = 0; r < g->fired; r++) {
            const ar_round *n = &g->round[r];
            /* Landed is the sim's word: the record leaving the queue, which the game does in the step that applies the
             * impact. The clock read here is one tick ahead of the clock that step runs on (every round is first seen
             * with ceil(5 x flight) - 1 ticks left), so the tick reaching the impact tick is 0.2 s too early; until the
             * record goes the last sliver stays. A record still queued 2 ticks past its tick is stale: landed. */
            float left = ((float)n->impact-at)*AR_TICK_S;
            p[i].round[r].travel = n->flight > 0 && n->flight < 250 ? n->flight : 1;
            p[i].round[r].left = !n->present || ticks-n->impact >= 2 ? 0 : left > .001f ? left : .001f;
        }
    }
}

/* ---- geometry (into the order display's frame) ---- */

typedef struct {
    float x, y, z, r;
    float prog, track, outline, notch_long, notch_short, notch_half, notch_floor, lift;
    float tall;      /* captions: stretched this much down the screen (ar_caption_size) */
    const ar_caption *caption;     /* how the text goes on growing between refreshes */
} ar_ring_geo;

/* Seen from afar the markers keep a size on screen (from DUI-karolcha-edition). */
#define AR_LEAST_BAND_PX    1.6f     /* half the ring's band, */
#define AR_LEAST_OUTLINE_PX 1.5f     /* and its outline */
#define AR_LEAST_ZOOM       16.0f    /* never more than this many times the size on the ground */
#define AR_TALL_MAX         2.0f
#define AR_TEXT_PX          18       /* the captions' least height at 100 % size and scaling */
#define AR_TEXT_STEPS       20       /* 1.15^20 = AR_LEAST_ZOOM */
#define AR_PLATE            (0xE0000000u | GP_BLOCK_4 >> 8)    /* the captions' plate: the HUD's, but denser */

/* size, or the first of its steps that reaches `need`: in steps, so that a slow zoom does not lay everything out anew (and ask
 * for new ground heights) in every refresh. */
static float ar_at_least(float size, float need)
{
    float most = size*AR_LEAST_ZOOM;
    if (!(size > 0) || !(need > size)) return size;
    while (size < need && size < most) size *= 1.15f;
    return size;
}

/* As the camera stands: world units per layout unit, and in *tall how much taller the text is drawn, which makes up for the
 * ground tilting away. Without jumps, so that zooming changes it smoothly. 0 without a recent camera. */
static float ar_caption_fit(const ar_caption *c, u32 now, float *tall)
{
    const float *at = c->at, *axes = c->axes;
    float reach = g_od_units*20, x[3] = {at[0]+axes[0]*reach,at[1]+axes[1]*reach,at[2]}, y[3] = {at[0]+axes[2]*reach,at[1]+axes[3]*reach,at[2]};
    float across = view_screen_distance(at,x,now)/reach, down = view_screen_distance(at,y,now)/reach, px = c->base;
    if (!(across > 0) || !(down > 0) || !(px > 0)) return 0;
    float want = (float)(AR_TEXT_PX*c->size)/1400/across, room = 2-px/want;     /* text twice as large as asked for lies flat */
    /* the growth it takes, as a power of 1.15 (straight between whole ones), and the share of that power it gets */
    float power = 0, full = px;
    while (power < AR_TEXT_STEPS && full*1.15f <= want) { full *= 1.15f; power += 1; }
    if (power < AR_TEXT_STEPS && want > full) power += (want/full-1)/.15f;
    power *= (float)c->scaling/100;
    for (; power >= 1; power -= 1) px *= 1.15f;
    px *= 1+.15f*power;
    room = room < 0 ? 0 : room > 1 ? 1 : room;
    float t = 1+(across/down-1)*room;
    *tall = t < 1 ? 1 : t > AR_TALL_MAX ? AR_TALL_MAX : t;
    return px;
}

/* The same for the producer, *px being the base before `size`: rounded up to steps, so that the ground is not asked for new
 * heights all the time. ar_refit takes the rest up in every frame. */
static void ar_caption_size(ar_ring_geo *g, const float *axes, float *px, u32 size, u32 scaling, ar_caption *c)
{
    float tall = 1;
    c->at[0] = g->x; c->at[1] = g->y; c->at[2] = g->z;
    for (u32 i = 0; i < 4; i++) c->axes[i] = axes[i];
    c->base = *px = *px*(float)size/100; c->size = size; c->scaling = scaling; c->edge = 0;
    float fit = ar_caption_fit(c,GetTickCount(),&tall);
    *px = ar_at_least(*px,fit);
    g->tall = (float)(int)(tall*4+.5f)/4; g->caption = c;
}

static float ar_ground(float x, float y, float fallback, int *known)
{
    float z = fallback;
    u32 st = od_height(x,y,&z);
    *known = st != 0;
    return st == 1 ? z : fallback;
}

/* A ribbon along the ring from a0 to a1 (degrees clockwise from the top), half width hw. World +x is right and
 * world -y up on screen, the same frame as the captions' text (los_labels_draw.h). */
static void ar_ribbon(od_frame *f, const ar_ring_geo *g, float a0, float a1, float hw, u32 colour, float lift)
{
    u32 steps = (u32)((a1-a0)/AR_SEGMENT_DEG)+1;
    if (!od_room(f,steps+1)) return;
    od_strip_new(f,steps+1,colour);
    for (u32 i = 0; i <= steps; i++) {
        float a = a0+(a1-a0)*(float)i/(float)steps, sn, cs;
        ar_sincos(a,&sn,&cs);
        float dx = sn, dy = -cs;
        int known;
        float z = ar_ground(g->x+dx*g->r,g->y+dy*g->r,g->z,&known)+lift;
        od_point(&f->p[f->h.next++],g->x+dx*(g->r-hw),g->y+dy*(g->r-hw),z,known);
        od_point(&f->p[f->h.next++],g->x+dx*(g->r+hw),g->y+dy*(g->r+hw),z,known);
    }
}

static void ar_emit_notch(od_frame *f, const ar_ring_geo *g, float angle, float length, u32 colour, float lift)
{
    if (!od_room(f,2)) return;
    float sn, cs;
    ar_sincos(angle,&sn,&cs);
    float dx = sn, dy = -cs, tx = cs*g->notch_half, ty = sn*g->notch_half;
    int known;
    float z = ar_ground(g->x+dx*g->r,g->y+dy*g->r,g->z,&known)+lift;
    od_strip_new(f,2,colour)->caps = LOS_RIBBON_START | LOS_RIBBON_END;
    float r0 = g->r-length/2, r1 = g->r+length/2;
    if (r0 < g->notch_floor) r0 = g->notch_floor;
    od_point(&f->p[f->h.next++],g->x+dx*r0+tx,g->y+dy*r0+ty,z,known);
    od_point(&f->p[f->h.next++],g->x+dx*r0-tx,g->y+dy*r0-ty,z,known);
    od_point(&f->p[f->h.next++],g->x+dx*r1+tx,g->y+dy*r1+ty,z,known);
    od_point(&f->p[f->h.next++],g->x+dx*r1-tx,g->y+dy*r1-ty,z,known);
}

/* One caption centred a distance down (negative: up) the screen from the ring's centre, with pixel size px (world
 * units per font pixel), upright on screen in the view axes (view.h). colour[i] picks rgb[] per char. */
static void ar_text(od_frame *f, const ar_ring_geo *g, float down_screen, float px, const float *axes,
                    const char *text, const u8 *colour, const u32 *rgb, u32 plate)
{
    if (f->h.texts >= OD_MAX_TEXTS || !*text) return;
    od_text *t = &f->text[f->h.texts];
    u32 n = 0;
    for (; text[n] && n+1 < sizeof t->s; n++) { t->s[n] = text[n]; t->colour[n] = colour[n] < 3 ? colour[n] : 0; }
    t->s[n] = 0;
    for (u32 i = 0; i < 3; i++) t->rgb[i] = rgb[i] & 0xFFFFFF;
    t->plate = plate; t->to = 0; t->px = px; t->tall = g->tall;
    t->fit = *g->caption;
    if (down_screen < 0) t->fit.edge = -t->fit.edge;
    float width = los_overlay_label_width(t->s), height = LOS_OVERLAY_LABEL_HEIGHT*t->tall;
    float x = g->x+down_screen*axes[2], y = g->y+down_screen*axes[3];
    for (u32 i = 0; i < 4; i++) {
        float along = (i >= 2 ? .5f : -.5f)*width*px, down = (i & 1 ? .5f : -.5f)*height*px;
        float cx = x+along*axes[0]+down*axes[2], cy = y+along*axes[1]+down*axes[3];
        int known;
        float z = ar_ground(cx,cy,g->z,&known);
        od_point(&t->c[i],cx,cy,z,known);
    }
    f->h.texts++;
}

/* The ring's three shades, ARGB: at rest, aimed or waiting to fire, and in the air. The label colours' own shades were picked
 * for the old, much lighter look ([los] true_colours=0). Shown as they are, the resting ring and the filling arc would both be
 * all but black, so then they come from one colour (colors.h), kept from being so light or so dark that the other two could not stand
 * out from it. */
typedef struct { u32 base, aim, light; } ar_shades;
static ar_shades ar_ring_shades(int mine)
{
    u32 which = mine ? CO_SALVO_OWN : CO_SALVO_ALLY, rgb = g_co[which];
    if (!g_los_true_colours && rgb == g_co_default[which]) {
        ar_shades old = {GP_ARGB(GP_PLAYER_SELF_DARK),GP_ARGB(GP_PLAYER_SELF),GP_ARGB(GP_PLAYER_SELF_LIGHT)};
        if (!mine) { old.base = GP_ARGB(GP_PLAYER_ALLY_DARK); old.aim = GP_ARGB(GP_PLAYER_ALLY); old.light = GP_ARGB(GP_PLAYER_ALLY_LIGHT); }
        return old;
    }
    for (u32 i = 0; i < 12 && co_light(rgb) > .42f; i++) rgb = co_shade(rgb,-25);
    for (u32 i = 0; i < 12 && co_light(rgb) < .08f; i++) rgb = co_shade(rgb,25);
    ar_shades s = {0xCC000000u | co_shade(rgb,-150),0xF0000000u | rgb,0xFF000000u | co_shade(rgb,170)};
    return s;
}

/* smoke_left: whole seconds of a landed smoke salvo's countdown, 0 while its rounds are still to land. */
static void ar_emit(od_frame *f, const ar_marker *m, const ar_layout *l, float radius, u32 smoke_left)
{
    float u = g_od_units;
    ar_ring_geo g;
    g.x = m->aim[0]; g.y = m->aim[1]; g.z = m->aim[2];
    float r = radius > u*15 ? radius : u*15;
    float s = ar_stroke_scale(r,u);   /* past AR_ROOM_REF_M the strokes lag the ring: room for more units */
    /* The band is AR_BAND_THICK times the design's width (user, 2026-12-13: as thick as the 10 km band was), and a
     * 10 km stack's AR_LONG_THICK times that; grown outwards only: its inner edge stays where it was, a gap outside
     * the impact area. */
    float prog0 = s*4 > u*1.5f ? s*4 : u*1.5f;
    g.prog = prog0*AR_BAND_THICK*(m->long_range ? AR_LONG_THICK : 1.0f);
    g.track = g.prog;
    g.outline = s*1.5f > u*.6f ? s*1.5f : u*.6f;
    float pixel = view_pixel(&g_od_lens,g.x,g.y,g.z);
    g.track = g.prog = ar_at_least(g.prog,pixel*AR_LEAST_BAND_PX);
    g.outline = ar_at_least(g.outline,pixel*AR_LEAST_OUTLINE_PX);
    float inner = r+(r*.04f > u*4 ? r*.04f : u*4);   /* the outline's inner edge */
    g.r = inner+g.outline+g.prog;
    /* A long notch stands out past both of the band's edges by 0.3 of its width; inwards it stops where the
     * design's narrower band put it, so the thicker band brings nothing closer to the impacts. */
    g.notch_long = (g.prog+g.outline)*2.6f;
    g.notch_short = g.notch_long*7/13;
    g.notch_floor = inner-(prog0+g.outline)*.3f;
    g.notch_half = s*.8f > u*.3f ? s*.8f : u*.3f;
    /* Colours (user, 2026-12-12, second pass): the ring rests in a much darker shade of the owner's label colour;
     * aimed seconds and aimed rounds waiting to fire take the label colour itself; rounds in the air the lighter
     * shade; rounds that will never fire opaque black (user, 2026-12-13: the old #191919 near-black read the same as
     * the dark base, so a stopped gun was hard to see). A landed round shows the dark base again. A smoke
     * countdown: a light band on the ring in that same black (user, 2026-12-13: the gray ring did not stand out). */
    ar_shades c = ar_ring_shades(m->mine);
    u32 c_base = m->lingering ? GP_ARGB(GP_BLOCK_22) : c.base, c_aim = c.aim;
    u32 c_light = c.light, c_air = c_light, c_dark = GP_ARGB(GP_BLOCK_22);
    u32 c_outline = GP_ARGB(GP_BLOCK_6);
    /* od_render draws strips last first, so the top layer goes in first. */
    for (u32 i = 0; i < l->notches; i++)
        ar_emit_notch(f,&g,l->notch[i].angle,l->notch[i].major ? g.notch_long : g.notch_short,c_outline,AR_LIFT*6);
    for (u32 kind = 3; kind-- > 0;)
        for (u32 i = 0; i < l->arcs; i++)
            if (l->arc[i].kind == kind)
                ar_ribbon(f,&g,l->arc[i].a0,l->arc[i].a1,g.prog,
                          kind == AR_ARC_WHITE ? c_air : kind == AR_ARC_COLOUR ? c_aim : c_dark,AR_LIFT*(3+kind));
    /* The base is translucent, as the label plate it matches: it lies on the ground, the outline only edges it. */
    for (u32 i = 0; i < l->pieces; i++) ar_ribbon(f,&g,l->track[i][0],l->track[i][1],g.track,c_base,AR_LIFT*2);
    ar_ring_geo e = g;
    for (u32 side = 0; side < 2; side++) {
        e.r = side ? g.r+g.prog+g.outline/2 : g.r-g.prog-g.outline/2;
        for (u32 i = 0; i < l->pieces; i++)
            ar_ribbon(f,&e,l->track[i][0],l->track[i][1],g.outline/2,c_outline,AR_LIFT);
    }
    /* Captions: the stack's numbers below the ring, a teammate's name above it, below and above on screen
     * at whatever angle the minimap has turned to (view.h). */
    float axes[4];
    view_axes(axes);
    float px = AR_TEXT_SCALE*r*.17f/LOS_OVERLAY_LABEL_HEIGHT;
    if (px < u*.8f*AR_TEXT_SCALE) px = u*.8f*AR_TEXT_SCALE;
    if (px > u*4*AR_TEXT_SCALE) px = u*4*AR_TEXT_SCALE;
    ar_caption fit;
    ar_caption_size(&g,axes,&px,g_salvo_text_size,g_salvo_text_scaling,&fit);
    fit.edge = g.r+g.prog+g.outline;
    float line = LOS_OVERLAY_LABEL_HEIGHT*px*g.tall, edge = fit.edge+line*.3f;
    u32 rgb[3] = {GP_LINE_1 >> 8, GP_TEXT_8 >> 8, c_light & 0xFFFFFF};
    u32 plate = AR_PLATE;
    char text[24];
    u8 colour[24];   /* per char, an index into rgb */
    sbuf t = {text,0,sizeof text};
    u32 lines = 0, split = 0;
    if (!m->lingering) {   /* counting down, every round has landed: no rounds line */
        sb_clear(&t);
        sb_u(&t,l->remaining);
        split = t.n;
        sb_s(&t,"/"); sb_u(&t,l->total);
        for (u32 i = 0; i < t.n; i++) colour[i] = i < split ? 0 : 1;
        ar_text(f,&g,edge+line*(.5f+(float)lines++),px,axes,text,colour,rgb,plate);
    }
    sb_clear(&t);
    if (m->smoke) {
        sb_s(&t,"SMOKE");
        split = t.n;
        if (m->lingering) { sb_s(&t," "); sb_u(&t,smoke_left); sb_s(&t,"s"); }   /* the time in teal as the band it reads */
        for (u32 i = 0; i < t.n; i++) colour[i] = i < split ? 1 : 2;
    } else if (m->ap || m->he) {
        sb_u(&t,m->ap ? m->ap : m->he);
        split = t.n;
        sb_s(&t,m->ap ? " AP" : " HE");
        for (u32 i = 0; i < t.n; i++) colour[i] = i < split ? 0 : 1;
    }
    if (t.n) ar_text(f,&g,edge+line*(.5f+(float)lines++),px,axes,text,colour,rgb,plate);
    if (l->aiming) {
        sb_clear(&t);
        sb_s(&t,"AIM "); sb_u(&t,l->aim_left); sb_s(&t,"s");
        for (u32 i = 0; i < t.n; i++) colour[i] = 2;
        ar_text(f,&g,edge+line*(.5f+(float)lines++),px,axes,text,colour,rgb,plate);
    } else if (!m->lingering && radius > 0 && u > 0) {
        /* Aimed: the ring's radius (the stack's widest) in displayed metres, the effective dispersion; gone once
         * every round has landed and a smoke countdown holds the ring. */
        float metres = radius/u+.5f;
        sb_clear(&t);
        sb_s(&t,"DISP ");
        split = t.n;
        sb_u(&t,metres < 99999 ? (u32)metres : 99999);
        u32 unit = t.n;
        sb_s(&t,"m");
        for (u32 i = 0; i < t.n; i++) colour[i] = i >= split && i < unit ? 0 : 1;
        ar_text(f,&g,edge+line*(.5f+(float)lines++),px,axes,text,colour,rgb,plate);
    }
    if (!m->mine) {
        u32 dark[3] = {GP_BLOCK_6 >> 8, GP_BLOCK_6 >> 8, GP_BLOCK_6 >> 8};
        sb_clear(&t);
        sb_s(&t,m->tag[0] ? m->tag : "ALLY");
        for (u32 i = 0; i < t.n; i++) colour[i] = 0;
        ar_text(f,&g,-edge-line*.5f,px,axes,text,colour,dark,c_light);
    }
}

/* A landed smoke salvo's marker: the countdown of its first cloud, at the ring it had; gone with that cloud. Its
 * guns are no longer followed (their order is over) and a unit target's aim stays where the rounds went. */
static void ar_countdown(od_frame *f, ar_marker *m, int ticks, ar_layout *layout)
{
    int left = m->first_puff+AR_SMOKE_TICKS-ticks;
    if (left <= 0) {
        if (ar_once(AR_DIAG_SMOKE_GONE)) log_s("dui: artillery: a smoke salvo's first cloud is gone; its marker removed\n");
        m->used = 0;
        return;
    }
    ar_layout_smoke(m->guns,(u32)left,AR_SMOKE_TICKS,layout);
    ar_emit(f,m,layout,m->radius,((u32)left+4)/5);
}

/* IA thread, from od_update: find, follow and draw the markers. */
static void ar_update(od_frame *f, const u8 *world, const u8 *player, u32 team, u32 ms)
{
    if (!g_artillery) return;
    if (ar_once(AR_DIAG_SCAN)) log_s("dui: artillery: producer reached\n");
    if (world != g_ar_world) {   /* a new match */
        memset(g_ar_markers,0,sizeof g_ar_markers);
        g_ar_finished_count = 0; g_ar_world = world;
    }
    int ticks = ar_ticks();
    if (ticks < 0) return;
    if (ms-g_ar_last_scan >= AR_SCAN_MS) {
        g_ar_last_scan = ms;
        for (u32 i = 0; i < g_ar_finished_count;)
            if (ms-g_ar_finished[i].seen_ms > AR_FINISHED_MS) g_ar_finished[i] = g_ar_finished[--g_ar_finished_count];
            else i++;
        ar_scan(player,team,ms);
    }
    ar_read_rounds(ticks);
    float smooth = ar_smooth_ticks(ticks,ms);
    static ar_piece pieces[AR_MAX_PIECES];
    static ar_layout layout;
    for (u32 i = 0; i < AR_MAX_MARKERS; i++) {
        ar_marker *m = &g_ar_markers[i];
        if (!m->used) continue;
        if (m->lingering) { ar_countdown(f,m,ticks,&layout); continue; }
        ar_refresh_marker(m,team,ticks,ms);
        m->hidden = 0;
        u32 following = 0;
        for (u32 g = 0; g < m->guns; g++) following |= !m->gun[g].left;
        if (m->unit_target && !following) m->hidden = 1;
        else if (m->unit_target) {   /* a unit target is followed only while the local team sees it; the guns may fire on */
            float at[3];
            if (od_target_position(m->target,team,at)) memcpy(m->aim,at,sizeof at);
            else m->hidden = 1;
        }
        float radius = 0;
        for (u32 g = 0; g < m->guns; g++) {
            ar_check_unmatched(&m->gun[g],ms);
            float r = m->gun[g].radius_predicted*AR_HIT_ROLL;
            if (m->gun[g].seen > r && m->gun[g].seen < r*4) {   /* wider than the hit roll we assume */
                if (ar_once(AR_DIAG_WIDER)) log_s("dui: artillery: a round landed outside the assumed scatter radius; ring widened\n");
                r = m->gun[g].seen;
            }
            if (r > radius) radius = r;
        }
        memset(pieces,0,sizeof pieces);
        ar_pieces(m,ticks,smooth,pieces);
        ar_layout_ring(pieces,m->guns,ar_ring_room(radius > g_od_units*15 ? radius : g_od_units*15,g_od_units),&layout);
        if (layout.remaining != m->last_remaining || layout.aiming) { m->last_remaining = layout.remaining; m->changed_tick = ticks; }
        m->radius = radius;
        if (layout.done || ticks-m->changed_tick > AR_STALE_TICKS) {
            int smoke = layout.done && m->smoke && m->puffed && ticks-m->first_puff < AR_SMOKE_TICKS;
            if (layout.done && !smoke && ar_once(AR_DIAG_DONE)) log_s("dui: artillery: a salvo landed; its marker removed\n");
            if (smoke && ar_once(AR_DIAG_SMOKE)) log_s("dui: artillery: a smoke salvo landed; its ring counts down its first cloud\n");
            if (layout.done) ar_log_salvo(m);
            ar_finish(m,ms);
            if (!smoke) { m->used = 0; continue; }
            m->lingering = 1;
            ar_countdown(f,m,ticks,&layout);
            continue;
        }
        if (!m->mine && !m->tag[0]) {
            ar_team_name_get(m->team,m->tag);
            if (!m->tag[0] && ar_once(AR_DIAG_NAME)) log_s("dui: artillery: an ally's name is not known yet (roster); tag shows ALLY\n");
        }
        if (m->hidden && !layout.in_air) continue;   /* nothing of ours is on its way to where it was last seen */
        u32 strips = f->h.strips, texts = f->h.texts;
        ar_emit(f,m,&layout,radius,0);
        const wg_glide *way = m->unit_target && !m->hidden ? od_aim_way(m->target,m->aim) : 0;
        if (way) {      /* the ring goes with its target */
            u32 to = od_follow_add(f,way,m->aim);
            od_bind(f,strips,0,to,0);
            for (u32 k = texts; k < f->h.texts; k++) f->text[k].to = to;
        }
        if (ar_once(AR_DIAG_DRAWN)) log_s("dui: artillery: marker drawn\n");
    }
}

/* The font size a caption is drawn at, for a caption that shows `scale` screen pixels per layout unit (the layout
 * is the 14 px font's, los_overlay_label_width): the baked size nearest 14*scale, so one glyph pixel covers about
 * one screen pixel instead of a 14 px glyph magnified into soft blocks. Below 8 px the 8 px font, past the largest
 * baked size that one (magnified, as before). No scale known (0): the 14 px font, as before. */
static const pf_size *ar_caption_font(float scale, const u8 **data)
{
    float want = 14*scale;
    *data = pf_data;
    if (!(want > 0 && want < 1e6f)) return &pf_sizes[14-PF_MIN_PX];
    if (want < PF_MAX_PX+.5f) {
        int px = want < PF_MIN_PX ? PF_MIN_PX : (int)(want+.5f);
        return &pf_sizes[px-PF_MIN_PX];
    }
    /* Nearest by ratio: from 28 px up the baked sizes run about 1.15x apart (ground_font.h). */
    const pf_size *best = &pf_sizes[PF_MAX_PX-PF_MIN_PX];
    float best_off = want/PF_MAX_PX;
    for (u32 i = 0; i < GF_SIZES; i++) {
        float off = want > gf_sizes[i].px ? want/gf_sizes[i].px : gf_sizes[i].px/want;
        if (off < best_off) { best_off = off; best = &gf_sizes[i]; *data = gf_data; }
    }
    return best;
}

/* Screen pixels per layout unit of a caption on its four corners (ar_text: 0/1 left, 2/3 right, odd at the
 * bottom): the geometric mean of its width's and its height's scales, which part as the ground tilts away from the
 * camera. 0 without a recent camera snapshot (view.h). */
static float ar_caption_scale(const los_overlay_point *c, float width, u32 now)
{
    float across = view_screen_distance(c[0].position,c[2].position,now)+
                   view_screen_distance(c[1].position,c[3].position,now);
    float down = view_screen_distance(c[0].position,c[1].position,now)+
                 view_screen_distance(c[2].position,c[3].position,now);
    if (!(across > 0 && down > 0)) return 0;
    return wg_sqrt(across/(2*width)*(down/(2*LOS_OVERLAY_LABEL_HEIGHT)));
}

/* The caption's corners c for this very frame. The producer lays it out some 30 times a second and in steps; here it takes the
 * size the camera asks for now, growing from the marker's edge, over the ground as its corners have it. */
static void ar_refit(const od_text *t, los_overlay_point *c, u32 now)
{
    float tall = 1, px = ar_caption_fit(&t->fit,now,&tall);
    memcpy(c,t->c,sizeof t->c);
    if (!(px > 0) || !(t->px > 0)) return;
    const float *a = t->fit.axes, *p0 = t->c[0].position, *p1 = t->c[1].position, *p2 = t->c[2].position;
    float grow = px/t->px, down = grow*tall/t->tall, wide = od_length(p2[0]-p0[0],p2[1]-p0[1]), high = od_length(p1[0]-p0[0],p1[1]-p0[1]);
    if (!(grow > .25f && grow < 4 && down > .25f && down < 4 && wide > 0 && high > 0)) return;     /* a jump of the camera: wait for the producer */
    for (u32 i = 0; i < 4; i++) {
        float *p = c[i].position, x = p[0]-t->fit.at[0]-a[2]*t->fit.edge, y = p[1]-t->fit.at[1]-a[3]*t->fit.edge;
        float u = (x*a[0]+y*a[1])*(grow-1), v = (x*a[2]+y*a[3])*(down-1);
        p[0] += a[0]*u+a[2]*v; p[1] += a[1]*u+a[3]*v; p[2] += (p2[2]-p0[2])/wide*u+(p1[2]-p0[2])/high*v;
    }
}

/* Render thread, from od_render: the captions (the ring itself is ordinary strips). The plate and the text's place
 * keep the 14 px layout; the glyphs come from the size the caption shows at (ar_caption_font), scaled into that
 * layout and centred on it, so the plate fits whichever size is drawn. */
static int ar_draw_text(void *batch, const od_text *t, u32 *quads)
{
    for (u32 i = 0; i < 4; i++) if (t->c[i].state != 1) return 1;
    u32 now = GetTickCount();
    los_overlay_point c[4];
    ar_refit(t,c,now);
    float width = los_overlay_label_width(t->s);
    if (!los_overlay_label_rect(batch,c,width,0,0,width,LOS_OVERLAY_LABEL_HEIGHT,t->plate,AR_LIFT*7,quads)) return 0;
    const u8 *data;
    const pf_size *font = ar_caption_font(ar_caption_scale(c,width,now),&data);
    float k = 14.0f/font->px, advance = 0;
    for (u32 i = 0; t->s[i]; i++) {
        u8 ch = (u8)t->s[i];
        if (ch >= PF_FIRST && ch <= PF_LAST) advance += font->g[ch-PF_FIRST].adv16/16.0f;
    }
    float pen = 3+(width-6-advance*k)/2, baseline = 3+pf_sizes[14-PF_MIN_PX].ascent;
    for (u32 i = 0; t->s[i]; i++) {
        u8 ch = (u8)t->s[i];
        if (ch < PF_FIRST || ch > PF_LAST) continue;
        const pf_glyph *glyph = &font->g[ch-PF_FIRST];
        if (!los_overlay_label_glyph(batch,c,width,glyph,data,pen,baseline,k,
                t->rgb[t->colour[i] < 3 ? t->colour[i] : 0],AR_LIFT*7+26,quads)) return 0;
        pen += glyph->adv16/16.0f*k;
    }
    return 1;
}

#endif
