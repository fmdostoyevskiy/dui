/* Immutable, name-based objective overrides loaded before hooks are installed.
 * Requires event_queue.h and event_sound.h. No INI or engine access at event time. */
#ifndef WGMOD_EVENT_OBJECTIVE_H
#define WGMOD_EVENT_OBJECTIVE_H
#define EO_CAPACITY 128
#define EO_NAME 128
typedef struct {
    u32 kind;
    char name[EO_NAME], text[EQ_TEXT];
    int has_sound;
    es_sound sound, red;
} eo_override;
static eo_override g_objective_overrides[EO_CAPACITY];
static u32 g_objective_override_count;
static char g_objective_sections[16384]; /* Avoid a large freestanding Windows stack frame. */

static int eo_kind(u32 kind)
{ return kind < EQ_KINDS && (eq_family(kind) == 1 || eq_family(kind) == 5 || eq_family(kind) == 6 ||
                             eq_family(kind) == 7); }
static int eo_section(const char *section)
{
    const char *prefix = "objective:";
    for (; *prefix; prefix++, section++)
        if (es_lower((u8)*section) != *prefix) return 0;
    return 1;
}
static const eo_override *eo_find(u32 kind, const char *name)
{
    if (!eo_kind(kind) || !name || !*name) return 0;
    for (u32 i = 0; i < g_objective_override_count; i++) {
        const eo_override *o = &g_objective_overrides[i];
        if (o->kind == kind && es_equal(o->name,name)) return o;
    }
    return 0;
}
static void eo_config(const char *path)
{
    g_objective_override_count = 0;
    /* NULL app/key enumerates all section names as a double-NUL terminated list. */
    u32 n = GetPrivateProfileStringA(0,0,"",g_objective_sections,sizeof g_objective_sections,path);
    if (n >= sizeof g_objective_sections-2) {
        log_s("dui: objective overrides skipped: INI section list too long\n"); return;
    }
    for (const char *section = g_objective_sections; *section; section += slen(section)+1) {
        if (!eo_section(section)) continue;
        const char *name = section+sizeof "objective:"-1;
        if (!*name || slen(name) >= EO_NAME) {
            log_s("dui: invalid objective section: "); log_s(section); log_s("\n"); continue;
        }
        for (u32 kind = 0; kind < EQ_KINDS; kind++) {
            if (!eo_kind(kind)) continue;
            eo_override o;
            memset(&o,0,sizeof o);
            char key[64], *value = g_es_value;
            eq_copy(key,eq_keys[kind],sizeof key);
            u32 suffix = slen(key);
            eq_copy(key+suffix,"_text",sizeof key-suffix);
            n = GetPrivateProfileStringA(section,key,"",value,sizeof g_es_value,path);
            if (n >= sizeof o.text) {
                log_s("dui: objective text too long (using default): ");
                log_s(section); log_s(" / "); log_s(key); log_s("\n");
            } else eq_copy(o.text,value,sizeof o.text);
            eq_copy(key+suffix,"_sound",sizeof key-suffix);
            n = GetPrivateProfileStringA(section,key,"\1",value,sizeof g_es_value,path);
            o.has_sound = !same_text(value,"\1"); /* Empty explicitly means silent; absent inherits. */
            if (o.has_sound && (n >= ES_VALUE || !es_parse(&o.sound,kind,value,g_dir))) {
                memset(&o.sound,0,sizeof o.sound);
                log_s("dui: invalid objective sound (silent): ");
                log_s(section); log_s(" / "); log_s(key); log_s("\n");
            }
            eq_copy(key+suffix,"_sound_red",sizeof key-suffix);
            n = GetPrivateProfileStringA(section,key,"\1",value,sizeof g_es_value,path);
            int has_red = !same_text(value,"\1");
            if (has_red) {
                if (n >= ES_VALUE || !es_parse(&o.red,kind,value,g_dir)) {
                    memset(&o.red,0,sizeof o.red);
                    log_s("dui: invalid objective sound (silent): ");
                    log_s(section); log_s(" / "); log_s(key); log_s("\n");
                }
                /* A PACT voice alone leaves OTAN on the category's cue. */
                if (!o.has_sound) o.sound = g_events_sound[kind];
                o.has_sound = 1;
            }
            if (!*o.text && !o.has_sound) continue;
            if (g_objective_override_count == EO_CAPACITY) {
                log_s("dui: objective override limit reached (128 event/zone pairs)\n"); return;
            }
            o.kind = kind; eq_copy(o.name,name,sizeof o.name);
            eo_override *stored = &g_objective_overrides[g_objective_override_count++];
            *stored = o;
            if (has_red) stored->sound.red = &stored->red; /* must point at the stored copy */
        }
    }
}
#endif
