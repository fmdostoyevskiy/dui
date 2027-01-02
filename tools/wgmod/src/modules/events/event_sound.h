/* Event cue configuration. Values are immutable after startup; playback stays on the UI thread. */
#ifndef WGMOD_EVENT_SOUND_H
#define WGMOD_EVENT_SOUND_H

enum {
    ES_SILENT, ES_ALARM, ES_DESTROYED, ES_OBJECTIVE_SECURED, ES_OBJECTIVE_LOST,
    ES_OBJECTIVE_ENEMY, ES_SUPPLY_LOST, ES_BEACON, ES_AIR_LOST, ES_NAVAL_LOST, ES_WAV
};
/* Keep the shipped descriptor spelling. Damage and destruction share Alerte.wav. */
static const char *const es_descriptors[] = {
    0, "akcnow_damaged_unit", "akcnow_destroyed_unit", "akcnow_zone_secured_by_player",
    "akcnow_zone_lost", "akcnow_zone_secured_by_enemy", "acknow_supply_captured_by_enemy",
    "fumigene", "acknow_aerialcorridor_lost", "acknow_maritimecorridor_lost"
};
#define ES_PATH 256 /* PlaySound's limit includes the terminating NUL. */
#define ES_VALUE 8192 /* Longest sound setting, which may list many files. */
typedef struct es_sound es_sound;
struct es_sound {
    u32 cue;
    u32 files; /* ES_WAV: how many paths follow one another at path, each NUL terminated. */
    const es_sound *red; /* PACT players hear this instead; 0 = one cue for both sides. */
    const char *path;
};
static es_sound g_events_sound[EQ_KINDS], g_events_sound_red[EQ_KINDS];
/* Every configured file path, and the INI value being read (too big for a freestanding stack frame). */
static char g_es_pool[256*1024], g_es_value[ES_VALUE+1];
static u32 g_es_pool_used, g_es_random;

static u32 es_native(u32 kind)
{
    switch (kind) {
    case EQ_DESTROYED: return ES_DESTROYED;
    case EQ_OBJECTIVE_SECURED: return ES_OBJECTIVE_SECURED;
    case EQ_OBJECTIVE_LOST: case EQ_OBJECTIVE_CONTESTED: return ES_OBJECTIVE_LOST;
    case EQ_OBJECTIVE_ENEMY: return ES_OBJECTIVE_ENEMY;
    case EQ_FOB_LOST: case EQ_SUPPLY_LOST: case EQ_BOAT_LOST: return ES_SUPPLY_LOST;
    case EQ_BEACON: return ES_BEACON;
    case EQ_AIR_LOST: return ES_AIR_LOST;
    case EQ_NAVAL_LOST: return ES_NAVAL_LOST;
    default: return ES_ALARM; /* No original HUD cue: use the generic alarm, not HQ speech. */
    }
}
static int es_lower(int c) { return c >= 'A' && c <= 'Z' ? c+'a'-'A' : c; }
static int es_equal(const char *a, const char *b)
{
    while (*a && es_lower((u8)*a) == es_lower((u8)*b)) { a++; b++; }
    return es_lower((u8)*a) == es_lower((u8)*b);
}
/* Copy [s,end) without surrounding blanks and one pair of quotes; false if it does not fit. */
static int es_trim(char *out, const char *s, const char *end, int list)
{
    while (s < end && (*s == ' ' || *s == '\t')) s++;
    while (end > s && (end[-1] == ' ' || end[-1] == '\t')) end--;
    if (end-s >= 2 && ((*s == '"' && end[-1] == '"') || (*s == '\'' && end[-1] == '\''))) { s++; end--; }
    else if (list) { /* Windows drops the outer quotes of "a.wav"|"b.wav"; no filename has a double quote. */
        if (s < end && *s == '"') s++;
        if (end > s && end[-1] == '"') end--;
    }
    u32 n = (u32)(end-s);
    if (n >= ES_PATH) return 0;
    memcpy(out,s,n); out[n] = 0;
    return 1;
}
/* A custom filename must end in .wav; relative paths are rooted beside dui.dll. */
static int es_add_file(es_sound *out, const char *s, const char *dir)
{
    u32 n = slen(s);
    if (n < 5 || !es_equal(s+n-4,".wav")) return 0;
    int absolute = n >= 3 && ((s[0] >= 'A' && s[0] <= 'Z') || (s[0] >= 'a' && s[0] <= 'z')) &&
                   s[1] == ':' && (s[2] == '/' || s[2] == '\\');
    absolute |= n >= 2 && ((s[0] == '\\' && s[1] == '\\') || (s[0] == '/' && s[1] == '/'));
    /* Reject drive-relative and root-relative paths, whose meaning depends on process state. */
    if (!absolute && (s[0] == '/' || s[0] == '\\' || (n >= 2 && s[1] == ':'))) return 0;
    u32 prefix = absolute ? 0 : slen(dir);
    if (prefix+n >= ES_PATH) return 0;
    if (prefix+n >= sizeof g_es_pool-g_es_pool_used) {
        log_s("dui: too many event sound files\n"); return 0;
    }
    char *path = g_es_pool+g_es_pool_used;
    if (prefix) memcpy(path,dir,prefix);
    memcpy(path+prefix,s,n+1);
    g_es_pool_used += prefix+n+1;
    if (!out->files++) out->path = path;
    out->cue = ES_WAV;
    return 1;
}
/* A keyword, a WAV file, or several WAV files separated by '|' (which no filename can contain).
 * Return false for invalid/truncated input; never silently select a different sound. */
static int es_parse(es_sound *out, u32 kind, const char *value, const char *dir)
{
    memset(out,0,sizeof *out);
    out->path = "";
    if (slen(value) >= ES_VALUE) return 0;
    const char *end = value;
    while (*end && *end != '|') end++;
    int list = *end == '|';
    char text[ES_PATH];
    if (!list) {
        if (!es_trim(text,value,end,0)) return 0;
        if (!*text || es_equal(text,"0")) return 1;
        if (es_equal(text,"1") || es_equal(text,"alarm")) { out->cue = ES_ALARM; return 1; }
        if (es_equal(text,"native")) { out->cue = es_native(kind); return 1; }
        for (u32 i = 0; i < EQ_KINDS; i++) if (es_equal(text,eq_keys[i])) {
            out->cue = es_native(i); return 1;
        }
        return es_add_file(out,text,dir);
    }
    u32 used = g_es_pool_used;
    for (const char *s = value;; s = end+1) {
        for (end = s; *end && *end != '|'; end++) {}
        /* Empty entries (a trailing '|') are skipped. One bad file rejects the whole list. */
        if (!es_trim(text,s,end,1) || (*text && !es_add_file(out,text,dir))) {
            g_es_pool_used = used;
            memset(out,0,sizeof *out);
            out->path = "";
            return 0;
        }
        if (!*end) return 1;
    }
}
/* One of the sound's files, chosen afresh for each playback (UI thread only). */
static const char *es_pick(const es_sound *sound)
{
    const char *path = sound->path;
    if (sound->files < 2) return path;
    if (!g_es_random) g_es_random = GetTickCount()|1;
    g_es_random ^= g_es_random<<13; g_es_random ^= g_es_random>>17; g_es_random ^= g_es_random<<5;
    for (u32 i = g_es_random%sound->files; i; i--) path += slen(path)+1;
    return path;
}
/* First pending kind wins: match, score, death, losses, hits, gains, players, beacon, timers.
 * A spawn point outranks its parent objective, so its own cue is the one heard when it has one. */
static u32 es_choose(eq_mask pending)
{
    static const u32 order[EQ_KINDS] = {
        EQ_MATCH_WON, EQ_MATCH_LOST, EQ_MATCH_DRAW, EQ_MATCH_ENDED, EQ_MATCH_STARTED, EQ_ENEMY_WINNING, EQ_TEAM_WINNING_LOST, EQ_TEAM_WINNING,
        EQ_ENEMY_WINNING_LOST, EQ_DESTROYED, EQ_SPAWN_LOST, EQ_SPAWN_ENEMY, EQ_OBJECTIVE_LOST, EQ_OBJECTIVE_CONTESTED,
        EQ_OBJECTIVE_ENEMY, EQ_FOB_LOST, EQ_SUPPLY_LOST,
        EQ_BOAT_LOST, EQ_AIR_LOST, EQ_NAVAL_LOST, EQ_DAMAGED, EQ_SUPPRESSED,
        EQ_SPAWN_SECURED, EQ_OBJECTIVE_SECURED, EQ_FOB_CAPTURED, EQ_SUPPLY_CAPTURED, EQ_BOAT_CAPTURED,
        EQ_AIR_SECURED, EQ_NAVAL_SECURED, EQ_SPAWN_LOST_ENEMY, EQ_OBJECTIVE_LOST_ENEMY, EQ_PLAYER_LEFT, EQ_PLAYER_SURRENDERED, EQ_BEACON, EQ_HALF,
        EQ_QUARTER
    };
    for (u32 i = 0; i < EQ_KINDS; i++) if (pending & EQ_BIT(order[i])) return order[i];
    return EQ_KINDS;
}

/* Loaded lazily outside DllMain. Use the system directory, not a DLL beside the game. */
typedef int (WINAPI *es_play_wav_fn)(const unsigned short *, void *, u32);
static es_play_wav_fn g_events_play_wav;
static int g_events_wav_loaded;
static eq_mask g_events_sound_warned;
static unsigned short g_es_wide[ES_PATH];   /* stays while the file plays */
/* path's file name in g_es_wide, if that file exists. The setting comes in the encoding dui.ini was saved in: UTF-8, as
 * Notepad does now, or the system's ANSI code page. The folder before a relative one (g_dir) is always ANSI. */
static int es_find(const char *path)
{
    static const struct { u32 page, flags; } as[] = {{65001 /* CP_UTF8 */,8 /* MB_ERR_INVALID_CHARS */},{0 /* CP_ACP */,0}};
    u32 dir = slen(g_dir);
    if (slen(path) < dir || memcmp(path,g_dir,dir)) dir = 0;
    int n = dir ? MultiByteToWideChar(0,0,path,(int)dir,g_es_wide,ES_PATH) : 0;
    if (dir && n <= 0) return 0;
    for (u32 i = 0; i < 2; i++)
        if (MultiByteToWideChar(as[i].page,as[i].flags,path+dir,-1,g_es_wide+n,ES_PATH-n) > 0 &&
            GetFileAttributesW(g_es_wide) != 0xFFFFFFFFu) return 1;
    return 0;
}
static int es_play_wav(const char *path)
{
    if (!g_events_wav_loaded) {
        g_events_wav_loaded = 1;
        char library[300];
        u32 n = GetSystemDirectoryA(library,sizeof library);
        if (n && n < sizeof library-sizeof "\\winmm.dll") {
            eq_copy(library+n,"\\winmm.dll",sizeof library-n);
            void *module = LoadLibraryA(library);
            if (module) g_events_play_wav = (es_play_wav_fn)GetProcAddress(module,"PlaySoundW");
        }
    }
    /* PlaySound with SND_ASYNC can report success for a file it then fails to open (Wine does). */
    if (!es_find(path)) return 0;
    /* SND_FILENAME | SND_ASYNC | SND_NODEFAULT: one shot, no system beep on failure.
     * A new custom cue replaces an unfinished custom cue. */
    return g_events_play_wav && g_events_play_wav(g_es_wide,0,0x00020003);
}

#endif
