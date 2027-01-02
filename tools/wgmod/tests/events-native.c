/* 32-bit engine-boundary regression: real thiscall wrappers against mapped native-address stubs.
 * No Windows game execution: check-events.py separately validates the shipped executable bytes. */
#define _GNU_SOURCE
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <pthread.h>
typedef unsigned int u32;
typedef unsigned char u8;
#define THISCALL __attribute__((thiscall))
#define WINAPI __attribute__((stdcall))
typedef void *(THISCALL *fn_ptr)(void *);
typedef void (THISCALL *fn_void)(void *);
#define WG_HOST_NOGUARD   /* guards run their body once: the asm is i386 (tests/crash-log.c covers it) */
#include "lib/fault_guard.h"
#include "modules/events/event_queue.h"
static int readable(const void *p, u32 n) { (void)n; return (u32)p >= 0x10000; }
static int vt_ptr(const void *p) { return p != 0; }
static u32 slen(const char *s) { return (u32)strlen(s); }
static char log_output[8192];
static void log_s(const char *s) { assert(strlen(log_output)+strlen(s) < sizeof log_output); strcat(log_output,s); }
static char g_dir[260] = "C:\\Games\\Wargame\\";
static u32 GetSystemDirectoryA(char *, u32);
/* The one file whose name has letters beyond ASCII, as the disk has it; any plain name exists unless g_attr says not. */
static u32 g_attr;
static const unsigned short *wide_file;
static int same_wide(const unsigned short *a, const unsigned short *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static u32 GetFileAttributesW(const unsigned short *p)
{
    for (const unsigned short *c = p; *c; c++) if (*c > 126) return wide_file && same_wide(p,wide_file) ? 0x20 : 0xFFFFFFFFu;
    return g_attr;
}
/* UTF-8 up to three bytes, refused when malformed, or an ANSI code page with Cyrillic from C0 up (1251). */
static int MultiByteToWideChar(u32 page, u32 flags, const char *text, int n, unsigned short *out, int cap)
{
    const u8 *s = (const u8 *)text, *end = s+(n < 0 ? strlen(text)+1 : (u32)n);
    int count = 0;
    assert(page == 65001 ? flags == 8 : !page && !flags);
    while (s < end) {
        u32 c = *s++;
        if (page && c >= 0x80) {
            u32 more = c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : 0;
            if (!more) return 0;
            c &= more == 1 ? 31 : 15;
            while (more--) { if (s == end || (*s & 0xC0) != 0x80) return 0; c = c << 6 | (*s++ & 63); }
        } else if (c >= 0xC0) c += 0x410-0xC0;
        if (count == cap) return 0;
        out[count++] = (unsigned short)c;
    }
    return count;
}
static void *LoadLibraryA(const char *);
static void *GetProcAddress(void *, const char *);
static void *VirtualAlloc(void *p, u32 n, u32 a, u32 b) { (void)p; (void)a; (void)b; return malloc(n); }
static int VirtualProtect(void *p, u32 n, u32 a, u32 *old) { (void)p; (void)n; (void)a; *old = 0x40; return 1; }
static void *GetCurrentProcess(void) { return 0; }
static int FlushInstructionCache(void *p, void *a, u32 n) { (void)p; (void)a; (void)n; return 1; }
static u32 wall_tick = 1000;
static u32 GetTickCount(void) { return wall_tick; }
typedef struct { u32 at, n, hash; } wg_fingerprint;
static int images_match(const wg_fingerprint *guards, u32 n) { (void)guards; (void)n; return 0; }
static void patch_bytes(u32 at, const u8 *v, u32 n) { memcpy((void *)at,v,n); }
static void patch_u32(u32 at, u32 v) { *(u32 *)at = v; }
static void patch_call(u32 at, void *to) { patch_u32(at+1,(u32)to-at-5); }
static int hook(u32 at, const u8 *b, u32 n, void *to, void *next) { (void)at; (void)b; (void)n; memcpy(next,&to,4); return 1; }
static int hook_replace(u32 at, const u8 *b, u32 n, void *to, void *next) { return hook(at,b,n,to,next); }
static int hook_slot(u32 at, u32 native, void *to, void *next) { memcpy((void *)at,&to,4); memcpy(next,&native,4); return 1; }
static int hook_room(u32 n) { (void)n; return 1; }
enum { WH_HUD_GONE, WH_HUD_DRAW, WH_SCORE };
static void handler_add(u32 list, u32 feature, int place, void *call) { (void)list; (void)feature; (void)place; (void)call; }
static int config_mode;
static const char *sound_values[EQ_KINDS], *red_values[EQ_KINDS];
static struct { const char *section, *key, *value; } objective_values[256];
static u32 objective_value_count;
static int sections_truncated;
static u32 GetPrivateProfileStringA(const char *section, const char *key, const char *fallback,
                                    char *out, u32 cap, const char *path)
{
    (void)path;
    if (!section) {
        assert(!key);
        memset(out,0,cap);
        if (sections_truncated) return cap-2;
        u32 n = 0;
        for (u32 i = 0; i < objective_value_count; i++) {
            int duplicate = 0;
            for (u32 j = 0; j < i; j++)
                if (!strcmp(objective_values[i].section,objective_values[j].section)) duplicate = 1;
            if (duplicate) continue;
            u32 len = strlen(objective_values[i].section)+1;
            if (n+len >= cap) return cap-2;
            memcpy(out+n,objective_values[i].section,len); n += len;
        }
        return n;
    }
    const char *value = fallback;
    if (!strcmp(section,"event_sounds")) {
        for (u32 i = 0; i < EQ_KINDS; i++) {
            u32 len = strlen(eq_keys[i]);
            if (!strcmp(key,eq_keys[i]))
                value = sound_values[i] ? sound_values[i] : (i == EQ_DESTROYED ? "1" : "0");
            else if (!strncmp(key,eq_keys[i],len) && !strcmp(key+len,"_red") && red_values[i])
                value = red_values[i];
        }
    } else for (u32 i = 0; i < objective_value_count; i++) {
        if (!strcmp(section,objective_values[i].section) && !strcmp(key,objective_values[i].key))
            value = objective_values[i].value;
    }
    eq_copy(out,value,cap);
    return strlen(out);
}
static u32 GetPrivateProfileIntA(const char *section, const char *key, int fallback, const char *path)
{
    (void)path;
    assert(strcmp(section,"event_sounds")); /* Cues must be read as strings. */
    if (config_mode == 1) {
        if (!strcmp(key,"merge_ms")) return 25000;
        if (!strcmp(key,"damage_threshold")) return 3;
        if (!strcmp(key,"suppression_threshold")) return 125;
        if (!strcmp(key,"threshold_window_ms")) return 2000;
        if (!strcmp(key,"offscreen_only")) return 0;
    }
    if (config_mode == 2) {
        if (!strcmp(key,"damage_threshold") || !strcmp(key,"suppression_threshold")) return ~0u;
        if (!strcmp(key,"threshold_window_ms")) return 0;
    }
    if (config_mode == 3) {
        if (!strcmp(key,"merge_ms") || !strcmp(key,"damage_threshold") || !strcmp(key,"suppression_threshold")) return 0;
        if (!strcmp(key,"threshold_window_ms")) return 1;
    }
    if (!strcmp(key,"merge_ms")) return 999999; /* invalid setting falls back */
    return (u32)fallback;
}
static int g_rail_redraw = 1;
static void screen_log(const u32 size[2]) { (void)size; }
#include "modules/events/events.h"

static u8 local[0x60], ally[0x60], manager[0x50], unit[0x100], module[0x240];
static u8 spatial[0x40] __attribute__((aligned(4))), descriptor[0x70], world[0x100];
static u8 hud[0x80], history[0x50], cam_descriptor[0x40], zones[0x20], zone[0xF8];
static u8 controller[0x74], scene[0x74], view_camera[0x50];
static u8 name_node[0x24], zone_node[0x24], beacon_node[0x24];
static u8 *current_local = local;
static u32 unit_vt[2];
static int names, released, camera_calls, audio_calls, batch_calls, flare_calls;
static u32 last_cue;
static float camera_pos[3];
static u8 sound_manager[0x20], sound_desc[ES_WAV-1][0x18], sound_node[ES_WAV-1][0x24];
static u8 assets[ES_WAV][4], audio[4];
static u32 sound_pairs[(ES_WAV-1)*2];
static int wav_calls, wav_fail, library_fail, proc_fail, system_dir_fail, library_calls, proc_calls;
static char last_wav[ES_PATH];
static u32 GetSystemDirectoryA(char *out, u32 cap)
{
    if (system_dir_fail) return cap;
    eq_copy(out,"C:\\Windows\\System32",cap); return strlen(out);
}
static void *LoadLibraryA(const char *path)
{
    assert(!g_events_lock && !strcmp(path,"C:\\Windows\\System32\\winmm.dll"));
    library_calls++; return library_fail ? 0 : (void *)1;
}
static int WINAPI play_wav(const unsigned short *path, void *module, u32 flags)
{
    assert(!g_events_lock && !module && flags == 0x00020003);
    u32 n = 0;
    do last_wav[n] = path[n] > 126 ? '~' : (char)path[n]; while (path[n++]);
    wav_calls++; return !wav_fail;
}
static void *GetProcAddress(void *module, const char *name)
{
    assert(module == (void *)1 && !strcmp(name,"PlaySoundW"));
    proc_calls++; return proc_fail ? 0 : play_wav;
}
static void string_ref(u8 *node, const char *s)
{
    memset(node,0,0x24);
    u32 len = (u32)strlen(s);
    *(u32 *)(node+0x1C) = len;
    *(u32 *)(node+0x20) = len < 16 ? 15 : len;
    if (len < 16) memcpy(node+0xC,s,len+1); else *(const char **)(node+0xC) = s;
}
/* Wide variant: UTF-16 units, inline below capacity 8. */
static unsigned short wide_heap[16][64];
static u32 wide_heap_next;
static void wstring_ref(u8 *node, const unsigned short *s)
{
    memset(node,0,0x24);
    u32 len = 0; while (s[len]) len++;
    *(u32 *)(node+0x1C) = len;
    *(u32 *)(node+0x20) = len < 8 ? 7 : len;
    if (len < 8) memcpy(node+0xC,s,(len+1)*2);
    else {
        unsigned short *heap = wide_heap[wide_heap_next++ % 16];
        assert(len < 64); memcpy(heap,s,(len+1)*2); *(unsigned short **)(node+0xC) = heap;
    }
}
/* Names the game hands over as wide strings, spelled here as Latin-1. */
static void name_ref(u8 *node, const char *s)
{
    unsigned short w[64]; u32 n = 0;
    for (; s[n] && n < 63; n++) w[n] = (u8)s[n];
    w[n] = 0; wstring_ref(node,w);
}
static void map_function(u32 address, void *target)
{
    *(u8 *)address = 0xE9;
    *(u32 *)(address+1) = (u32)target-address-5;
}
static void *THISCALL local_player(void *game) { (void)game; return current_local; }
static int camp, camp_calls;
static int THISCALL local_camp(void *team) { assert(!g_events_lock && team == current_local); camp_calls++; return camp; }
static void *THISCALL deref(void *ref) { return *(void **)ref; }
static void *THISCALL module_unit(void *m) { return *(void **)((u8 *)m+8); }
static void *THISCALL unit_descriptor(void *u) { assert(u == unit+0x58); return descriptor; }
static void *THISCALL unit_name(void *d, u32 *out, int a, int b, u32 *empty)
{
    assert(d == descriptor && a == 0 && b == 0 && !*empty);
    *out = (u32)name_node; names++; return out;
}
static void THISCALL release(void *ref) { *(u32 *)ref = 0; released++; }
static void *THISCALL get_hud(void *ignored) { (void)ignored; return hud; }
static void *THISCALL camera(void *desc, u32 *out, const float *pos)
{
    assert(desc == cam_descriptor);
    memcpy(camera_pos,pos,12); camera_calls++; out[0] = 1; return out;
}
static void *THISCALL get_zones(void *w) { assert(w == world); return zones; }
static void *THISCALL get_zone(void *z, u32 id) { assert(z == zones && (id == 42 || id == 43)); return zone; }
/* Player 1 is local, 3 an ally; 2 and 4 are the enemy's. */
static int hostile(int a, int b) { assert(a == 1 && b >= 0); return b == 2 || b == 4; }
static int allied(int a, int b) { assert(a == 1 && b >= 0); return b == 1 || b == 3; }
static int evaluations, next_contested;
static u8 *next_owner;
static void evaluate(void) { assert(!g_events_lock); zone[0xA4] = (u8)next_contested; *(u8 **)(zone+0xD0) = next_owner; evaluations++; }
static void *THISCALL audio_instance(void *a, int mode)
{
    assert(!g_events_lock && mode == 0);
    last_cue = 0;
    for (u32 i = 1; i < ES_WAV; i++) if (a == assets[i]) last_cue = i;
    assert(last_cue); return audio;
}
static void THISCALL audio_play(void *a, int x, int y, int z)
{ assert(!g_events_lock && a == audio && x == -1 && y == 1 && z == -1); audio_calls++; }
static float next_damage;
static void THISCALL apply_batch(void *m, void *batch, void *effects)
{
    assert(m == module && !effects); batch_calls++;
    *(float *)((u8 *)m+0x190) += *(float *)batch;
    *(float *)((u8 *)m+0x19C) += next_damage; next_damage = 0;
}
/* Exercise the capture bridge with the native caller's unit at ebp+10. */
static void __attribute__((naked,noinline)) capture_call(void *mgr, float *pos, u32 *kind, u32 *ref, u8 *target)
{
    __asm__ volatile("pushl %ebp\n\tsubl $32, %esp\n\tmovl %esp, %ebp\n\t"
        "movl 56(%ebp), %eax\n\tmovl %eax, 16(%ebp)\n\t"
        "pushl 52(%ebp)\n\tpushl 48(%ebp)\n\tpushl 44(%ebp)\n\tmovl 40(%ebp), %ecx\n\t"
        "call events_capture\n\taddl $32, %esp\n\tpopl %ebp\n\tretl");
}
/* Native popup paths that must still run behind the collectors. */
static int popup_calls, death_calls, objective_calls, capture_calls;
static void THISCALL show_popup(void *mgr, const u32 *kind, const u32 *ref)
{ assert(!g_events_lock && mgr && kind && ref); popup_calls++; }
static int hint_calls;
static void THISCALL show_hint(void *mgr, const u32 *token, float duration, const u32 *name, u32 flag)
{ assert(!g_events_lock && mgr && token && duration == 5 && name && flag == 1); hint_calls++; }
static void THISCALL native_death(void *mgr, void *event) { assert(!g_events_lock && mgr && event); death_calls++; }
static void THISCALL native_objective(void *mgr, void *event) { assert(!g_events_lock && mgr && event); objective_calls++; }
static void THISCALL native_capture(void *mgr, const float *pos, const u32 *kind, const u32 *ref)
{ assert(!g_events_lock && mgr && pos && kind); (void)ref; capture_calls++; }
/* Alliance n's object id is 100+n. The grade stub stands in for the game's rule: a side that is not the winner lost,
 * the winner's lead may be too small to count, and no winner is a draw. */
static int local_alliance, narrow_lead, screen_calls, screen_winner, screen_reason;
static int THISCALL alliance_of(void *player) { assert(!g_events_lock && player == current_local); return local_alliance; }
static u32 *side_of(u32 *out, int alliance) { *out = alliance < 0 ? ~0u : 100u+(u32)alliance; return out; }
static int grade_of(void *game, const u32 *ours, int own, const u32 *winner, int reason)
{
    assert(!g_events_lock && game == world && own == 1 && reason == 4);
    if (*winner == ~0u || narrow_lead) return 4;
    return *ours == *winner ? 7 : 1;
}
static void THISCALL native_screen(void *w, int winner, int reason)
{ assert(!g_events_lock && w == world); screen_calls++; screen_winner = winner; screen_reason = reason; }
static int phase_updates, end_calls;
static u32 next_phase;
static void THISCALL native_phase(void *m) { assert(!g_events_lock); *(u32 *)((u8 *)m+0x14) = next_phase; phase_updates++; }
static void THISCALL native_end(void *w) { assert(!g_events_lock && w); end_calls++; }
static void THISCALL place_flare(void *item, int notify)
{ (void)notify; *(u32 *)((u8 *)item+0x24) = 1; flare_calls++; }
static void fixture(void)
{
    void *p = mmap((void *)0x400000,0x1F00000,PROT_READ|PROT_WRITE|PROT_EXEC,
                   MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
    assert(p == (void *)0x400000);
    map_function(0x70AC20,local_player); map_function(0xB00700,deref); map_function(0xB00690,deref);
    map_function(0xC52DE0,module_unit); map_function(0xB9C370,unit_name); map_function(0x4F92A0,release);
    map_function(0xBB7F70,get_hud); map_function(0x9AABD0,camera); map_function(0xAB0120,get_zones);
    map_function(0xC173D0,get_zone); map_function(0xA635E0,hostile); map_function(0xA635C0,allied);
    map_function(0x6C15B0,audio_instance); map_function(0x6D3390,audio_play);
    map_function(EVENTS_CAMP,local_camp); map_function(EVENTS_EVALUATE,evaluate);
    map_function(EVENTS_ALLIANCE,alliance_of); map_function(EVENTS_SIDE,side_of); map_function(EVENTS_GRADE,grade_of);
    static u8 camp_data[0xE0]; *(void **)0x201E6A0 = camp_data;
    map_function(0xA93410,native_capture);
    *(void **)0x201D318 = world; *(void **)0x201D31C = world;
    *(int *)(local+0x5C) = 1;
    *(void **)(manager+8) = local; *(void **)(unit+0x24) = local; *(void **)(module+8) = unit;
    *(u32 *)(unit+0x20) = 41;
    *(float *)(module+0x194) = 100;
    *(void **)(unit+0xE4) = spatial;
    float pos[3] = {100,200,30}; memcpy(spatial+0x30,pos,12);
    unit_vt[1] = (u32)unit_descriptor; *(void **)(unit+0x58) = unit_vt;
    *(void **)(hud+0x44) = history; *(void **)(history+0xC) = cam_descriptor;
    *(u32 *)cam_descriptor = 0x19873E8;
    *(void **)(cam_descriptor+0x2C) = controller; *(void **)(controller+0x60) = scene;
    *(void **)(controller+0x70) = view_camera; *(u32 *)view_camera = 0x195A6F0;
    float matrix[16] = {.001f,0,0,0, 0,.001f,0,0, 0,0,.001f,0, 0,0,0,1};
    memcpy(view_camera+0x10,matrix,sizeof matrix);
    *(u32 *)zone = 0x19ABE54; *(u32 *)(zones+4) = 2;
    *(float *)(zone+0x1C) = 1200; *(float *)(zone+0x20) = 1400;
    *(u32 *)(zone+0x50) = *(u32 *)(zone+0x78) = *(u32 *)(zone+0xA0) = 1;
    name_ref(name_node,"Leopard 2"); name_ref(zone_node,"ALPHA"); { static const unsigned short n[] = {'I','v','a','n',0}; wstring_ref(beacon_node,n); }
    *(u32 *)(zone+0xDC) = (u32)zone_node;
    for (u32 i = 1; i < ES_WAV; i++) {
        static const char *const shipped_keys[] = {
            "akcnow_damaged_unit", "akcnow_destroyed_unit", "akcnow_zone_secured_by_player",
            "akcnow_zone_lost", "akcnow_zone_secured_by_enemy", "acknow_supply_captured_by_enemy",
            "fumigene", "acknow_aerialcorridor_lost", "acknow_maritimecorridor_lost"
        };
        string_ref(sound_node[i-1],shipped_keys[i-1]);
        sound_pairs[(i-1)*2] = (u32)sound_node[i-1];
        sound_pairs[(i-1)*2+1] = (u32)sound_desc[i-1];
        *(void **)(sound_desc[i-1]+0xC) = assets[i];
    }
    *(u32 *)(sound_manager+0xC) = ES_WAV-1; *(void **)(sound_manager+0x10) = sound_pairs;
    *(void **)(hud+0x70) = sound_manager;
    events_batch_original = apply_batch; events_flare_original = place_flare;
    events_popup_original = show_popup; events_death_original = native_death;
    events_hint_original = show_hint;
    events_objective_original = native_objective;
    g_events_active = 1;
}
static u32 clock_time;
static void clear(void)
{
    events_reset();
    *(float *)(world+0x98) = ++clock_time;
    memset(g_events_sound,0,sizeof g_events_sound);
    g_objective_override_count = 0;
    g_events_merge_ms = 15000; g_events_sound_ms = 1500;
    g_events_damage_min = g_events_suppression_min = 0; g_events_hit_ms = 6000; g_events_offscreen = 0;
}
static void *producer(void *arg)
{
    u32 kind = (u32)arg;
    for (int i = 0; i < 1000; i++) events_message(kind,"Concurrent",0);
    return 0;
}
static void config_checks(void)
{
    config_mode = 1; events_config("mock.ini");
    assert(g_events_merge_ms == 25000 && g_events_damage_min == 3 && g_events_suppression_min == 125);
    assert(g_events_hit_ms == 2000 && !g_events_offscreen);
    config_mode = 2; events_config("mock.ini");
    assert(g_events_merge_ms == 15000 && g_events_damage_min == 2 && g_events_suppression_min == 200);
    assert(g_events_hit_ms == 6000 && g_events_offscreen);
    config_mode = 3; events_config("mock.ini");
    assert(!g_events_merge_ms && !g_events_damage_min && !g_events_suppression_min && g_events_hit_ms == 1);
    config_mode = 0;
}
static void objective_setting(const char *section, const char *key, const char *value)
{
    assert(objective_value_count < sizeof objective_values/sizeof *objective_values);
    objective_values[objective_value_count].section = section;
    objective_values[objective_value_count].key = key;
    objective_values[objective_value_count++].value = value;
}
static void objective_change(int owner, int previous, u32 id)
{
    u32 zid[] = {0,0x203C020,id}, team[] = {0,0x203C021,(u32)owner}, prev[] = {0,0x203C022,(u32)previous};
    u32 *fields[] = {zid,team,prev}; u8 event[0x84] = {0};
    *(void **)(event+0x7C) = fields; *(u32 *)(event+0x80) = 3;
    events_objective(manager,event);
}
static void objective_checks(void)
{
    clear();
    objective_setting("ObJeCtIvE:alpha","objective_secured_text","Sector captured");
    objective_setting("ObJeCtIvE:alpha","objective_secured_sound","sounds/alpha-captured.wav");
    objective_setting("ObJeCtIvE:alpha","objective_lost_text","Alpha uncaptured");
    objective_setting("ObJeCtIvE:alpha","objective_lost_sound","sounds/alpha-lost.wav");
    objective_setting("ObJeCtIvE:alpha","objective_secured_by_enemy_text","Enemy holds Alpha");
    objective_setting("ObJeCtIvE:alpha","objective_secured_by_enemy_sound","0");
    objective_setting("ObJeCtIvE:alpha","air_corridor_lost_sound","native");
    objective_setting("ObJeCtIvE:alpha","naval_corridor_secured_text","Alpha sea route open");
    objective_setting("objective:BRAVO","objective_secured_text","Sector captured");
    objective_setting("objective:BRAVO","objective_secured_sound","sounds/bravo-captured.wav");
    objective_setting("objective:BRAVO","unit_destroyed_sound","1"); /* Unsupported kind ignored. */
    sound_values[EQ_OBJECTIVE_SECURED] = sound_values[EQ_OBJECTIVE_LOST] = "native";
    sound_values[EQ_OBJECTIVE_ENEMY] = sound_values[EQ_NAVAL_SECURED] = "native";
    events_config("mock.ini"); g_events_sound_ms = 0;
    assert(g_objective_override_count == 6 && !eo_find(EQ_DESTROYED,"BRAVO"));
    *(u32 *)(zone+0x50) = *(u32 *)(zone+0x78) = *(u32 *)(zone+0xA0) = 0;
    int before = wav_calls;
    objective_change(1,-1,42); events_audio();
    assert(wav_calls == before+1 && strstr(last_wav,"alpha-captured.wav"));
    assert(!strcmp(g_events.row[0].text,"Sector captured") && g_events.row[0].subject == 43);
    u32 pressed = g_events.row[0].revision;
    objective_change(1,-1,42); events_audio();
    assert(wav_calls == before+1 && g_events.row[0].count == 2 && !events_navigate(pressed));
    assert(events_navigate(g_events.row[0].revision) && camera_pos[0] == 1200);
    objective_change(-1,1,42); events_audio();
    assert(!strcmp(g_events.row[0].text,"Alpha uncaptured") && g_events.row[0].count == 1);
    assert(g_events.count == 1 && strstr(last_wav,"alpha-lost.wav"));
    int stock_before = audio_calls;
    objective_change(2,-1,42); events_audio();
    assert(!strcmp(g_events.row[0].text,"Enemy holds Alpha") && audio_calls == stock_before);
    assert(wav_calls == before+2); /* Silent override wins over the native category default. */

    events_reset();
    objective_change(1,-1,42);
    name_ref(zone_node,"BRAVO"); objective_change(1,-1,43); events_audio();
    assert(g_events.count == 2 && g_events.row[0].subject != g_events.row[1].subject);
    assert(!strcmp(g_events.row[0].text,g_events.row[1].text)); /* Same captions still keep zone identity. */
    assert(strstr(last_wav,"bravo-captured.wav")); /* Latest audible same-kind cue retains its own asset. */
    assert(wav_calls == before+3);
    objective_change(-1,1,43); events_audio();
    assert(!strcmp(g_events.row[0].text,"Objective lost: BRAVO") && last_cue == ES_OBJECTIVE_LOST);
    name_ref(zone_node,"CHARLIE"); objective_change(1,-1,43); events_audio();
    assert(!strcmp(g_events.row[0].text,"Objective secured: CHARLIE") && last_cue == ES_OBJECTIVE_SECURED);
    name_ref(zone_node,"ALPHA");
    *(u32 *)(zone+0x50) = *(u32 *)(zone+0x78) = *(u32 *)(zone+0xA0) = 1;
    events_reset(); objective_change(1,-1,42); events_audio();
    assert(!strcmp(g_events.row[0].text,"Alpha sea route open"));
    objective_change(-1,1,42); events_audio();
    assert(!strcmp(g_events.row[1].text,"Air corridor lost: ALPHA"));
    assert(strstr(last_wav,"alpha-lost.wav")); /* Parent loss takes priority over corridor loss. */
    assert(es_parse(&g_events_sound[EQ_SPAWN_LOST],EQ_SPAWN_LOST,"sounds/spawn-lost.wav",g_dir));
    events_reset(); objective_change(1,-1,42); events_audio();
    objective_change(-1,1,42); events_audio();
    assert(strstr(last_wav,"spawn-lost.wav"));
    memset(&g_events_sound[EQ_SPAWN_LOST],0,sizeof g_events_sound[EQ_SPAWN_LOST]);
    events_reset(); events_message(EQ_AIR_LOST,"ALPHA",0); events_audio();
    assert(last_cue == ES_AIR_LOST); /* Sound-only override keeps default text. */
    events_message(EQ_NAVAL_SECURED,"ALPHA",0); events_audio();
    assert(last_cue == ES_ALARM); /* Text-only override inherits its category sound. */

    objective_value_count = 0;
    char too_long[ES_PATH+20]; memset(too_long,'a',sizeof too_long); too_long[sizeof too_long-1] = 0;
    objective_setting("objective:ALPHA","objective_secured_sound",too_long);
    objective_setting("objective:ALPHA","objective_secured_text",too_long);
    objective_setting("objective:ALPHA","objective_lost_sound","");
    objective_setting("objective:ALPHA","objective_lost_text","");
    objective_setting("objective:ALPHA","objective_secured_by_enemy_sound","not-a-sound");
    eo_config("mock.ini");
    const eo_override *o = eo_find(EQ_OBJECTIVE_SECURED,"alpha");
    assert(o && !*o->text && o->has_sound && !o->sound.cue);
    o = eo_find(EQ_OBJECTIVE_LOST,"alpha"); assert(o && !*o->text && o->has_sound && !o->sound.cue);
    o = eo_find(EQ_OBJECTIVE_ENEMY,"alpha"); assert(o && !o->sound.cue);
    assert(strstr(log_output,"objective text too long") && strstr(log_output,"invalid objective sound"));
    /* A full 191-byte caption is accepted without truncation. */
    too_long[EQ_TEXT-1] = 0; objective_values[1].value = too_long; eo_config("mock.ini");
    assert(strlen(eo_find(EQ_OBJECTIVE_SECURED,"alpha")->text) == EQ_TEXT-1);
    sections_truncated = 1; eo_config("mock.ini");
    assert(!g_objective_override_count && strstr(log_output,"INI section list too long"));
    sections_truncated = 0; objective_value_count = 0;
    char long_name[EO_NAME+16]; memset(long_name,'A',sizeof long_name);
    memcpy(long_name,"objective:",10); long_name[sizeof long_name-1] = 0;
    objective_setting(long_name,"objective_secured_sound","native");
    objective_setting("objective:","objective_secured_sound","native");
    eo_config("mock.ini"); assert(!g_objective_override_count);

    objective_value_count = 0;
    char sections[EO_CAPACITY+1][32];
    for (u32 i = 0; i <= EO_CAPACITY; i++) {
        snprintf(sections[i],sizeof sections[i],"objective:ZONE %u",i);
        objective_setting(sections[i],"objective_secured_sound","native");
    }
    eo_config("mock.ini");
    assert(g_objective_override_count == EO_CAPACITY && strstr(log_output,"override limit reached"));
    assert(eo_find(EQ_OBJECTIVE_SECURED,"ZONE 127") && !eo_find(EQ_OBJECTIVE_SECURED,"ZONE 128"));
    objective_value_count = 0; eo_config("mock.ini"); assert(!g_objective_override_count);
    memset(sound_values,0,sizeof sound_values);
}
static void match_checks(void)
{
    static u8 phase[0x1C], rules[0x40];
    map_function(EVENTS_PHASE_UPDATE,native_phase);
    events_end_original = native_end;
    clear();
    /* Off by default: the native updates still run. */
    next_phase = 1; events_phase(phase); next_phase = 2; events_phase(phase); events_end(world);
    assert(phase_updates == 2 && end_calls == 1 && !g_events.count);
    g_events_match_start = g_events_match_end = 1;
    memset(phase,0,sizeof phase); next_phase = 2; events_phase(phase);
    assert(!g_events.count); /* joining a running battle is not a start */
    next_phase = 1; events_phase(phase); assert(!g_events.count);
    g_events_sound[EQ_MATCH_STARTED].cue = g_events_sound[EQ_MATCH_ENDED].cue = ES_ALARM;
    int before = audio_calls;
    next_phase = 2; events_phase(phase);
    assert(g_events.count == 1 && !strcmp(g_events.row[0].text,"Match started") && audio_calls == before+1);
    events_phase(phase); assert(g_events.count == 1);
    events_end(world); events_end(world); /* once per match */
    assert(end_calls == 3 && g_events.count == 2 && !strcmp(g_events.row[0].text,"Match ended"));
    events_phase(phase); assert(audio_calls == before+2); /* sounds without the rail, inside the cooldown */
    g_events_match_start = g_events_match_end = 0;

    /* Deployment keeps the row and drops its cue for good; pings still sound. */
    clear(); g_events_sound[EQ_OBJECTIVE_SECURED].cue = g_events_sound[EQ_BEACON].cue = ES_ALARM;
    before = audio_calls; next_phase = 1;
    events_message(EQ_OBJECTIVE_SECURED,"ALPHA",0); events_phase(phase);
    assert(g_events.count == 1 && audio_calls == before);
    events_message(EQ_BEACON,"ping",0); events_phase(phase); assert(audio_calls == before+1);
    next_phase = 2; events_phase(phase); assert(audio_calls == before+1); /* no backlog */
    /* The battle's first 10 s of game time silence objectives secured and lost, and nothing else. */
    static const u32 opening[] = {EQ_OBJECTIVE_SECURED,EQ_OBJECTIVE_LOST,EQ_OBJECTIVE_ENEMY,EQ_OBJECTIVE_LOST_ENEMY};
    float start = *(float *)(world+0x98);
    for (u32 i = 0; i < 4; i++) {
        g_events_sound[opening[i]].cue = ES_ALARM;
        events_message(opening[i],"BRAVO",0); events_phase(phase);
    }
    assert(audio_calls == before+1 && g_events.row[0].kind == EQ_OBJECTIVE_LOST_ENEMY);
    g_events_sound[EQ_FOB_LOST].cue = ES_ALARM; g_events_sound_ms = 0;
    events_message(EQ_OBJECTIVE_LOST,"CHARLIE",0); events_message(EQ_FOB_LOST,0,0);
    events_phase(phase); assert(audio_calls == before+2);
    *(float *)(world+0x98) = start+9.5f;
    events_message(EQ_OBJECTIVE_SECURED,"DELTA",0); events_phase(phase); assert(audio_calls == before+2);
    *(float *)(world+0x98) = start+10.5f; events_phase(phase); assert(audio_calls == before+2); /* no backlog */
    events_message(EQ_OBJECTIVE_SECURED,"ECHO",0); events_phase(phase); assert(audio_calls == before+3);
    /* Joining a running battle: its objectives arrive at once as well. */
    memset(phase,0,sizeof phase);
    events_message(EQ_OBJECTIVE_SECURED,"FOXTROT",0); events_phase(phase); assert(audio_calls == before+3);

    clear();
    *(void **)(world+0x3C) = rules; *(u32 *)(rules+4) = 1;
    *(float *)MATCH_MARGIN = .1f;
    float now = *(float *)(world+0x98);
    int ahead[2] = {100,200}, level[2] = {200,200}, limit[2] = {800,800}, far[2] = {801,801};
    events_score(1,ahead,limit); assert(!g_events.count);
    *(float *)(world+0x98) = now+119; events_score(1,ahead,limit); assert(!g_events.count);
    *(float *)(world+0x98) = now+121; events_score(1,ahead,limit);
    assert(g_events.count == 1 && g_events.row[0].kind == EQ_TEAM_WINNING);
    events_score(1,level,limit); *(float *)(world+0x98) = now+242; events_score(1,level,limit);
    assert(g_events.count == 2 && g_events.row[0].kind == EQ_TEAM_WINNING_LOST);
    events_score(0,ahead,limit); *(float *)(world+0x98) = now+363; events_score(0,ahead,limit);
    assert(g_events.count == 3 && g_events.row[0].kind == EQ_ENEMY_WINNING);
    events_score(0,level,limit); *(float *)(world+0x98) = now+484; events_score(0,level,limit);
    assert(g_events.count == 4 && g_events.row[0].kind == EQ_ENEMY_WINNING_LOST);
    /* Unknown side, campaign rules and the option switched off report nothing. */
    clear(); now = *(float *)(world+0x98);
    events_score(-1,ahead,limit); *(u32 *)(rules+4) = 5; events_score(1,ahead,limit);
    *(u32 *)(rules+4) = 1; g_events_score_margin = 0; events_score(1,ahead,limit);
    *(float *)(world+0x98) = now+200; events_score(1,ahead,limit);
    assert(!g_events.count);
    g_events_score_margin = 1;
    /* Nobody has a quarter of the limit yet: quiet however long it lasts, then reported as soon as someone has. */
    clear(); now = *(float *)(world+0x98);
    events_score(1,ahead,far); *(float *)(world+0x98) = now+300; events_score(1,ahead,far); assert(!g_events.count);
    events_score(1,ahead,limit); assert(g_events.count == 1 && g_events.row[0].kind == EQ_TEAM_WINNING);
    *(void **)(world+0x3C) = 0;
}
static void sound_checks(void)
{
    static const u32 native[EQ_KINDS] = {
        ES_BEACON, ES_ALARM, ES_ALARM, ES_DESTROYED, ES_OBJECTIVE_SECURED,
        ES_OBJECTIVE_LOST, ES_OBJECTIVE_ENEMY, ES_ALARM, ES_SUPPLY_LOST,
        ES_ALARM, ES_SUPPLY_LOST, ES_ALARM, ES_AIR_LOST, ES_ALARM, ES_NAVAL_LOST,
        ES_ALARM, ES_SUPPLY_LOST, ES_ALARM, ES_ALARM, ES_ALARM, ES_ALARM,
        ES_ALARM, ES_ALARM, ES_ALARM, ES_ALARM, ES_ALARM, ES_ALARM, ES_ALARM, ES_ALARM,
        ES_OBJECTIVE_LOST, ES_ALARM, ES_ALARM, ES_ALARM, ES_ALARM, ES_ALARM, ES_ALARM
    };
    es_sound s;
    for (u32 i = 0; i < EQ_KINDS; i++) {
        assert(es_parse(&s,i,"native",g_dir) && s.cue == native[i]);
        assert(es_parse(&s,EQ_BEACON,eq_keys[i],g_dir) && s.cue == native[i]);
    }
    assert(es_parse(&s,EQ_BEACON,"0",g_dir) && !s.cue);
    assert(es_parse(&s,EQ_BEACON,"",g_dir) && !s.cue);
    assert(es_parse(&s,EQ_BEACON,"1",g_dir) && s.cue == ES_ALARM);
    assert(es_parse(&s,EQ_BEACON," ALARM\t",g_dir) && s.cue == ES_ALARM);
    assert(es_parse(&s,EQ_BEACON," 'NaTiVe' ",g_dir) && s.cue == ES_BEACON);
    assert(es_parse(&s,EQ_BEACON,"OBJECTIVE_LOST",g_dir) && s.cue == ES_OBJECTIVE_LOST);
    assert(es_parse(&s,EQ_BEACON,"sounds/beacon.wav",g_dir) && s.cue == ES_WAV);
    assert(!strcmp(s.path,"C:\\Games\\Wargame\\sounds/beacon.wav"));
    assert(es_parse(&s,EQ_BEACON,"\"sounds/My Beacon.WAV\"",g_dir));
    assert(!strcmp(s.path,"C:\\Games\\Wargame\\sounds/My Beacon.WAV"));
    assert(es_parse(&s,EQ_BEACON,"D:\\Audio\\beacon.wav",g_dir));
    assert(!strcmp(s.path,"D:\\Audio\\beacon.wav"));
    assert(es_parse(&s,EQ_BEACON,"D:/Audio/beacon.wav",g_dir));
    assert(!strcmp(s.path,"D:/Audio/beacon.wav"));
    assert(es_parse(&s,EQ_BEACON,"\\\\server\\share\\beacon.wav",g_dir));
    assert(!strcmp(s.path,"\\\\server\\share\\beacon.wav"));
    const char *invalid[] = {"wat", "2", "sounds/beacon.mp3", "C:beacon.wav", "\\beacon.wav", "/beacon.wav"};
    for (u32 i = 0; i < sizeof invalid/sizeof *invalid; i++) {
        assert(!es_parse(&s,EQ_BEACON,invalid[i],g_dir)); assert(!s.cue && !*s.path);
    }
    char long_path[ES_PATH+10]; memset(long_path,'a',sizeof long_path);
    long_path[sizeof long_path-1] = 0;
    assert(!es_parse(&s,EQ_BEACON,long_path,g_dir) && !s.cue);
    /* Check the exact fully resolved filename boundary, including its terminator. */
    u32 length = ES_PATH-1-strlen(g_dir);
    memcpy(long_path+length-4,".wav",5);
    assert(es_parse(&s,EQ_BEACON,long_path,g_dir) && strlen(s.path) == ES_PATH-1);
    memcpy(long_path+length-3,".wav",5);
    assert(!es_parse(&s,EQ_BEACON,long_path,g_dir) && !s.cue);

    /* Read the new syntax through the actual INI boundary, including truncation. */
    sound_values[EQ_BEACON] = "sounds/beacon.wav";
    sound_values[EQ_OBJECTIVE_SECURED] = "native";
    sound_values[EQ_OBJECTIVE_LOST] = "objective_secured";
    sound_values[EQ_SUPPRESSED] = "invalid";
    sound_values[EQ_DAMAGED] = long_path;
    sound_values[EQ_QUARTER] = "";
    char truncated[ES_PATH+20]; memset(truncated,'a',sizeof truncated);
    memcpy(truncated+sizeof truncated-5,".wav",5);
    sound_values[EQ_HALF] = truncated;
    events_config("mock.ini");
    assert(g_events_sound[EQ_BEACON].cue == ES_WAV);
    assert(!strcmp(g_events_sound[EQ_BEACON].path,"C:\\Games\\Wargame\\sounds/beacon.wav"));
    assert(g_events_sound[EQ_OBJECTIVE_SECURED].cue == ES_OBJECTIVE_SECURED);
    assert(g_events_sound[EQ_OBJECTIVE_LOST].cue == ES_OBJECTIVE_SECURED);
    assert(!g_events_sound[EQ_SUPPRESSED].cue && !g_events_sound[EQ_DAMAGED].cue && !g_events_sound[EQ_QUARTER].cue);
    assert(!g_events_sound[EQ_HALF].cue && strstr(log_output,"invalid event sound (silent): time_half_elapsed"));
    assert(strstr(log_output,"invalid event sound (silent): unit_suppressed"));
    memset(sound_values,0,sizeof sound_values);

    clear(); g_events_sound_ms = 0;
    /* Play every event's native mapping through the real thiscall wrappers. */
    for (u32 i = 0; i < EQ_KINDS; i++) {
        assert(es_parse(&g_events_sound[i],i,"native",g_dir));
        int before = audio_calls;
        events_message(i,"native",0); events_audio();
        assert(audio_calls == before+1 && last_cue == native[i]);
    }
    assert(es_parse(&g_events_sound[EQ_BEACON],EQ_BEACON,"objective_lost",g_dir));
    events_message(EQ_BEACON,"override",0); events_audio(); assert(last_cue == ES_OBJECTIVE_LOST);
    /* The highest-priority enabled event wins, independent of producer/row order. */
    events_message(EQ_DESTROYED,"priority",0);
    events_message(EQ_OBJECTIVE_LOST,"priority",0);
    events_message(EQ_BEACON,"priority",0);
    /* The beacon (its cue is objective_lost here) comes last: a sound file cuts off the one before it. */
    int before = audio_calls; events_audio();
    assert(audio_calls == before+2 && last_cue == ES_OBJECTIVE_LOST && !g_events_pending);
    events_message(EQ_DAMAGED,"priority",0); events_message(EQ_OBJECTIVE_SECURED,"priority",0);
    events_audio(); assert(last_cue == ES_ALARM);
    eq_mask pending = EQ_BIT(EQ_KINDS)-1;
    for (u32 i = 0; i < EQ_KINDS; i++) {
        u32 choice = es_choose(pending); assert(choice < EQ_KINDS && (pending & EQ_BIT(choice)));
        pending &= ~EQ_BIT(choice);
    }
    assert(es_choose(0) == EQ_KINDS);
    /* Missing stock descriptors/assets must fail silently, without another cue. */
    before = audio_calls;
    *(void **)(sound_desc[ES_OBJECTIVE_SECURED-1]+0xC) = 0;
    events_message(EQ_OBJECTIVE_SECURED,"missing asset",0); events_audio();
    assert(audio_calls == before && strstr(log_output,"could not play event sound: objective_secured"));
    *(void **)(sound_desc[ES_OBJECTIVE_SECURED-1]+0xC) = assets[ES_OBJECTIVE_SECURED];
    *(u32 *)(sound_manager+0xC) = 1;
    assert(!events_stock_sound(ES_BEACON) && audio_calls == before);
    *(u32 *)(sound_manager+0xC) = ES_WAV-1;

    clear(); g_events_sound_warned = 0;
    assert(es_parse(&g_events_sound[EQ_BEACON],EQ_BEACON,"sounds/beacon.wav",g_dir));
    g_events_sound[EQ_DESTROYED].cue = ES_DESTROYED;
    events_message(EQ_BEACON,"custom",0); events_message(EQ_DAMAGED,"silent higher priority",0); events_audio();
    assert(wav_calls == 1 && library_calls == 1 && proc_calls == 1);
    assert(!strcmp(last_wav,"C:\\Games\\Wargame\\sounds/beacon.wav"));
    before = audio_calls;
    /* A ping does not start the shared cooldown; the next cue does. */
    events_message(EQ_DESTROYED,"after ping",0); events_audio(); assert(audio_calls == before+1);
    events_message(EQ_DESTROYED,"cooldown",0); events_audio(); assert(audio_calls == before+1);
    wall_tick += 1500; events_audio(); assert(audio_calls == before+1); /* no stale stock sound */
    events_message(EQ_BEACON,"custom",0); events_audio(); assert(wav_calls == 2); /* merged ping */
    events_message(EQ_BEACON,"custom two",0); events_audio(); assert(wav_calls == 3 && library_calls == 1);
    wall_tick += 1500;
    events_message(EQ_BEACON,"custom lower priority",0); events_message(EQ_DESTROYED,"wins",0);
    events_audio(); assert(audio_calls == before+2 && last_cue == ES_DESTROYED && wav_calls == 4);
    wall_tick += 1500; wav_fail = 1;
    events_message(EQ_BEACON,"missing WAV",0); events_audio();
    assert(wav_calls == 5 && audio_calls == before+2);
    assert(strstr(log_output,"could not play event sound: beacon_placed -> C:\\Games\\Wargame\\sounds/beacon.wav"));
    u32 logged = strlen(log_output);
    wall_tick += 1500;
    events_message(EQ_BEACON,"still missing",0); events_audio();
    assert(wav_calls == 6 && strlen(log_output) == logged); /* report once, no default beep */
    wav_fail = 0;
    wall_tick += 1500;
    events_message(EQ_BEACON,"recovered",0); events_audio(); assert(wav_calls == 7);
    /* Optional audio API failures cannot break stock cues or repeatedly reload a DLL. */
    for (int failure = 0; failure < 3; failure++) {
        g_events_wav_loaded = 0; g_events_play_wav = 0;
        system_dir_fail = failure == 0; library_fail = failure == 1; proc_fail = failure == 2;
        assert(!es_play_wav(g_events_sound[EQ_BEACON].path));
        int loads = library_calls;
        assert(!es_play_wav(g_events_sound[EQ_BEACON].path) && library_calls == loads);
        assert(events_stock_sound(ES_ALARM));
    }
    system_dir_fail = library_fail = proc_fail = 0;
    g_events_wav_loaded = 0; g_events_play_wav = 0;
    assert(es_play_wav(g_events_sound[EQ_BEACON].path));
    /* A Russian name ("Дa.wav" with a Cyrillic D) in a Russian folder, dui.ini saved as UTF-8 and as ANSI. */
    {
        static const unsigned short disk[] = {'D',':','\\',0x418,'\\',0x414,'a','.','w','a','v',0};
        char folder[sizeof g_dir];
        es_sound s;
        strcpy(folder,g_dir); strcpy(g_dir,"D:\\\xC8\\");
        wide_file = disk;
        assert(es_parse(&s,EQ_BEACON,"\xD0\x94" "a.wav",g_dir) && es_play_wav(s.path) && !strcmp(last_wav,"D:\\~\\~a.wav"));
        assert(es_parse(&s,EQ_BEACON,"\xC4" "a.wav",g_dir) && es_play_wav(s.path));
        assert(es_parse(&s,EQ_BEACON,"D:\\\xD0\x98\\\xD0\x94" "a.wav",g_dir) && es_play_wav(s.path));
        assert(es_parse(&s,EQ_BEACON,"\xC5" "a.wav",g_dir) && !es_play_wav(s.path));   /* another name: not there */
        strcpy(g_dir,folder); wide_file = 0;
    }
    clear();
    before = audio_calls; int waves = wav_calls;
    events_message(EQ_BEACON,"silent",0); events_audio();
    assert(audio_calls == before && wav_calls == waves && !g_events_pending);
    /* Pings bypass the cooldown and merging, and leave the cooldown for other cues untouched. */
    clear(); g_events_sound_ms = 60000;
    assert(es_parse(&g_events_sound[EQ_BEACON],EQ_BEACON,"native",g_dir));
    assert(es_parse(&g_events_sound[EQ_DAMAGED],EQ_DAMAGED,"alarm",g_dir));
    events_message(EQ_DAMAGED,"cooldown",0); events_audio();
    before = audio_calls;
    for (int i = 0; i < 3; i++) {
        events_message(EQ_BEACON,"same player",0); events_audio();
        assert(audio_calls == before+1+i && last_cue == ES_BEACON);
    }
    assert(g_events.count == 2 && g_events.row[0].count == 3);
    events_message(EQ_DAMAGED,"still cooling",0); events_audio(); assert(audio_calls == before+3);
    g_events_sound_ms = 0;
    events_message(EQ_DAMAGED,"with ping",0); events_message(EQ_BEACON,"with ping",0);
    events_audio(); assert(audio_calls == before+5 && last_cue == ES_BEACON);
}
static void red_voice_checks(void)
{
    g_events_sound_warned = 0; g_events_wav_loaded = 0; g_events_play_wav = 0;
    sound_values[EQ_BEACON] = "sounds/beacon.wav"; red_values[EQ_BEACON] = "sounds/beacon-red.wav";
    sound_values[EQ_DAMAGED] = "alarm"; red_values[EQ_DAMAGED] = "";   /* muted for PACT */
    red_values[EQ_SUPPRESSED] = "alarm";                              /* PACT only */
    red_values[EQ_HALF] = "invalid";
    sound_values[EQ_OBJECTIVE_SECURED] = "native"; red_values[EQ_OBJECTIVE_SECURED] = "objective_lost";
    sound_values[EQ_OBJECTIVE_LOST] = "native";
    events_config("mock.ini");
    assert(g_events_sound[EQ_BEACON].red == &g_events_sound_red[EQ_BEACON]);
    assert(!g_events_sound[EQ_DESTROYED].red && !g_events_sound[EQ_OBJECTIVE_LOST].red);
    assert(strstr(log_output,"invalid event sound (silent): time_half_elapsed_red"));
    events_reset(); g_events_sound_ms = 0;
    for (camp = 0; camp < 2; camp++) {
        events_message(EQ_BEACON,camp ? "pact ping" : "otan ping",0); events_audio();
        assert(strstr(last_wav,camp ? "beacon-red.wav" : "beacon.wav"));
    }
    camp = 1;
    /* A key without a PACT voice never asks the game. */
    int asked = camp_calls, before = audio_calls;
    events_message(EQ_OBJECTIVE_LOST,"one",0); events_audio();
    assert(camp_calls == asked && audio_calls == before+1 && last_cue == ES_OBJECTIVE_LOST);
    events_message(EQ_OBJECTIVE_SECURED,"two",0); events_audio(); assert(last_cue == ES_OBJECTIVE_LOST);
    camp = 0;
    events_message(EQ_OBJECTIVE_SECURED,"three",0); events_audio(); assert(last_cue == ES_OBJECTIVE_SECURED);
    /* A cue silent for this side takes neither priority nor cooldown. */
    events_reset(); g_events_sound_ms = 60000; before = audio_calls;
    events_message(EQ_SUPPRESSED,"otan",0); events_audio(); assert(audio_calls == before);
    camp = 1;
    events_message(EQ_DAMAGED,"pact",0); events_message(EQ_OBJECTIVE_LOST,"four",0); events_audio();
    assert(audio_calls == before+1 && last_cue == ES_OBJECTIVE_LOST);
    events_reset(); before = audio_calls;
    events_message(EQ_SUPPRESSED,"pact",0); events_audio(); assert(audio_calls == before+1 && last_cue == ES_ALARM);

    /* Zone sections: _sound alone plays for both sides; _sound_red alone keeps OTAN on the category. */
    objective_value_count = 0;
    objective_setting("objective:ALPHA","objective_secured_sound","sounds/alpha.wav");
    objective_setting("objective:BRAVO","objective_secured_sound_red","sounds/bravo-red.wav");
    objective_setting("objective:CHARLIE","objective_lost_sound","sounds/charlie.wav");
    objective_setting("objective:CHARLIE","objective_lost_sound_red","sounds/charlie-red.wav");
    eo_config("mock.ini");
    events_reset(); g_events_sound_ms = 0;
    events_message(EQ_OBJECTIVE_SECURED,"ALPHA",0); events_audio(); assert(strstr(last_wav,"alpha.wav"));
    events_message(EQ_OBJECTIVE_SECURED,"BRAVO",0); events_audio(); assert(strstr(last_wav,"bravo-red.wav"));
    events_message(EQ_OBJECTIVE_LOST,"CHARLIE",0); events_audio(); assert(strstr(last_wav,"charlie-red.wav"));
    camp = 0; events_reset();
    events_message(EQ_OBJECTIVE_SECURED,"BRAVO",0); events_audio(); assert(last_cue == ES_OBJECTIVE_SECURED);
    events_message(EQ_OBJECTIVE_LOST,"CHARLIE",0); events_audio(); assert(strstr(last_wav,"charlie.wav"));

    objective_value_count = 0; eo_config("mock.ini");
    memset(sound_values,0,sizeof sound_values); memset(red_values,0,sizeof red_values);
}
static void list_checks(void)
{
    es_sound s;
    /* A list keeps its files in order, with blanks, quotes and empty entries dropped. */
    assert(es_parse(&s,EQ_BEACON," a.wav |\"my b.WAV\"| D:\\c.wav |",g_dir) && s.cue == ES_WAV && s.files == 3);
    const char *file = s.path;
    assert(!strcmp(file,"C:\\Games\\Wargame\\a.wav")); file += strlen(file)+1;
    assert(!strcmp(file,"C:\\Games\\Wargame\\my b.WAV")); file += strlen(file)+1;
    assert(!strcmp(file,"D:\\c.wav"));
    /* What Windows leaves of a value that starts and ends with a quote. */
    assert(es_parse(&s,EQ_BEACON,"a.wav\"|\"b.wav",g_dir) && s.files == 2);
    assert(!strcmp(s.path,"C:\\Games\\Wargame\\a.wav"));
    assert(es_parse(&s,EQ_BEACON,"|",g_dir) && !s.cue && !s.files);
    /* One bad entry rejects the whole list and gives its pool space back. */
    const char *invalid[] = {"a.wav|b.mp3", "a.wav|native", "alarm|a.wav", "a.wav|0", "a.wav|\\b.wav"};
    for (u32 i = 0; i < sizeof invalid/sizeof *invalid; i++) {
        u32 used = g_es_pool_used;
        assert(!es_parse(&s,EQ_BEACON,invalid[i],g_dir));
        assert(!s.cue && !s.files && !*s.path && g_es_pool_used == used);
    }
    u32 used = g_es_pool_used;
    g_es_pool_used = sizeof g_es_pool-30; /* a full pool fails cleanly */
    assert(!es_parse(&s,EQ_BEACON,"a.wav|b.wav",g_dir) && !s.cue);
    assert(strstr(log_output,"too many event sound files"));
    g_es_pool_used = used;

    /* Through the INI, well past one path's length: every file gets played. */
    static char many[1024];
    for (char c = 'a'; c <= 'l'; c++) {
        u32 n = strlen(many);
        snprintf(many+n,sizeof many-n,"sounds/a-rather-long-voice-line-%c.wav|",c);
    }
    assert(strlen(many) > ES_PATH);
    camp = 0; g_events_sound_warned = 0; g_events_wav_loaded = 0; g_events_play_wav = 0;
    sound_values[EQ_BEACON] = many; red_values[EQ_BEACON] = "red-a.wav|red-b.wav";
    events_config("mock.ini");
    assert(g_events_sound[EQ_BEACON].files == 12 && g_events_sound_red[EQ_BEACON].files == 2);
    events_reset(); g_events_sound_ms = 0;
    for (camp = 0; camp < 2; camp++) {
        u32 heard = 0, files = camp ? 2 : 12;
        for (int i = 0; i < 400; i++) {
            events_message(EQ_BEACON,"ping",0); events_audio();
            const char *name = strstr(last_wav,camp ? "red-" : "line-");
            assert(name);
            u32 index = (u32)(name[camp ? 4 : 5]-'a'); assert(index < files);
            heard |= 1u<<index;
        }
        assert(heard == (1u<<files)-1);
    }
    camp = 0;

    /* Zone sections take lists too. */
    objective_value_count = 0;
    objective_setting("objective:ALPHA","objective_secured_sound","alpha-1.wav|alpha-2.wav");
    eo_config("mock.ini");
    const eo_override *o = eo_find(EQ_OBJECTIVE_SECURED,"ALPHA");
    assert(o && o->sound.files == 2);
    events_reset();
    events_message(EQ_OBJECTIVE_SECURED,"ALPHA",0); events_audio(); assert(strstr(last_wav,"alpha-"));

    objective_value_count = 0; eo_config("mock.ini");
    memset(sound_values,0,sizeof sound_values); memset(red_values,0,sizeof red_values);
}
static void result_checks(void)
{
    events_screen_original = native_screen;
    clear(); g_events_match_end = 0; local_alliance = 0;
    g_events_sound[EQ_MATCH_WON].cue = ES_OBJECTIVE_SECURED; g_events_sound[EQ_MATCH_LOST].cue = ES_OBJECTIVE_LOST;
    events_screen(world,0,4);
    assert(!g_events.count && screen_calls == 1 && screen_winner == 0 && screen_reason == 4); /* off by default */
    g_events_match_end = 1; g_events_sound_ms = 60000;
    for (local_alliance = 0; local_alliance < 2; local_alliance++)
        for (int winner = 0; winner < 2; winner++) {
            int won = winner == local_alliance, before = audio_calls;
            events_reset(); events_screen(world,winner,4);
            assert(g_events.count == 1 && g_events.row[0].kind == (won ? EQ_MATCH_WON : EQ_MATCH_LOST));
            assert(!strcmp(g_events.row[0].text,won ? "Match won" : "Match lost"));
            /* Heard from the screen call itself, without waiting for another HUD update. */
            assert(audio_calls == before+1 && last_cue == (won ? ES_OBJECTIVE_SECURED : ES_OBJECTIVE_LOST));
            events_screen(world,winner,4);
            assert(audio_calls == before+1 && g_events.count == 1); /* once per match */
        }
    /* No winner, or a lead the game does not count, is a draw. */
    g_events_sound[EQ_MATCH_DRAW].cue = ES_ALARM; local_alliance = 0;
    for (int narrow = 0; narrow < 2; narrow++) {
        int before = audio_calls;
        events_reset(); narrow_lead = narrow; events_screen(world,narrow ? 0 : -1,4);
        assert(g_events.count == 1 && g_events.row[0].kind == EQ_MATCH_DRAW);
        assert(!strcmp(g_events.row[0].text,"Match drawn") && audio_calls == before+1 && last_cue == ES_ALARM);
    }
    narrow_lead = 0;
    int before = audio_calls, calls = screen_calls;
    events_reset(); local_alliance = -1; events_screen(world,0,4); /* no side: a spectator */
    assert(!g_events.count && audio_calls == before && screen_calls == calls+1);
    g_events_match_end = 0; local_alliance = 0;
}
static void filter_checks(void)
{
    clear(); g_events_damage_min = 2; g_events_suppression_min = 200; g_events_offscreen = 1;
    *(float *)(module+0x190) = *(float *)(module+0x19C) = 0;
    events_update_view(0,0); assert(g_events_view_valid);
    float increase = 100;
    for (int i = 0; i < 3; i++) { next_damage = 1; events_batch(module,&increase,0); }
    assert(!g_events.count); /* watching the unit: no totals banked */
    *(float *)(spatial+0x30) = 2000;
    next_damage = 1; events_batch(module,&increase,0); assert(!g_events.count);
    *(float *)(world+0x98) += 6;
    next_damage = 1; events_batch(module,&increase,0);
    assert(g_events.count == 2 && g_events.row[0].kind == EQ_SUPPRESSED && g_events.row[1].kind == EQ_DAMAGED);
    assert(g_events.row[0].position[0] == 2000 && g_events.row[0].count == 1);
    u32 serial = g_events.serial;
    next_damage = 1; events_batch(module,&increase,0); assert(g_events.serial == serial); /* consumed */
    *(u32 *)(unit+0x20) = 42;
    next_damage = 1; events_batch(module,&increase,0); assert(g_events.serial == serial); /* independent unit */
    *(float *)(world+0x98) += 7;
    next_damage = 1; events_batch(module,&increase,0); assert(g_events.serial == serial); /* expired */
    increase = 0; next_damage = 1; events_batch(module,&increase,0);
    assert(g_events.row[0].kind == EQ_DAMAGED && g_events.serial != serial);
    serial = g_events.serial;
    *(void **)(controller+0x70) = 0; events_update_view(0,0); assert(!g_events_view_valid);
    increase = 500; next_damage = 2; events_batch(module,&increase,0); assert(g_events.serial == serial);
    *(void **)(controller+0x70) = view_camera; events_update_view(0,0);
    increase = 100; next_damage = 1; events_batch(module,&increase,0); assert(g_events.serial == serial);
    wall_tick += 1001; increase = 500; next_damage = 2;
    events_batch(module,&increase,0); assert(g_events.serial == serial); /* stale camera */
    events_update_view(0,0);
    *(void **)(unit+0xE4) = 0; next_damage = 2;
    events_batch(module,&increase,0); assert(g_events.serial == serial); /* unknown location */
    g_events_offscreen = 0; next_damage = 2;
    events_batch(module,&increase,0); assert(g_events.serial != serial && !g_events.row[0].located);
    *(void **)(unit+0xE4) = spatial;
    serial = g_events.serial;
    *(float *)(module+0x19C) = 99; next_damage = 2;
    events_batch(module,&increase,0); assert(g_events.serial == serial); /* lethal: death only */
    *(float *)(module+0x19C) = 0;
    increase = 100; next_damage = 1; events_batch(module,&increase,0);
    events_reset(); events_update_view(0,0);
    next_damage = 1; events_batch(module,&increase,0); assert(!g_events.count); /* reset discards totals */
    *(float *)(world+0x98) -= .5f; events_update_view(0,0);
    next_damage = 1; events_batch(module,&increase,0); assert(!g_events.count); /* replay seek too */
    current_local = ally; events_update_view(0,0); current_local = local; events_update_view(0,0);
    next_damage = 1; events_batch(module,&increase,0); assert(!g_events.count); /* viewer reset */
    *(float *)(spatial+0x30) = 100; *(u32 *)(unit+0x20) = 41;
}
static void death_filter_checks(void)
{
    u8 target[12] = {0}, event[0x84] = {0}; u8 *fields[] = {target};
    *(u32 *)(target+4) = 0x2026CD9; *(void **)(target+8) = unit;
    *(void **)(event+0x7C) = fields; *(u32 *)(event+0x80) = 1;
    static const struct {
        float x;
        int located, view_valid;
        u32 age;
        int offscreen_only, accepted;
    } cases[] = {
        {100,  1,1,   0,1,0}, /* on screen */
        {1000, 1,1,   0,1,0}, /* screen edge */
        {2000, 1,1,1000,1,1}, /* off screen, snapshot still fresh */
        {2000, 1,1,1001,1,0}, /* stale snapshot */
        {2000, 1,0,   0,1,0}, /* unavailable camera */
        {2000, 0,1,   0,1,0}, /* unknown location */
        {100,  1,1,   0,0,1}, /* disabled filter admits on-screen deaths */
        {100,  0,0,1001,0,1}, /* disabled filter needs neither position nor camera */
    };
    for (u32 i = 0; i < sizeof cases/sizeof cases[0]; i++) {
        clear(); g_events_offscreen = cases[i].offscreen_only;
        g_events_sound[EQ_DESTROYED].cue = ES_ALARM;
        *(float *)(spatial+0x30) = cases[i].x;
        *(void **)(unit+0xE4) = cases[i].located ? spatial : 0;
        events_update_view(0,0);
        g_events_view_valid = cases[i].view_valid;
        wall_tick += cases[i].age;
        int before = audio_calls;
        events_death(manager,event);
        assert(g_events.count == (u32)cases[i].accepted);
        assert(!!g_events_pending == cases[i].accepted);
        if (cases[i].accepted) {
            assert(g_events.row[0].kind == EQ_DESTROYED);
            assert(g_events.row[0].located == cases[i].located);
        }
        events_audio();
        assert(audio_calls == before+cases[i].accepted);
    }
    /* A viewer change invalidates the old viewer's camera before death admission. */
    clear(); g_events_offscreen = 1;
    *(void **)(unit+0xE4) = spatial;
    *(float *)(spatial+0x30) = 2000;
    events_update_view(0,0);
    *(void **)(manager+8) = *(void **)(unit+0x24) = current_local = ally;
    events_death(manager,event);
    assert(!g_events.count && !g_events_pending && !g_events_view_valid);
    *(void **)(manager+8) = *(void **)(unit+0x24) = current_local = local;
    *(float *)(spatial+0x30) = 100;
}
/* A zone's row is the newest objective-family row; each step runs on a fresh log unless it says otherwise. */
static void contest_step(int contested, u8 *owner)
{
    int before = evaluations;
    next_contested = contested; next_owner = owner; events_contest();
    assert(evaluations == before+1);
}
static void contest_checks(u8 *event, u8 *team, u8 *prev)
{
    static u8 ours_team[0x60], enemy_team[0x60], ally_team[0x60];
    *(int *)(ally_team+0x5C) = 3;
    static u32 pairs[2];
    *(int *)(ours_team+0x5C) = 1; *(int *)(enemy_team+0x5C) = 2;
    pairs[0] = 42; pairs[1] = (u32)zone;
    *(u32 *)(zones+0xC) = 1; *(u32 **)(zones+0x10) = pairs;

    /* A neutral zone nobody had: the contest is the only news, and its end without a capture is none. */
    clear(); contest_step(0,0); assert(!g_events.count);
    contest_step(1,0); assert(g_events.count == 1 && g_events.row[0].kind == EQ_OBJECTIVE_CONTESTED);
    assert(!strcmp(g_events.row[0].text,"Objective contested: ALPHA") && g_events.row[0].position[0] == 1200);
    u32 serial = g_events.serial;
    contest_step(1,0); contest_step(0,0); assert(g_events.serial == serial);

    /* A contest that empties a held zone reports the holder's loss. */
    clear(); contest_step(0,ours_team); contest_step(1,0); contest_step(0,0);
    assert(g_events.count == 1 && g_events.row[0].kind == EQ_OBJECTIVE_LOST);
    clear(); contest_step(0,ally_team); contest_step(1,0); contest_step(0,0);
    assert(g_events.count == 1 && g_events.row[0].kind == EQ_OBJECTIVE_LOST);
    clear(); contest_step(0,enemy_team); contest_step(1,0); contest_step(0,0);
    assert(g_events.count == 1 && g_events.row[0].kind == EQ_OBJECTIVE_LOST_ENEMY);
    /* One side remaining captures; the ownership callback reports that. */
    clear(); contest_step(0,ours_team); contest_step(1,0); serial = g_events.serial;
    contest_step(0,ours_team); assert(g_events.serial == serial);

    /* The ownership change of a contested zone: no loss, but the entry points still go. */
    clear(); zone[0xA4] = 1;
    *(int *)(team+8) = -1; *(int *)(prev+8) = 1;
    events_objective(manager,event);
    assert(g_events.count == 3);
    for (u32 i = 0; i < g_events.count; i++) assert(g_events.row[i].kind != EQ_OBJECTIVE_LOST);
    clear(); *(int *)(prev+8) = 2; events_objective(manager,event);
    assert(g_events.count == 1 && g_events.row[0].kind == EQ_SPAWN_LOST_ENEMY);
    zone[0xA4] = 0; *(u8 **)(zone+0xD0) = 0; *(u32 *)(zones+0xC) = 0;
}
int main(void)
{
    fixture();
    config_checks();
    events_config("mock.ini");
    assert(g_events_merge_ms == 15000 && g_events_enabled && g_events_sound[EQ_DESTROYED].cue == ES_ALARM);
    assert(g_events_damage_min == 2 && g_events_suppression_min == 200 && g_events_hit_ms == 6000 && g_events_offscreen);
    for (u32 i = 0; i < EQ_KINDS; i++) assert(g_events_sound[i].cue == (i == EQ_DESTROYED ? ES_ALARM : ES_SILENT));
    clear();
    u8 target[12] = {0}, event[0x84] = {0}; u8 *fields[] = {target};
    *(u32 *)(target+4) = 0x2026CD9; *(void **)(target+8) = unit;
    *(void **)(event+0x7C) = fields; *(u32 *)(event+0x80) = 1;
    events_damage(manager,event);
    assert(!g_events.count);
    events_death(manager,event); assert(death_calls == 1); /* native popup path still runs */
    clear(); names = released = 0;
    float increase = 0; next_damage = 2; events_batch(module,&increase,0);
    assert(g_events.count == 1 && g_events.row[0].kind == EQ_DAMAGED);
    assert(!strcmp(g_events.row[0].text,"Unit damaged: Leopard 2"));
    assert(g_events.row[0].located && g_events.row[0].position[1] == 200);
    assert(names == 1 && released == 1);
    { /* a name long enough for heap storage, with the game's markup and an accent */
        char name[128]; float at[3]; int located;
        name_ref(name_node,"#command AMX-30 Brenus D\xE9pann.");
        events_unit(unit,name,sizeof name,at,&located);
        assert(!strcmp(name,"AMX-30 Brenus Depann."));
        name_ref(name_node,"M1A1"); events_unit(unit,name,sizeof name,at,&located); assert(!strcmp(name,"M1A1"));
        name_ref(name_node,"Leopard 2");
    }
    current_local = ally; next_damage = 2; events_batch(module,&increase,0); assert(g_events.count == 1); current_local = local;
    *(void **)(unit+0x24) = ally; next_damage = 2; events_batch(module,&increase,0); assert(g_events.count == 1);
    *(void **)(unit+0x24) = local;
    current_local = 0; assert(!events_own_manager(manager)); current_local = local;
    events_death(manager,event); assert(g_events.row[0].kind == EQ_DESTROYED);
    increase = 40;
    events_batch(module,&increase,0);
    assert(batch_calls == 4 && g_events.row[0].kind == EQ_SUPPRESSED);
    assert(*(float *)(module+0x190) == 40); /* gameplay call retained exactly once */
    increase = -10; events_batch(module,&increase,0); assert(g_events.row[0].count == 1);
    *(float *)(module+0x19C) = 100; increase = 40;
    u32 serial = g_events.serial; events_batch(module,&increase,0); assert(g_events.serial == serial);
    *(float *)(module+0x19C) = 0;
    u32 death = g_events.row[1].revision;
    assert(events_navigate(death) && camera_pos[0] == 100 && camera_calls == 1);
    assert(g_events.count == 3); /* navigation does not erase history */
    events_death(manager,event); assert(!events_navigate(death)); /* stale revision after merge */
    events_space(history); assert(camera_calls == 2);

    clear(); eq_mask seen = 0;
    u32 ref = (u32)zone_node;
    for (u32 kind = 0; kind < 17; kind++) {
        if (kind == EQ_BEACON || kind == EQ_DESTROYED || eq_family(kind)) continue;
        events_popup(manager,&kind,&ref);
        assert(g_events.row[0].kind == kind); seen |= EQ_BIT(kind);
    }
    u8 flare[0x28] = {0};
    *(u32 *)(flare+0x20) = (u32)beacon_node;
    memcpy(flare+0xC,spatial+0x30,12);
    events_flare(flare,1); assert(g_events.row[0].kind == EQ_BEACON && g_events.row[0].located);
    assert(!strcmp(g_events.row[0].text,"Beacon placed: Ivan")); seen |= EQ_BIT(EQ_BEACON);
    serial = g_events.serial; events_flare(flare,1); assert(g_events.serial == serial);
    *(u32 *)(flare+0x24) = 0; events_flare(flare,0); assert(g_events.serial == serial);
    assert(flare_calls == 3);
    { /* heap-stored wide name, with a Cyrillic letter and a surrogate pair */
        static const unsigned short n[] = {'D','o','s','t','o','y','e','v','s','k','i','y',0x0416,0xD83D,0xDE00,0};
        wstring_ref(beacon_node,n); *(u32 *)(flare+0x24) = 0; events_flare(flare,1);
        assert(!strcmp(g_events.row[0].text,"Beacon placed: Dostoyevskiy\xD0\x96?"));
        wstring_ref(beacon_node,(const unsigned short []){'I','v','a','n',0});
    }
    events_death(manager,event); seen |= EQ_BIT(EQ_DESTROYED);
    next_damage = 2; increase = 0; events_batch(module,&increase,0); seen |= EQ_BIT(EQ_DAMAGED);
    increase = 5; events_batch(module,&increase,0); seen |= EQ_BIT(EQ_SUPPRESSED);
    { /* the departure banner: only the two departure tokens, and the game still gets every hint */
        u32 left[2] = {0xA544B5CFu,0x00163D07u}, surrender[2] = {0x0F60E3DCu,0x001D7DC7u}, other[2] = {1,2};
        static const unsigned short n[] = {'[','D','E',']',' ','H','a','n','s',0};
        static u8 player[0x24]; wstring_ref(player,n);
        u32 who = (u32)player;
        int shown = hint_calls;
        events_hint(manager,left,5,&who,1);
        assert(g_events.row[0].kind == EQ_PLAYER_LEFT && !g_events.row[0].located);
        assert(!strcmp(g_events.row[0].text,"Player left: [DE] Hans")); seen |= EQ_BIT(EQ_PLAYER_LEFT);
        events_hint(manager,surrender,5,&who,1);
        assert(g_events.row[0].kind == EQ_PLAYER_SURRENDERED);
        assert(!strcmp(g_events.row[0].text,"Player surrendered: [DE] Hans")); seen |= EQ_BIT(EQ_PLAYER_SURRENDERED);
        serial = g_events.serial; events_hint(manager,other,5,&who,1);
        assert(g_events.serial == serial && hint_calls == shown+3);
    }
    /* State categories are tested through their complete producers below. */
    u32 kind = EQ_HALF; serial = g_events.serial;
    *(float *)(world+0x98) += 60; events_popup(manager,&kind,&ref); assert(g_events.serial == serial);
    kind = EQ_HALF; assert(!g_events.row[0].located || g_events.row[0].kind != kind);

    clear();
    float location[3] = {400,500,40};
    for (u32 i = 0; i < 6; i++) {
        static const u32 kinds[] = {EQ_FOB_CAPTURED,EQ_FOB_LOST,EQ_SUPPLY_CAPTURED,EQ_SUPPLY_LOST,EQ_BOAT_CAPTURED,EQ_BOAT_LOST};
        kind = kinds[i]; capture_call(manager,location,&kind,0,unit); seen |= EQ_BIT(kind);
        assert(g_events.row[0].kind == kind && g_events.row[0].position[0] == 400);
        assert(capture_calls == (int)i+1);
    }
    clear();
    u8 zid[12] = {0}, team[12] = {0}, prev[12] = {0}; u8 *zone_fields[] = {zid,team,prev};
    *(u32 *)(zid+4) = 0x203C020; *(u32 *)(zid+8) = 42;
    *(u32 *)(team+4) = 0x203C021; *(int *)(team+8) = 1;
    *(u32 *)(prev+4) = 0x203C022; *(int *)(prev+8) = -1;
    *(void **)(event+0x7C) = zone_fields; *(u32 *)(event+0x80) = 3;
    events_objective(manager,event);
    assert(g_events.count == 4 && g_events.row[0].kind == EQ_NAVAL_SECURED);
    assert(g_events.row[2].kind == EQ_SPAWN_SECURED && !strcmp(g_events.row[2].text,"Spawn point secured: ALPHA"));
    assert(g_events.row[3].kind == EQ_OBJECTIVE_SECURED && g_events.row[3].position[0] == 1200);
    assert(!strcmp(g_events.row[3].text,"Objective secured: ALPHA"));
    *(int *)(team+8) = -1; *(int *)(prev+8) = 1;
    events_objective(manager,event); assert(g_events.count == 4 && g_events.row[0].kind == EQ_NAVAL_LOST);
    assert(g_events.row[2].kind == EQ_SPAWN_LOST);
    *(int *)(team+8) = 2; events_objective(manager,event);
    assert(g_events.count == 4 && g_events.row[0].kind == EQ_SPAWN_ENEMY && g_events.row[1].kind == EQ_OBJECTIVE_ENEMY);
    assert(!strcmp(g_events.row[0].text,"Spawn point secured by enemy: ALPHA"));
    *(int *)(team+8) = -1; *(int *)(prev+8) = 2;
    events_objective(manager,event); assert(g_events.count == 4); /* the hostile team's neutralization */
    assert(g_events.row[0].kind == EQ_SPAWN_LOST_ENEMY && g_events.row[1].kind == EQ_OBJECTIVE_LOST_ENEMY);
    assert(!strcmp(g_events.row[0].text,"Spawn point lost by enemy: ALPHA"));
    assert(!strcmp(g_events.row[1].text,"Objective lost by enemy: ALPHA"));
    assert(objective_calls == 4);
    /* An ally's zones are the side's own; a zone passing between players of one side is no news. */
    static const struct { int owner, previous; u32 kind; } side[] = {
        {3,-1,EQ_OBJECTIVE_SECURED}, {3,2,EQ_OBJECTIVE_SECURED}, {-1,3,EQ_OBJECTIVE_LOST}, {2,3,EQ_OBJECTIVE_ENEMY},
        {1,3,EQ_KINDS}, {3,1,EQ_KINDS}, {4,2,EQ_KINDS}, {-1,4,EQ_OBJECTIVE_LOST_ENEMY}, {4,-1,EQ_OBJECTIVE_ENEMY}};
    for (u32 i = 0; i < sizeof side/sizeof *side; i++) {
        clear(); *(int *)(team+8) = side[i].owner; *(int *)(prev+8) = side[i].previous;
        events_objective(manager,event);
        int found = 0;
        for (u32 k = 0; k < g_events.count; k++) found |= g_events.row[k].kind == side[i].kind;
        assert(side[i].kind == EQ_KINDS ? !g_events.count : found);
    }
    contest_checks(event,team,prev);
    seen |= EQ_BIT(EQ_OBJECTIVE_CONTESTED)|EQ_BIT(EQ_OBJECTIVE_LOST_ENEMY)|EQ_BIT(EQ_SPAWN_ENEMY)|EQ_BIT(EQ_SPAWN_LOST_ENEMY);

    seen |= EQ_BIT(EQ_OBJECTIVE_SECURED)|EQ_BIT(EQ_OBJECTIVE_LOST)|EQ_BIT(EQ_OBJECTIVE_ENEMY)|
        EQ_BIT(EQ_AIR_SECURED)|EQ_BIT(EQ_AIR_LOST)|EQ_BIT(EQ_NAVAL_SECURED)|EQ_BIT(EQ_NAVAL_LOST)|EQ_BIT(EQ_SPAWN_SECURED)|EQ_BIT(EQ_SPAWN_LOST);
    for (u32 kind = EQ_MATCH_STARTED; kind <= EQ_ENEMY_WINNING_LOST; kind++) seen |= EQ_BIT(kind); /* match_checks */
    seen |= EQ_BIT(EQ_MATCH_WON)|EQ_BIT(EQ_MATCH_LOST)|EQ_BIT(EQ_MATCH_DRAW); /* result_checks */
    assert(seen == EQ_BIT(EQ_KINDS)-1);
    /* Every popup is shown, whether or not the log takes its row from this path. */
    int shown = popup_calls;
    for (kind = 0; kind < 17; kind++) events_popup(manager,&kind,&ref);
    assert(popup_calls == shown+17);

    clear();
    g_events_sound[EQ_DAMAGED].cue = g_events_sound[EQ_SUPPRESSED].cue = ES_ALARM;
    events_message(EQ_DAMAGED,"one",location); events_message(EQ_SUPPRESSED,"one",location);
    events_audio(); assert(audio_calls == 1 && g_events.count == 2); /* one cue for same-frame burst */
    wall_tick += 2000; events_message(EQ_DAMAGED,"one",location); events_audio();
    assert(audio_calls == 1 && g_events.row[0].count == 2); /* merge has no duplicate cue */
    events_message(EQ_DAMAGED,"two",location); events_audio(); assert(audio_calls == 2);
    wall_tick += 10; events_message(EQ_DAMAGED,"three",location); events_audio(); assert(audio_calls == 2);
    wall_tick += 2000; events_audio(); assert(audio_calls == 2); /* no delayed backlog */
    static rail_lines copy; events_lines(&copy); assert(copy.count == 4 && !g_events_pending);
    *(float *)(world+0x98) -= .5f; events_lines(&copy); assert(!copy.count); /* replay seek */
    events_message(EQ_DAMAGED,"viewer",location); current_local = ally;
    events_lines(&copy); assert(!copy.count); current_local = local;
    events_message(EQ_DAMAGED,"reset",location); serial = g_events.serial; events_reset();
    events_message(EQ_DAMAGED,"reset",location); assert(g_events.row[0].revision != serial);
    assert(!events_navigate(serial));

    sound_checks();
    match_checks();
    objective_checks();
    red_voice_checks();
    list_checks();
    result_checks();
    filter_checks();
    death_filter_checks();
    clear();
    pthread_t threads[4];
    for (u32 i = 0; i < 4; i++) assert(!pthread_create(&threads[i],0,producer,(void *)(EQ_DAMAGED-i)));
    for (int i = 0; i < 4; i++) assert(!pthread_join(threads[i],0));
    assert(g_events.count == 4);
    for (u32 i = 0; i < g_events.count; i++) assert(g_events.row[i].count == 1000);
    puts("events native boundary: thresholds/config, screen filters, 36 native/selected/custom cues, match start/end, score margin, per-objective text/sounds, priority/cooldowns, camera/audio ABI and lifecycle pass");
    return 0;
}
