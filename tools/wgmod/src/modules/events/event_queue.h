/* Bounded copied-data history. No engine pointers, allocation or rendering.
 * Caller serializes access. Newest first; a merge is a new revision for click safety. */
#ifndef WGMOD_EVENT_QUEUE_H
#define WGMOD_EVENT_QUEUE_H
#include "lib/util.h"
#define EQ_CAPACITY 20
#define EQ_TEXT 192
enum {
    EQ_BEACON, EQ_HALF, EQ_QUARTER, EQ_DESTROYED, EQ_OBJECTIVE_SECURED,
    EQ_OBJECTIVE_LOST, EQ_OBJECTIVE_ENEMY, EQ_FOB_CAPTURED, EQ_FOB_LOST,
    EQ_SUPPLY_CAPTURED, EQ_SUPPLY_LOST, EQ_AIR_SECURED, EQ_AIR_LOST,
    EQ_NAVAL_SECURED, EQ_NAVAL_LOST, EQ_BOAT_CAPTURED, EQ_BOAT_LOST,
    EQ_DAMAGED, EQ_SUPPRESSED, EQ_PLAYER_LEFT, EQ_PLAYER_SURRENDERED,
    EQ_MATCH_STARTED, EQ_MATCH_ENDED, EQ_TEAM_WINNING, EQ_TEAM_WINNING_LOST, EQ_ENEMY_WINNING,
    EQ_ENEMY_WINNING_LOST, EQ_SPAWN_SECURED, EQ_SPAWN_LOST,
    EQ_OBJECTIVE_CONTESTED, EQ_OBJECTIVE_LOST_ENEMY, EQ_SPAWN_ENEMY, EQ_SPAWN_LOST_ENEMY,
    EQ_MATCH_WON, EQ_MATCH_LOST, EQ_MATCH_DRAW, EQ_KINDS
};
/* A set of kinds. */
typedef unsigned long long eq_mask;
#define EQ_BIT(kind) ((eq_mask)1 << (kind))
_Static_assert(EQ_KINDS <= 64, "eq_mask holds one bit per kind");
static const char *const eq_keys[EQ_KINDS] = {
    "beacon_placed", "time_half_elapsed", "time_quarter_remaining", "unit_destroyed",
    "objective_secured", "objective_lost", "objective_secured_by_enemy", "fob_captured", "fob_lost",
    "supply_vehicle_captured", "supply_vehicle_lost", "air_corridor_secured", "air_corridor_lost",
    "naval_corridor_secured", "naval_corridor_lost", "supply_boat_captured", "supply_boat_lost",
    "unit_damaged", "unit_suppressed", "player_left", "player_surrendered",
    "match_started", "match_ended", "team_winning", "team_winning_lost", "enemy_winning", "enemy_winning_lost",
    "spawn_point_secured", "spawn_point_lost",
    "objective_contested", "objective_lost_by_enemy",
    "spawn_point_secured_by_enemy", "spawn_point_lost_by_enemy",
    "match_won", "match_lost", "match_draw"
};
/* Sounds of keys missing from dui.ini: the shipped values, in eq_keys order (tests/check-config.py compares). */
static const char *const eq_default_sounds[EQ_KINDS] = {
    "native", "0", "0", "1", "native", "native", "native", "0", "1", "0", "1",
    "0", "1", "0", "1", "0", "1", "1", "1", "0", "0", "0",
    "0", "0", "0", "0", "0", "0", "0", "native", "0", "0", "0",
    "0", "0", "0"
};
static const char *const eq_labels[EQ_KINDS] = {
    "Beacon placed", "Half of battle time elapsed", "Quarter of battle time remaining", "Unit destroyed",
    "Objective secured", "Objective lost", "Objective secured by enemy", "FOB captured", "FOB lost",
    "Supply vehicle captured", "Supply vehicle lost", "Air corridor secured", "Air corridor lost",
    "Naval corridor secured", "Naval corridor lost", "Supply boat captured", "Supply boat lost",
    "Unit damaged", "Unit suppressed", "Player left", "Player surrendered",
    "Match started", "Match ended", "Your team is winning", "Your team is no longer winning",
    "Enemy team is winning", "Enemy team is no longer winning", "Spawn point secured", "Spawn point lost",
    "Objective contested", "Objective lost by enemy",
    "Spawn point secured by enemy", "Spawn point lost by enemy",
    "Match won", "Match lost", "Match drawn"
};
typedef struct {
    u32 revision, time_ms, count, kind, subject;
    int located;
    float position[3];
    char text[EQ_TEXT];
} eq_event;
typedef struct {
    eq_event row[EQ_CAPACITY];
    u32 count, serial;
} eq_queue;
static void eq_copy(char *to, const char *from, u32 cap)
{
    u32 i = 0;
    if (!cap) return;
    if (from) for (; i+1 < cap && from[i]; i++) to[i] = from[i];
    to[i] = 0;
}
static int eq_position(const float *p)
{
    if (!p) return 0;
    for (int i = 0; i < 3; i++)
        if (!(p[i] >= -100000000.0f && p[i] <= 100000000.0f)) return 0;
    return 1; /* zero is a valid world coordinate; NaN/inf are not */
}
/* State families remain separate: a corridor or spawn point and its parent objective are different facts. */
static u32 eq_family(u32 kind)
{
    switch (kind) {
    case EQ_OBJECTIVE_SECURED: case EQ_OBJECTIVE_LOST: case EQ_OBJECTIVE_ENEMY:
    case EQ_OBJECTIVE_CONTESTED: case EQ_OBJECTIVE_LOST_ENEMY: return 1;
    case EQ_FOB_CAPTURED: case EQ_FOB_LOST: return 2;
    case EQ_SUPPLY_CAPTURED: case EQ_SUPPLY_LOST: return 3;
    case EQ_BOAT_CAPTURED: case EQ_BOAT_LOST: return 4;
    case EQ_AIR_SECURED: case EQ_AIR_LOST: return 5;
    case EQ_NAVAL_SECURED: case EQ_NAVAL_LOST: return 6;
    case EQ_SPAWN_SECURED: case EQ_SPAWN_LOST:
    case EQ_SPAWN_ENEMY: case EQ_SPAWN_LOST_ENEMY: return 7;
    default: return 0;
    }
}
/* Returns 1 for a new/replaced state (eligible for sound), 2 for an identical merge, 0 if invalid.
 * subject is a copied game object/zone ID, never a live engine pointer. */
static int eq_push_subject(eq_queue *q, u32 kind, const char *text, const float *position,
                          u32 now, u32 merge_ms, u32 subject)
{
    if (kind >= EQ_KINDS || !text || !*text) return 0;
    eq_event e;
    memset(&e,0,sizeof e);
    e.kind = kind; e.time_ms = now; e.count = 1; e.subject = subject;
    eq_copy(e.text,text,sizeof e.text);
    e.located = eq_position(position);
    if (e.located) memcpy(e.position,position,sizeof e.position);
    u32 at = q->count, family = eq_family(kind);
    int repeated = 0;
    if (merge_ms) for (u32 i = 0; i < q->count; i++) {
        const eq_event *old = &q->row[i];
        if (now-old->time_ms > merge_ms) continue;
        int identical = old->kind == kind && same_text(old->text,e.text);
        int same_subject = family && subject && old->subject == subject && eq_family(old->kind) == family;
        if ((identical && (!family || old->subject == subject)) || same_subject) {
            at = i; repeated = identical;
            if (identical) {
                e.count = old->count;
                if (e.count != ~0u) e.count++;
            }
            break;
        }
    }
    int merged = at < q->count;
    if (!merged && q->count < EQ_CAPACITY) q->count++;
    if (at >= EQ_CAPACITY) at = EQ_CAPACITY-1;
    for (u32 i = at; i > 0; i--) q->row[i] = q->row[i-1];
    e.revision = ++q->serial;
    if (!e.revision) e.revision = ++q->serial;
    /* A non-spatial latest occurrence must not inherit an older occurrence's target. */
    q->row[0] = e;
    return repeated ? 2 : 1;
}
static inline int eq_push(eq_queue *q, u32 kind, const char *text, const float *position, u32 now, u32 merge_ms)
{ return eq_push_subject(q,kind,text,position,now,merge_ms,0); }
static const eq_event *eq_find(const eq_queue *q, u32 revision)
{
    for (u32 i = 0; i < q->count; i++) if (q->row[i].revision == revision) return &q->row[i];
    return 0;
}
#endif
