/* Battlefield event integration, executable build 131544. Included after panel.h.
 * Gameplay callbacks copy their payload while it is alive. Only the UI uses camera/audio.
 * Queue lock never spans an engine call. See notification-notes.md for producer evidence. */
#include "util.h"
#include "event_policy.h"
#include "event_sound.h"
#include "event_objective.h"
#include "view.h"
#include "camera.h"
#include "text_ascii.h"
static int g_events_enabled = 1, g_events_active, g_events_offscreen = 1;
static int g_events_match_start, g_events_match_end, g_events_score_margin = 1;
static ep_score g_events_score;
static ep_zones g_events_zones;
#define EVENTS_SCORE_HOLD_MS 120000u
static u32 g_events_merge_ms = 15000, g_events_sound_ms = 1500;
static u32 g_events_damage_min = 2, g_events_suppression_min = 200, g_events_hit_ms = 6000;
static ep_policy g_events_policy;
static float g_events_view_matrix[16];
static u32 g_events_view_tick;
static int g_events_view_valid;
static eq_queue g_events;
static volatile u32 g_events_lock;
static eq_mask g_events_once, g_events_pending;
static u32 g_events_sound_tick, g_events_epoch, g_events_viewer, g_events_time;
static int g_events_sounded;
static u32 g_events_battle; /* game time at which the battle was first seen running (events_phase_run) */
/* Pointers refer only to immutable startup configuration, never to engine/stack data. */
static const es_sound *g_events_pending_sound[EQ_KINDS];

#define EVENTS_MARGIN 0x2026358u
#define EVENTS_PHASE_SLOT 0x19FF310u
#define EVENTS_PHASE_UPDATE 0x11BC990u
static fn_void events_phase_original = (fn_void)EVENTS_PHASE_UPDATE;
static void events_config(const char *path)
{
    g_events_enabled = GetPrivateProfileIntA("events","enabled",1,path) != 0;
    g_events_merge_ms = GetPrivateProfileIntA("events","merge_ms",15000,path);
    if (g_events_merge_ms > 60000) g_events_merge_ms = 15000;
    g_events_damage_min = GetPrivateProfileIntA("events","damage_threshold",2,path);
    if (g_events_damage_min > 1000000) g_events_damage_min = 2;
    g_events_suppression_min = GetPrivateProfileIntA("events","suppression_threshold",200,path);
    if (g_events_suppression_min > 1000000) g_events_suppression_min = 200;
    g_events_hit_ms = GetPrivateProfileIntA("events","threshold_window_ms",6000,path);
    if (!g_events_hit_ms || g_events_hit_ms > 60000) g_events_hit_ms = 6000;
    g_events_offscreen = GetPrivateProfileIntA("events","offscreen_only",1,path) != 0;
    g_events_match_start = GetPrivateProfileIntA("events","match_start",0,path) != 0;
    g_events_match_end = GetPrivateProfileIntA("events","match_end",0,path) != 0;
    g_events_score_margin = GetPrivateProfileIntA("events","score_margin",1,path) != 0;
    g_events_sound_ms = GetPrivateProfileIntA("events","sound_cooldown_ms",1500,path);
    if (g_events_sound_ms > 60000) g_events_sound_ms = 1500;
    g_es_pool_used = 0;
    for (u32 i = 0; i < EQ_KINDS; i++) {
        char *value = g_es_value;
        u32 n = GetPrivateProfileStringA("event_sounds",eq_keys[i],eq_default_sounds[i],value,sizeof g_es_value,path);
        memset(&g_events_sound[i],0,sizeof g_events_sound[i]);
        if (n >= ES_VALUE || !es_parse(&g_events_sound[i],i,value,g_dir)) {
            log_s("dui: invalid event sound (silent): "); log_s(eq_keys[i]); log_s("\n");
        }
        /* Optional <key>_red: absent leaves one cue for both sides, empty silences PACT. */
        char key[64];
        eq_copy(key,eq_keys[i],sizeof key);
        u32 suffix = slen(key);
        eq_copy(key+suffix,"_red",sizeof key-suffix);
        n = GetPrivateProfileStringA("event_sounds",key,"\1",value,sizeof g_es_value,path);
        memset(&g_events_sound_red[i],0,sizeof g_events_sound_red[i]);
        if (same_text(value,"\1")) continue;
        if (n >= ES_VALUE || !es_parse(&g_events_sound_red[i],i,value,g_dir)) {
            log_s("dui: invalid event sound (silent): "); log_s(key); log_s("\n");
        }
        g_events_sound[i].red = &g_events_sound_red[i];
    }
    eo_config(path);
}
static void events_lock(void)   /* the word holds the owner's thread id, for the fault guards (fault_guard.h) */
{ u32 tid = GetCurrentThreadId(); while (!__sync_bool_compare_and_swap(&g_events_lock,0,tid)) __asm__ volatile("pause"); }
static void events_unlock(void) { __sync_lock_release(&g_events_lock); }
static void events_clear_locked(void)
{
    /* Keep serials monotonic across resets: an old mouse press cannot match a new match's row. */
    g_events.count = 0; g_events_once = 0; g_events_pending = 0; g_events_sounded = 0;
    memset(&g_events_policy,0,sizeof g_events_policy); g_events_view_valid = 0;
    memset(&g_events_score,0,sizeof g_events_score);
    memset(&g_events_zones,0,sizeof g_events_zones);
}
static void events_reset(void)
{
    events_lock(); events_clear_locked();
    g_events_epoch = g_events_viewer = g_events_time = 0;
    events_unlock();
}
static u8 *events_local(void)
{
    void *game = *(void **)0x201D31C;
    return readable(game,4) ? ((fn_ptr)0x70AC20)(game) : 0;
}
static int events_own_manager(u8 *manager)
{
    u8 *local = events_local();
    return local && readable(manager,0xC) && ((fn_ptr)0xB00700)(manager+8) == local;
}
static int events_own_unit(u8 *unit)
{
    u8 *local = events_local();
    return local && readable(unit,0x28) && ((fn_ptr)0xB00700)(unit+0x24) == local;
}
static u32 events_now(void)
{
    u8 *world = *(u8 **)0x201D318;
    float seconds = readable(world,0x9C) ? *(float *)(world+0x98) : 0;
    return seconds >= 0 && seconds < 4000000 ? (u32)(seconds*1000) : 0;
}
/* Used by both draw and producer paths. World/viewer changes and backwards replay seeks clear history. */
static void events_sync_locked(u32 now, u32 world, u32 viewer)
{
    if (world != g_events_epoch || viewer != g_events_viewer || now < g_events_time) events_clear_locked();
    g_events_epoch = world; g_events_viewer = viewer; g_events_time = now;
}
/* Caller holds the queue lock. Hits and deaths share the same copied-view policy. */
/* 0 = admitted; otherwise why the offscreen filter drops it (indexes events_reason_text). */
static u32 events_position_reason_locked(const float *position, u32 tick)
{
    if (!g_events_offscreen) return 0;
    if (!position) return 1;
    if (!g_events_view_valid) return 2;
    if ((int)(tick-g_events_view_tick) > 1000)   /* the snapshot can be newer than tick */
        return 3;
    return ep_on_screen(g_events_view_matrix,position) ? 4 : 0;
}
/* Each milestone or drop reason of the unit-event producers is logged once per session, so a quiet log can be told
 * apart from a dead hook. Bits 0..7 and 24: milestones; 8+reason: hits dropped; 16+reason: deaths dropped. */
static volatile u32 g_events_diag;
static const char *const events_reason_text[5] = {
    "admitted", "no unit position", "no camera snapshot", "camera snapshot stale (UI not drawing)", "unit is on screen"};
static void events_diag(u32 bit, const char *text)
{
    if (!first_time(&g_events_diag,bit)) return;
    log_s("dui: events: "); log_s(text); log_s("\n");
}
static void events_diag_drop(u32 base, const char *what, u32 reason)
{
    if (!reason || reason >= 5 || !first_time(&g_events_diag,base+reason)) return;
    log_s("dui: events: "); log_s(what); log_s(" dropped by offscreen_only: "); log_s(events_reason_text[reason]); log_s("\n");
}
static void events_emit_subject(u32 kind, const char *text, const float *position, u32 subject,
                                const es_sound *sound)
{
    if (!g_events_active) return;
    u32 viewer = (u32)events_local();
    u32 tick = kind == EQ_DESTROYED ? GetTickCount() : 0;
    events_lock();
    u32 now = events_now();
    events_sync_locked(now,*(u32 *)0x201D318,viewer);
    u32 reason = kind == EQ_DESTROYED ? events_position_reason_locked(position,tick) : 0;
    if (reason) {
        events_unlock(); events_diag_drop(16,"unit destruction",reason); return;
    }
    int single = kind == EQ_HALF || kind == EQ_QUARTER || kind == EQ_MATCH_STARTED || kind == EQ_MATCH_ENDED ||
                 kind == EQ_MATCH_WON || kind == EQ_MATCH_LOST || kind == EQ_MATCH_DRAW;
    if (single && (g_events_once & EQ_BIT(kind))) {
        events_unlock(); return;
    }
    if (single) g_events_once |= EQ_BIT(kind);
    int result = eq_push_subject(&g_events,kind,text,position,now,g_events_merge_ms,subject);
    if (kind == EQ_DESTROYED) events_diag(7,"a unit destruction was logged");
    /* Every ping is a fresh placement, so a merged beacon row still sounds. */
    if ((result == 1 || (result && kind == EQ_BEACON)) && (sound->cue || sound->red)) {
        g_events_pending |= EQ_BIT(kind);
        g_events_pending_sound[kind] = sound; /* Latest audible occurrence of this kind wins. */
    }
    events_unlock();
}
static void events_update_view(void)
{
    if (!g_events_active) return;
    float matrix[16];
    int valid = camera_matrix(matrix);
    u32 viewer = (u32)events_local(), tick = GetTickCount();
    events_lock();
    events_sync_locked(events_now(),*(u32 *)0x201D318,viewer);
    if (valid) memcpy(g_events_view_matrix,matrix,sizeof matrix);
    g_events_view_valid = valid; g_events_view_tick = tick;
    events_unlock();
}
static void events_snapshot(eq_queue *out)
{
    u32 viewer = (u32)events_local();
    events_lock();
    u32 now = events_now();
    events_sync_locked(now,*(u32 *)0x201D318,viewer);
    *out = g_events;
    events_unlock();
}
/* Engine strings are refcounted nodes with a std::string or std::wstring at +0xC. Everything shown to the player is
 * wide (unit names from 0xB9C370, popup arguments, zone names, beacon authors): inline below capacity 8, len counts
 * UTF-16 units (see 0x522a60). The HUD's sound keys are narrow: inline below capacity 16.
 * Copy before the caller destroys its temporary; never retain the node in history. */
static void events_string_as(const u32 *ref, char *out, u32 cap, int wide)
{
    out[0] = 0;
    if (!readable(ref,4)) return;
    u8 *node = (u8 *)*ref;
    if (!readable(node,0x24)) return;
    u32 len = *(u32 *)(node+0x1C), capacity = *(u32 *)(node+0x20), unit = wide ? 2 : 1;
    if (len > 4096 || capacity < len) return;
    const u8 *s = capacity >= 16/unit ? *(const u8 **)(node+0xC) : node+0xC;
    if (!readable(s,len*unit)) return;
    if (wide) { wg_text((const unsigned short *)s,len,out,cap); return; }
    u32 n = 0;
    for (u32 i = 0; i < len && n+1 < cap; i++) {
        u32 c = s[i];
        if (c >= 32 && c < 127) out[n++] = (char)c;
        else if (c == '\n' || c == '\r' || c == '\t') out[n++] = ' ';
        else if (c >= 0xC0) out[n++] = '?';   /* one per UTF-8 sequence */
    }
    while (n && out[n-1] == ' ') n--;
    out[n] = 0;
}
static void events_string(const u32 *ref, char *out, u32 cap) { events_string_as(ref,out,cap,0); }
static void events_wstring(const u32 *ref, char *out, u32 cap) { events_string_as(ref,out,cap,1); }
static void events_message_subject(u32 kind, const char *detail, const float *position, u32 subject)
{
    const eo_override *o = eo_find(kind,detail);
    const es_sound *sound = o && o->has_sound ? &o->sound : &g_events_sound[kind];
    if (o && *o->text) {
        events_emit_subject(kind,o->text,position,subject,sound); return;
    }
    char text[EQ_TEXT];
    eq_copy(text,eq_labels[kind],sizeof text);
    u32 n = slen(text);
    if (detail && *detail && n+2 < sizeof text) {
        text[n++] = ':'; text[n++] = ' ';
        eq_copy(text+n,detail,sizeof text-n);
    }
    events_emit_subject(kind,text,position,subject,sound);
}
static void events_message(u32 kind, const char *detail, const float *position)
{ events_message_subject(kind,detail,position,0); }
static void events_unit(u8 *unit, char *name, u32 cap, float *position, int *located)
{
    name[0] = 0; *located = 0;
    if (!readable(unit,0xE8)) return;
    u8 *spatial = (u8 *)(*(u32 *)(unit+0xE4)&~3u);
    if (readable(spatial,0x3C) && eq_position((float *)(spatial+0x30))) {
        memcpy(position,spatial+0x30,12); *located = 1;
    }
    void **vt = *(void ***)(unit+0x58);
    if (!readable(vt,8) || !vt_ptr(vt[1])) return;
    void *descriptor = ((fn_ptr)vt[1])(unit+0x58);
    if (!readable(descriptor,0x68)) return;
    typedef void *(THISCALL *unit_name_fn)(void *, u32 *, int, int, u32 *);
    u32 ref = 0, empty = 0;
    ((unit_name_fn)0xB9C370)(descriptor,&ref,0,0,&empty);
    events_wstring(&ref,name,cap);
    ((fn_void)0x4F92A0)(&ref);
    pm_strip_tags(name);
}
/* The value a notification event carries under token, or 0. */
static const u8 *events_value(const u8 *event, u32 token)
{
    if (!readable(event,0x84)) return 0;
    u8 **v = *(u8 ***)(event+0x7C); u32 n = *(u32 *)(event+0x80);
    if (n > 64 || !readable(v,n*4)) return 0;
    for (u32 i = 0; i < n; i++)
        if (readable(v[i],12) && *(u32 *)(v[i]+4) == token) return v[i]+8;
    return 0;
}
static u8 *events_target(void *event)
{
    const u8 *id = events_value(event,0x2026CD9);
    return id ? ((fn_ptr)0xB00690)((void *)id) : 0;
}
/* Anti-ship missiles are units with a damage module; the game's own death alert leaves them out with the same test. */
static int events_is_missile(u8 *unit)
{
    void **vt = *(void ***)(unit+0x58);
    if (!readable(vt,8) || !vt_ptr(vt[1])) return 0;
    void *descriptor = ((fn_ptr)vt[1])(unit+0x58);
    u8 *names = *(u8 **)0x2026170;
    if (!readable(descriptor,0x68) || !readable(names,0x1B4)) return 0;
    u32 key = *(u32 *)(names+0x1B0);
    return ((u8 (THISCALL *)(void *, u32 *))0xAFD2A0)(descriptor,&key) != 0;
}
static void events_target_message(void *manager, void *event, u32 kind)
{
    events_diag(3,"the unit-death callback ran");
    if (!events_own_manager(manager)) { events_diag(4,"death callback: not the local player's manager"); return; }
    u8 *unit = events_target(event);
    if (!unit) { events_diag(5,"death callback: no target unit in the event"); return; }
    if (!events_own_unit(unit)) { events_diag(6,"death callback: the unit is not the local player's"); return; }
    if (events_is_missile(unit)) return;
    char name[128]; float pos[3]; int located;
    events_unit(unit,name,sizeof name,pos,&located);
    events_message(kind,name,located ? pos : 0);
}
/* The native handlers still run after collection: they show the game's own text popups. Their HUD sounds
 * and HQ requests are dropped at the shared sites patched in install_events. */
typedef void (THISCALL *events_callback_fn)(void *, void *);
static events_callback_fn events_death_original, events_objective_original, events_damage_original;
/* Damage is collected once at application, together with suppression. The replacements that drop something of the
 * game's (this one, the silent sounds, HQ, Space) hand it back once the log is off: a fault can switch it, or the
 * rail that draws it, off in the middle of a match (feature_disable). */
static void THISCALL events_damage(void *manager, void *event)
{ if (!g_events_active) events_damage_original(manager,event); }
static void THISCALL events_death(void *manager, void *event)
{
    WG_GUARD(WF_EVENTS) { events_target_message(manager,event,EQ_DESTROYED); }
    events_death_original(manager,event);
}

/* This batch applies physical AND suppression damage, including zero-physical-damage impacts.
 * Count actual positive deltas, per unit, only while off screen; exclude lethal outcomes. */
typedef void (THISCALL *events_batch_fn)(void *, void *, void *);
static events_batch_fn events_batch_original;
/* What the module held before the native batch ran. own is set last: a fault while reading leaves it 0. */
typedef struct { int own, located; float before, before_damage, pos[3]; u32 id; char name[128]; } events_hit;
static void events_batch_before(u8 *m, events_hit *h)
{
    u8 *unit = readable(m,0x1A0) ? ((fn_ptr)0xC52DE0)(m) : 0;
    int own = g_events_active && events_own_unit(unit);
    if (!own || events_is_missile(unit)) return;
    events_diag(0,"a damage batch hit one of the local player's units");
    h->before = *(float *)(m+0x190); h->before_damage = *(float *)(m+0x19C);
    h->id = *(u32 *)(unit+0x20);
    events_unit(unit,h->name,sizeof h->name,h->pos,&h->located);
    h->own = 1;
}
static void events_batch_after(u8 *m, const events_hit *h)
{
    if (!readable(m,0x1A0)) return;
    float damage = *(float *)(m+0x19C)-h->before_damage, suppression = *(float *)(m+0x190)-h->before;
    int alive = *(float *)(m+0x19C) < *(float *)(m+0x194);
    u32 viewer = (u32)events_local(), tick = GetTickCount();
    events_lock();
    u32 now = events_now();
    events_sync_locked(now,*(u32 *)0x201D318,viewer);
    u32 reason = events_position_reason_locked(h->located ? h->pos : 0,tick);
    int eligible = alive && !reason;
    u32 admitted = ep_add(&g_events_policy,h->id,now,g_events_hit_ms,damage,suppression,
                          (float)g_events_damage_min,(float)g_events_suppression_min,eligible);
    events_unlock();
    if (!alive) events_diag(1,"a hit was lethal (the destruction callback reports it)");
    else if (reason) events_diag_drop(8,"unit hit",reason);
    else if (!admitted) events_diag(2,"a hit changed nothing, or is still below the damage/suppression threshold");
    if (admitted) events_diag(24,"a hit passed the filters and the threshold");
    if (admitted&1) events_message(EQ_DAMAGED,h->name,h->located ? h->pos : 0);
    if (admitted&2) events_message(EQ_SUPPRESSED,h->name,h->located ? h->pos : 0);
}
static void THISCALL events_batch(void *module, void *batch, void *effects)
{
    events_hit hit;
    hit.own = 0; hit.located = 0;
    WG_GUARD(WF_EVENTS) { events_batch_before(module,&hit); }
    events_batch_original(module,batch,effects);
    if (hit.own) { WG_GUARD(WF_EVENTS) { events_batch_after(module,&hit); } }
}
/* Native popup ID is already the 0..16 MessageList index. Upstream callbacks retain their
 * own-player/team predicates; collect before LockDuration, then show the native popup. */
static void events_popup_run(void *manager, const u32 *type, const u32 *parameter)
{
    if (!events_own_manager(manager) || !readable(type,4) || *type >= 17) return;
    u32 kind = *type;
    /* These have complete upstream producers, with positions and broader coverage. */
    if (kind == EQ_BEACON || kind == EQ_DESTROYED || eq_family(kind)) return;
    char detail[128]; events_wstring(parameter,detail,sizeof detail);
    events_message(kind,detail,0);
}
typedef void (THISCALL *events_popup_fn)(void *, const u32 *, const u32 *);
static events_popup_fn events_popup_original;
static void THISCALL events_popup(void *manager, const u32 *type, const u32 *parameter)
{
    WG_GUARD(WF_EVENTS) { events_popup_run(manager,type,parameter); }
    events_popup_original(manager,type,parameter);
}
/* The banner for a departure: the world script (eugen/game/world, PlayerSurrender) raises it through the level-design
 * hint manager with a LEFT_GAME or SURRENDER token and the player's name. A token packs its characters six bits each
 * (0x502770). Every other hint passes through untouched, and these two still show. */
#define EVENTS_TOKEN_LEFT 0x00163D07A544B5CFull      /* "LEFT_GAME" */
#define EVENTS_TOKEN_SURRENDER 0x001D7DC70F60E3DCull /* "SURRENDER" */
typedef void (THISCALL *events_hint_fn)(void *, const u32 *, float, const u32 *, u32);
static events_hint_fn events_hint_original;
static void events_hint_run(const u32 *token, const u32 *name)
{
    if (!readable(token,8)) return;
    unsigned long long key = token[0] | (unsigned long long)token[1]<<32;
    if (key != EVENTS_TOKEN_LEFT && key != EVENTS_TOKEN_SURRENDER) return;
    char player[128]; events_wstring(name,player,sizeof player);
    events_message(key == EVENTS_TOKEN_LEFT ? EQ_PLAYER_LEFT : EQ_PLAYER_SURRENDERED,player,0);
}
static void THISCALL events_hint(void *manager, const u32 *token, float duration, const u32 *name, u32 flag)
{
    WG_GUARD(WF_EVENTS) { events_hint_run(token,name); }
    events_hint_original(manager,token,duration,name,flag);
}
/* Objective ownership callback contains notification output only. The native one reports the local player's own
 * zones and the enemy's; the log covers the whole side, allies included. Mirror its mode predicates, and copy the zone's representative XY (constructor BBD9D0 from geometry 958970).
 * Camera navigation resolves terrain height; no live zone pointer reaches the UI. */
static const float *events_zone(const u8 *zone, char *name, u32 cap, float *pos)
{
    events_wstring((const u32 *)(zone+0xDC),name,cap);
    pos[0] = *(const float *)(zone+0x1C); pos[1] = *(const float *)(zone+0x20); pos[2] = 0;
    return eq_position(pos) ? pos : 0;
}
static int events_hostile(int a, int b)
{
    typedef int (__attribute__((cdecl)) *hostile_fn)(int, int);
    return ((hostile_fn)0xA635E0)(a,b) & 0xFF;
}
/* Owners are team numbers, one per player: is b (-1: nobody) the local player a, or an ally? */
static int events_ours(int a, int b)
{
    typedef int (__attribute__((cdecl)) *allied_fn)(int, int);
    return b != -1 && (a == b || (((allied_fn)0xA635C0)(a,b) & 0xFF));
}
/* The match's zone manager, or 0. */
static u8 *events_zones(void)
{
    void *world = *(void **)0x201D318;
    u8 *zones = world ? ((fn_ptr)0xAB0120)(world) : 0;
    return readable(zones,0x1C) ? zones : 0;
}
static void events_objective_run(void *manager, void *event)
{
    if (!events_own_manager(manager)) return;
    const u8 *zone_id = events_value(event,0x203C020);
    const u8 *team = events_value(event,0x203C021);
    const u8 *previous = events_value(event,0x203C022);
    u8 *local = events_local();
    if (!zone_id || !team || !previous || !readable(local,0x60)) return;
    u8 *zones = events_zones();
    if (!zones) return;
    typedef void *(THISCALL *zone_find_fn)(void *, u32);
    u8 *zone = ((zone_find_fn)0xC173D0)(zones,*(u32 *)zone_id);
    if (!readable(zone,0xE0) || *(u32 *)zone != 0x19ABE54) return;
    char name[128]; float pos[3];
    const float *position = events_zone(zone,name,sizeof name,pos);
    int ours = *(int *)(local+0x5C), owner = *(int *)team, was = *(int *)previous;
    int links = *(u32 *)(zones+4) == 2;
    /* The zone's counts of land, air and sea entry points (filled by BC0B70, BBFEB0, BC0650). */
    int land = links && *(u32 *)(zone+0x50), air = links && *(u32 *)(zone+0x78), naval = links && *(u32 *)(zone+0xA0);
    if (events_ours(ours,owner)) {
        if (events_ours(ours,was)) return;   /* handed over within the side */
        events_message_subject(EQ_OBJECTIVE_SECURED,name,position,*(u32 *)zone_id+1);
        if (land) events_message_subject(EQ_SPAWN_SECURED,name,position,*(u32 *)zone_id+1);
        if (air) events_message_subject(EQ_AIR_SECURED,name,position,*(u32 *)zone_id+1);
        if (naval) events_message_subject(EQ_NAVAL_SECURED,name,position,*(u32 *)zone_id+1);
    } else if (owner == -1) {
        /* A contested zone has no owner either; events_contest reports that instead of a loss. The entry points
         * are lost all the same. */
        int contested = links && zone[0xA4];
        if (!events_ours(ours,was)) {
            if (was == -1 || !events_hostile(ours,was)) return;
            if (!contested) events_message_subject(EQ_OBJECTIVE_LOST_ENEMY,name,position,*(u32 *)zone_id+1);
            if (land) events_message_subject(EQ_SPAWN_LOST_ENEMY,name,position,*(u32 *)zone_id+1);
            return;
        }
        if (!contested) events_message_subject(EQ_OBJECTIVE_LOST,name,position,*(u32 *)zone_id+1);
        if (land) events_message_subject(EQ_SPAWN_LOST,name,position,*(u32 *)zone_id+1);
        if (air) events_message_subject(EQ_AIR_LOST,name,position,*(u32 *)zone_id+1);
        if (naval) events_message_subject(EQ_NAVAL_LOST,name,position,*(u32 *)zone_id+1);
    } else if (events_hostile(ours,owner)) {
        if (was != -1 && events_hostile(ours,was)) return;
        events_message_subject(EQ_OBJECTIVE_ENEMY,name,position,*(u32 *)zone_id+1);
        if (land) events_message_subject(EQ_SPAWN_ENEMY,name,position,*(u32 *)zone_id+1);
    }
}
static void THISCALL events_objective(void *manager, void *event)
{
    WG_GUARD(WF_EVENTS) { events_objective_run(manager,event); }
    events_objective_original(manager,event);
}

/* After each capture evaluation (0xBC5690, sim thread). It sets zone+A4 where hostile command units share a zone
 * and leaves the zone without an owner (+D0, a team); it only does so where zones can be captured (manager+4 = 2).
 * The zone map is the one 0xC173D0 searches: count at +C, {id, zone} pairs at +10. */
#define EVENTS_EVALUATE 0xBC5690u
#define EVENTS_EVALUATE_CALL 0xBDB36Cu
static void events_contest_run(void)
{
    u8 *local = events_local();
    u8 *zones = readable(local,0x60) ? events_zones() : 0;
    if (!zones || *(u32 *)(zones+4) != 2) return;
    u32 n = *(u32 *)(zones+0xC) & 0x7FFFFFF;
    u32 *pairs = *(u32 **)(zones+0x10);
    if (n > EP_ZONES || !readable(pairs,n*8)) return;
    int ours = *(int *)(local+0x5C);
    for (u32 i = 0; i < n; i++) {
        u32 id = pairs[i*2];
        u8 *zone = (u8 *)pairs[i*2+1];
        if (!readable(zone,0xE0) || *(u32 *)zone != 0x19ABE54) continue;
        u8 *team = *(u8 **)(zone+0xD0);
        int owner = readable(team,0x60) ? *(int *)(team+0x5C) : -1, held = -1;
        events_lock();
        events_sync_locked(events_now(),*(u32 *)0x201D318,(u32)local);
        int step = ep_zone_step(&g_events_zones,id,zone[0xA4] != 0,owner,&held);
        events_unlock();
        u32 kind = step == EP_ZONE_CONTESTED ? EQ_OBJECTIVE_CONTESTED :
                   step != EP_ZONE_EMPTIED ? EQ_KINDS :
                   events_ours(ours,held) ? EQ_OBJECTIVE_LOST :
                   events_hostile(ours,held) ? EQ_OBJECTIVE_LOST_ENEMY : EQ_KINDS;
        if (kind == EQ_KINDS) continue;
        char name[128]; float pos[3];
        const float *position = events_zone(zone,name,sizeof name,pos);
        events_message_subject(kind,name,position,id+1);
    }
}
static void events_contest(void)
{
    typedef void (__attribute__((cdecl)) *evaluate_fn)(void);
    ((evaluate_fn)EVENTS_EVALUATE)();
    WG_GUARD(WF_EVENTS) { events_contest_run(); }
}

static void events_capture_unit_run(void *manager, const float *pos, const u32 *type, const u32 *parameter, u8 *unit)
{
    if (!events_own_manager(manager) || !readable(type,4) || *type >= 17) return;
    char detail[128]; events_wstring(parameter,detail,sizeof detail);
    if (!readable(unit,0x24)) return;
    events_message_subject(*type,detail,readable(pos,12) ? pos : 0,*(u32 *)(unit+0x20)+1);
}
static void __attribute__((cdecl,used,noinline,force_align_arg_pointer)) events_capture_unit(void *manager, const float *pos,
                                    const u32 *type, const u32 *parameter, u8 *unit)
{
    WG_GUARD(WF_EVENTS) { events_capture_unit_run(manager,pos,type,parameter,unit); }
    /* The native helper the call site was aimed at: popup for the local player's side. */
    typedef void (THISCALL *capture_fn)(void *, const float *, const u32 *, const u32 *);
    ((capture_fn)0xA93410)(manager,pos,type,parameter);
}
/* Both native capture call sites retain the transferred unit at [ebp+10]. Preserve thiscall
 * arguments/cleanup, adding that unit only to our cdecl copied-ID collector. */
#ifdef _WIN32
#define EVENTS_CAPTURE_SYMBOL "_events_capture_unit"
#else
#define EVENTS_CAPTURE_SYMBOL "events_capture_unit"
#endif
static void __attribute__((naked,used)) events_capture(void)
{
    __asm__ volatile("pushl 0x10(%ebp)\n\tpushl 16(%esp)\n\tpushl 16(%esp)\n\tpushl 16(%esp)\n\t"
                     "pushl %ecx\n\tcall " EVENTS_CAPTURE_SYMBOL "\n\taddl $20, %esp\n\tretl $12");
}
/* Placement wrapper, rather than named-other-player popup: covers own and unnamed beacons too.
 * notify=0 rebuilds existing markers on initialization; those are not fresh events. */
typedef void (THISCALL *events_flare_fn)(void *, int);
static events_flare_fn events_flare_original;
static void events_flare_after(u8 *f, int fresh, int notify)
{
    if (fresh && notify && readable(f,0x28) && *(u32 *)(f+0x24)) {
        char detail[128]; events_wstring((u32 *)(f+0x20),detail,sizeof detail);
        events_message(EQ_BEACON,detail,(float *)(f+0xC));
    }
}
static void THISCALL events_flare(void *item, int notify)
{
    u8 *f = item;
    int fresh = readable(f,0x28) && !*(u32 *)(f+0x24);
    events_flare_original(item,notify);
    WG_GUARD(WF_EVENTS) { events_flare_after(f,fresh,notify); }
}
typedef void (THISCALL *events_key_fn)(void *, void *);
typedef int (THISCALL *events_flare_sound_fn)(void *, const char *);
typedef void (THISCALL *events_position_fn)(void *, const float *, int);
typedef int (THISCALL *events_hq_fn)(void *, void *, void *, void *, void *, int, void *);
static events_key_fn events_key_original;
static events_position_fn events_no_position_original;
static fn_void events_space_original;
static void THISCALL events_silent_key(void *manager, void *key)
{ if (!g_events_active) events_key_original(manager,key); }
static int THISCALL events_silent_flare(void *manager, const char *key)
{ return g_events_active ? 0 : ((events_flare_sound_fn)0xBB3EE0)(manager,key); }
static void THISCALL events_no_position(void *manager, const float *pos, int type)
{ if (!g_events_active) events_no_position_original(manager,pos,type); }
static int THISCALL events_no_hq(void *manager, void *a, void *b, void *c, void *d, int e, void *f)
{ return g_events_active ? 0 : ((events_hq_fn)0xA954B0)(manager,a,b,c,d,e,f); }

/* The same camera operation Space uses, without appending/pruning the stock history.
 * Descriptor +0x28 takes an 8-byte optional<float> result followed by the saved vec3. */
static int events_navigate(u32 revision)
{
    float pos[3]; int located = 0;
    events_lock();
    const eq_event *e = eq_find(&g_events,revision);
    if (e && e->located) { memcpy(pos,e->position,12); located = 1; }
    events_unlock();
    if (!located) return 0;
    u8 *descriptor = camera_space_descriptor();
    if (!descriptor) return 0;
    u32 result[2] = {0,0};
    typedef void *(THISCALL *camera_fn)(void *, u32 *, const float *);
    ((camera_fn)0x9AABD0)(descriptor,result,pos);
    return (result[0]&255) != 0;
}
static void events_space_run(void)
{
    u8 *input = *(u8 **)0x201C078;
    if (readable(input,0x46) && input[0x45]) return; /* native Trigg's input-mode guard */
    u32 revision = 0;
    events_lock();
    for (u32 i = 0; i < g_events.count; i++) if (g_events.row[i].located) {
        revision = g_events.row[i].revision; break;
    }
    events_unlock();
    if (revision) events_navigate(revision);
}
static void THISCALL events_space(void *history)
{
    if (!g_events_active) { events_space_original(history); return; }
    WG_GUARD(WF_EVENTS) { events_space_run(); }
}
/* Play the selected stock stream through its existing audio instance, bypassing BOTH legacy
 * gates. Never modify the shared sound descriptor or a simulation object. Runs on UI only. */
static int events_stock_sound(u32 cue)
{
    if (!cue || cue >= ES_WAV) return 0;
    u8 *hud = ((fn_ptr)0xBB7F70)(0);
    u8 *sound = readable(hud,0x74) ? *(u8 **)(hud+0x70) : 0;
    if (!readable(sound,0x14)) return 0;
    u32 n = *(u32 *)(sound+0xC)&0x7FFFFFF;
    u32 *pairs = *(u32 **)(sound+0x10);
    if (n > 64 || !readable(pairs,n*8)) return 0;
    for (u32 i = 0; i < n; i++) {
        char key[64]; events_string(pairs+i*2,key,sizeof key);
        if (!same_text(key,es_descriptors[cue])) continue;
        u8 *desc = (u8 *)pairs[i*2+1];
        void *asset = readable(desc,0x10) ? *(void **)(desc+0xC) : 0;
        if (!asset) return 0;
        typedef void *(THISCALL *audio_instance_fn)(void *, int);
        typedef void (THISCALL *audio_play_fn)(void *, int, int, int);
        void *instance = ((audio_instance_fn)0x6C15B0)(asset,0);
        if (!instance) return 0;
        ((audio_play_fn)0x6D3390)(instance,-1,1,-1);
        return 1;
    }
    return 0;
}
static void events_play_sound(u32 kind, const es_sound *sound)
{
    const char *file = sound->cue == ES_WAV ? es_pick(sound) : 0;
    int played = file ? es_play_wav(file) : events_stock_sound(sound->cue);
    if (!played && !(g_events_sound_warned & EQ_BIT(kind))) {
        g_events_sound_warned |= EQ_BIT(kind);
        log_s("dui: could not play event sound: "); log_s(eq_keys[kind]);
        if (file) { log_s(" -> "); log_s(file); }
        log_s("\n");
    }
}
/* The game's own camp lookup, the one it picks a side's objective names by (zone_names.h): 1 = PACT. */
#define EVENTS_CAMP 0xB7B160u
static int events_pact(void)
{
    typedef int (THISCALL *camp_fn)(void *);
    u8 *local = events_local(), *data = *(u8 **)0x201E6A0;
    return readable(local,0x60) && readable(data,0xE0) && ((camp_fn)EVENTS_CAMP)(local) == 1;
}
/* Match start/end/result and pings are one-offs: they neither wait for nor restart the cooldown. */
#define EVENTS_ALWAYS_SOUND (EQ_BIT(EQ_BEACON)|EQ_BIT(EQ_MATCH_STARTED)|EQ_BIT(EQ_MATCH_ENDED)| \
                             EQ_BIT(EQ_MATCH_WON)|EQ_BIT(EQ_MATCH_LOST)|EQ_BIT(EQ_MATCH_DRAW))
static void events_audio(void)
{
    if (!g_events_active) return;
    u32 now = GetTickCount();
    events_lock();
    eq_mask pending = g_events_pending;
    g_events_pending = 0; /* cooldown drops cues, never rows; no delayed alarm backlog */
    /* Pings and match start/end always sound: outside the cooldown and priority choice, without restarting it. */
    const es_sound *sounds[EQ_KINDS];
    for (u32 i = 0; i < EQ_KINDS; i++) sounds[i] = pending & EQ_BIT(i) ? g_events_pending_sound[i] : 0;
    events_unlock();
    /* Settle the side before choosing, so a cue silent for this side takes neither priority nor cooldown.
     * The game is only asked when a waiting cue has a PACT voice, and never under the lock. */
    int pact = -1;
    for (u32 i = 0; i < EQ_KINDS; i++) if (sounds[i]) {
        if (sounds[i]->red) {
            if (pact < 0) pact = events_pact();
            if (pact) sounds[i] = sounds[i]->red;
        }
        if (!sounds[i]->cue) pending &= ~EQ_BIT(i);
    }
    eq_mask forced = pending & EVENTS_ALWAYS_SOUND;
    u32 kind = es_choose(pending & ~EVENTS_ALWAYS_SOUND);
    events_lock();
    int play = kind < EQ_KINDS && (!g_events_sounded || now-g_events_sound_tick >= g_events_sound_ms);
    if (play) { g_events_sound_tick = now; g_events_sounded = 1; }
    events_unlock();
    /* A sound file cuts off the one before it: those that must be heard come last. */
    if (play) events_play_sound(kind,sounds[kind]);
    for (u32 i = 0; i < EQ_KINDS; i++) if (forced & EQ_BIT(i)) events_play_sound(i,sounds[i]);
}

/* The lead that wins under the running match's rules, as a fraction; 0 when the score ratio does not decide it. */
static float events_win_margin(void)
{
    /* The campaign's rules (end condition 5) judge against the target score instead. */
    u8 *world = *(u8 **)0x201D318;
    u8 *rules = readable(world,0x40) ? *(u8 **)(world+0x3C) : 0;
    if (!readable(rules,8) || *(u32 *)(rules+4) == 5) return 0;
    float margin = *(const float *)EVENTS_MARGIN; /* the game's PalierVictoireMineure, 0.1 as shipped */
    return margin > 0 && margin < 100 ? margin : 0;
}
/* UI thread, from the rail with the score panel's two totals and score limits; own is the local player's side. */
static void events_score(int own, const int *score, const int *target)
{
    if (!g_events_active || !g_events_score_margin || own < 0 || own > 1) return;
    float margin = events_win_margin();
    if (!margin) return;
    u8 *world = *(u8 **)0x201D318;
    int state = ep_score_state(score[own],score[1-own],margin), previous = EP_DRAW;
    u32 viewer = (u32)events_local();
    events_lock();
    u32 now = events_now();
    events_sync_locked(now,(u32)world,viewer);
    int changed = ep_score_step(&g_events_score,state,ep_score_open(score,target),now,EVENTS_SCORE_HOLD_MS,&previous);
    events_unlock();
    if (!changed) return;
    events_message(state == EP_AHEAD ? EQ_TEAM_WINNING : state == EP_BEHIND ? EQ_ENEMY_WINNING :
                   previous == EP_AHEAD ? EQ_TEAM_WINNING_LOST : EQ_ENEMY_WINNING_LOST,0,0);
}
/* Every opening zone changes hands in the battle's first seconds; those rows stay silent. */
#define EVENTS_OPENING_MS 10000u
#define EVENTS_OPENING_MUTE (EQ_BIT(EQ_OBJECTIVE_SECURED)|EQ_BIT(EQ_OBJECTIVE_LOST)| \
                             EQ_BIT(EQ_OBJECTIVE_ENEMY)|EQ_BIT(EQ_OBJECTIVE_LOST_ENEMY))
/* TUIWargame2CheckerModuleGamePhase's per-frame update (vtable 0x19FF30C slot 1), UI thread. It copies the game phase
 * (1 deployment, 2 battle) to +0x14 and drives the Launch Battle button, so the 1 -> 2 step is the end of deployment.
 * Pending cues play from here and nowhere else: until the battle starts both sides' starting objectives would
 * announce themselves, so every cue but a ping is dropped. For EVENTS_OPENING_MS after that, or after joining a running
 * battle, objectives secured and lost are dropped too, before they can take the cooldown from another cue. */
static void events_phase_run(u8 *module, u32 before)
{
    if (!readable(module,0x1C)) return;
    if (g_events_match_start && before == 1 && *(u32 *)(module+0x14) == 2) events_message(EQ_MATCH_STARTED,0,0);
    int battle = *(u32 *)(module+0x14) >= 2;
    events_lock();
    u32 now = events_now();
    if (battle && before < 2) g_events_battle = now;
    if (!battle) g_events_pending &= EQ_BIT(EQ_BEACON);
    else if (now-g_events_battle < EVENTS_OPENING_MS) g_events_pending &= ~EVENTS_OPENING_MUTE;
    events_unlock();
    events_audio();
}
static void THISCALL events_phase(void *module)
{
    u32 before = 0;
    WG_GUARD(WF_EVENTS) { if (readable(module,0x1C)) before = *(u32 *)((u8 *)module+0x14); }
    events_phase_original(module);
    WG_GUARD(WF_EVENTS) { events_phase_run(module,before); }
}
/* TWorld.apply_fin_de_partie, the end of the match on every client. */
typedef void (THISCALL *events_end_fn)(void *);
static events_end_fn events_end_original;
static void THISCALL events_end(void *world)
{
    WG_GUARD(WF_EVENTS) { if (g_events_match_end) events_message(EQ_MATCH_ENDED,0,0); }
    events_end_original(world);
}

/* The game's end screen grades the match per side: its own lookups for a player's alliance and that alliance's object,
 * then its result rule, so a lead below the draw margin stays a draw here too. */
#define EVENTS_ALLIANCE 0xB79A10u   /* thiscall on a player: the alliance number, -1 for none */
#define EVENTS_SIDE 0xA63350u       /* cdecl(out, alliance number): that alliance's object id, -1 for none */
#define EVENTS_GRADE 0xC15750u      /* TModernWarfareVictoryType: 0 total defeat .. 4 draw .. 8 total victory */
/* winner is an alliance number, -1 for none; reason is the script's end condition. Returns EQ_KINDS where the local
 * player has no side. */
static u32 events_result(int winner, int reason)
{
    typedef int (THISCALL *alliance_fn)(void *);
    typedef u32 *(__attribute__((cdecl)) *side_fn)(u32 *, int);
    typedef int (__attribute__((cdecl)) *grade_fn)(void *, const u32 *, int, const u32 *, int);
    u8 *local = events_local(), *world = *(u8 **)0x201D318;
    if (!readable(local,0x60) || !readable(world,0x40)) return EQ_KINDS;
    int alliance = ((alliance_fn)EVENTS_ALLIANCE)(local);
    if (alliance < 0) return EQ_KINDS;
    u32 ours = ~0u, theirs = ~0u;
    ((side_fn)EVENTS_SIDE)(&ours,alliance);
    ((side_fn)EVENTS_SIDE)(&theirs,winner);
    if (ours == ~0u) return EQ_KINDS;
    /* The third argument marks the side as the local player's. */
    int grade = ((grade_fn)EVENTS_GRADE)(*(void **)0x201D31C,&ours,1,&theirs,reason);
    return grade > 4 ? EQ_MATCH_WON : grade < 4 ? EQ_MATCH_LOST : EQ_MATCH_DRAW;
}
/* TWorld.ShowEndGameScreen(winner, reason), the script call that opens the result screen, UI thread. */
typedef void (THISCALL *events_screen_fn)(void *, int, int);
static events_screen_fn events_screen_original;
static void events_screen_run(int winner, int reason)
{
    if (!g_events_match_end) return;
    u32 kind = events_result(winner,reason);
    if (kind == EQ_KINDS) return;
    events_message(kind,0,0);
    events_audio();   /* now: the HUD update that usually plays cues may have stopped with the match */
}
static void THISCALL events_screen(void *world, int winner, int reason)
{
    WG_GUARD(WF_EVENTS) { events_screen_run(winner,reason); }
    events_screen_original(world,winner,reason);
}

static int install_events(void)
{
    if (!g_events_enabled) { if (!WG_FEATURE_OFF(WF_EVENTS)) log_s("dui: event log off in dui.ini\n"); return 0; }
    /* EVENTS_GUARDS: generated from the unmodified executable; checked by check-events.py. */
    static const wg_fingerprint guards[] = {
        {0xC3E6D0,0x530,0x7EE4E959u}, /* capture frame +10 and both notification call sites */
        {0x5A4030,0x185,0x03BE612Bu}, /* world-to-clip matrix and native frustum */
        {0x535530,0x260,0xE12E4FEDu}, /* clip convention */
        {0x47DBD0,0x28,0x336BFB2Fu}, /* native normalized frustum bounds */
        {0x193D820,0x10,0x39F0FFE5u},
        {0x193D4E0,0x10,0x8A97F865u},
        {0x19444EC,0x40,0xA5958296u}, /* camera layouts */
        {0x195A6F0,0x40,0x4B20B20Eu},
        {0xBFEDE0,0x478,0x0A8DADC6u},
        {0xAB0120,0x30,0x1A3A808Bu},
        {0xC173D0,0x66,0x6F3635F9u},
        {0xA635C0,0x1F,0x099EC715u}, {0xA635E0,0x37,0xC8BAA75Du},
        {0xBBD9D0,0xD3,0xA5326243u},
        {0xBC4B90,0x57,0x4588A3C8u},
        {0x958970,0x2F,0x34ECBB77u},
        {0x6C15B0,0x30,0x5949CF33u},
        {0x6D3390,0x30,0xB068B327u},
        {0xBFC930,0xB0,0x1FE083FAu},
        {0xA95120,0x80,0xA809F48Bu},
        {0xA951A0,0x1B8,0xDF716F94u}, {0xAFD2A0,0x3E,0x913A07DCu}, {0xB16650,0x12,0x8B04DA16u},
        {0xC95040,0x821,0x2C06D514u},
        {0xA93410,0x47,0xAEF71ACBu},
        {0xAA6650,0x2A3,0x1C643AB4u},
        {0xA953F0,0xBE,0x981F606Eu},
        {0xBAE530,0x3B,0xD9C14378u},
        {0x99E5B0,0x197,0x19E681CFu},
        {0xA94C10,0xD0,0x1A2DC504u},
        {0xA94EB0,0xD0,0xB4292FA9u},
        {0xB00700,0x40,0x9A151F3Eu},
        {0xB00690,0x40,0x8EFEA9BDu},
        {0xB9C370,0x119,0xADBEF40Bu},
        {0xC52DE0,0x8,0xAEF4CDF9u},
        {0x70AC20,0x60,0xA80CEEF7u},
        {0xBB7F70,0x30,0x8EA9FF17u},
        {0x9AABD0,0x151,0x45D0E34Au},
        {0xAD65A0,0x10C,0x259A8F5Au},
        {0x520290,0x19,0x0EB2264Eu},
        {0x19873E8,0x2C,0x80C2781Au},
        {0xAD4C30,0x10A,0x383EBF5Du},
        {0x11BC990,0x7F,0x7F8D2859u},
        {0x19FF30C,0x8,0x08A46D27u},
        {0xBAE920,0x6B,0x2F14F1F9u},
        {0xBB6980,0x128,0x7A086E23u}, /* result screen: winner and reason */
        {0xB79A10,0xCD,0x033B9202u}, /* player's alliance number */
        {0xA63350,0x106,0x82174223u}, /* alliance number to object id */
        {0xC15750,0x12A,0x72E1C979u},
        {0xC17840,0x244,0x70AA7A31u},
        {0xB91E40,0x3C,0x8AAE45DEu},
        {0xB7B160,0xCC,0xDB571687u}, /* local camp, for the PACT voice */
        {0xBC5A00,0x1CC,0x91044347u}, /* capture evaluation: the contested flag (income.h patches elsewhere in it) */
        {0xBDB367,0xA,0x79DA2D63u}, /* its one call */
    };
    if (!images_match(guards,sizeof guards/sizeof guards[0])) {
        log_s("dui: event log disabled (build/layout fingerprint mismatch)\n"); return 0;
    }
    /* Allocate trampoline storage BEFORE mutating anything. All hook prefixes below are
     * whole position-independent instructions, including the unusual aligned flare prologue. */
    if (!hook_room(12)) return 0;
    static const u8 popup[] = {0x83,0xEC,0x08,0x56,0x57};
    static const u8 callback[] = {0x55,0x8B,0xEC,0x6A,0xFF};
    static const u8 batch[] = {0x55,0x8D,0x6C,0x24,0x9C};
    static const u8 flare[] = {0x53,0x8B,0xDC,0x83,0xEC,0x08};
    static const u8 sound[] = {0x83,0xEC,0x0C,0x55,0x56};
    static const u8 position[] = {0x56,0x8B,0x71,0x44,0x85,0xF6};
    static const u8 space[] = {0x83,0xEC,0x38,0xA1,0x18,0x17,0xDD,0x01};
    static const u8 end[] = {0x56,0x8B,0x35,0x80,0xBD,0x03,0x02};
    hook(0xBFC930,popup,sizeof popup,events_popup,&events_popup_original);
    hook_replace(0xA95120,callback,sizeof callback,events_damage,&events_damage_original);
    hook(0xA951A0,callback,sizeof callback,events_death,&events_death_original);
    hook(0xBFEDE0,callback,sizeof callback,events_objective,&events_objective_original);
    hook(0xC95040,batch,sizeof batch,events_batch,&events_batch_original);
    patch_call(0xC3EBBE,events_capture); patch_call(0xC3EBEF,events_capture);
    patch_call(EVENTS_EVALUATE_CALL,events_contest);
    hook(0xAA6650,flare,sizeof flare,events_flare,&events_flare_original);
    hook(0xAD4C30,callback,sizeof callback,events_hint,&events_hint_original);
    hook(0xBAE920,end,sizeof end,events_end,&events_end_original);
    hook(0xBB6980,callback,sizeof callback,events_screen,&events_screen_original);
    hook_slot(EVENTS_PHASE_SLOT,EVENTS_PHASE_UPDATE,(void *)events_phase,&events_phase_original);
    hook_replace(0xA953F0,sound,sizeof sound,events_silent_key,&events_key_original);
    hook_replace(0xBAE530,position,sizeof position,events_no_position,&events_no_position_original);
    hook_replace(0x99E5B0,space,sizeof space,events_space,&events_space_original);
    /* The native minimap warnings, removal trails and own-loss effect stay; its Space enqueue is silenced
     * above. Event-specific sound and HQ requests are dropped here. */
    patch_call(0xAA68A0,events_silent_flare);
    patch_call(0xA9530D,events_no_hq);
    patch_call(0xA94C6A,events_no_hq);
    patch_call(0xA94F0A,events_no_hq);
    g_events_active = 1;
    log_s("dui: event log enabled (20 rows, 36 event types, configurable alarms)\n");
    return 1;
}
