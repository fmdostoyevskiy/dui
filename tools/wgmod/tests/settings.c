/* Host render and tests of the options page (src/settings_layout.h), no game needed: the steps each row takes, what a
 * click changes, that the page stays on screen, and build/settings.ppm.
 * Usage: tests/run-settings.sh */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

typedef unsigned int u32;
typedef unsigned char u8;
#define THISCALL
typedef void (*fn_void)(void *);
typedef void *(*fn_ptr)(void *);
typedef float (*fn_float)(void *);

#define W 1280
#define H 1600
static float fb[H][W][3];

static void blend(int x, int y, u32 argb)
{
    if (x < 0 || y < 0 || x >= W || y >= H) return;
    float a = (argb >> 24) / 255.0f;
    float c[3] = {((argb >> 16) & 255) / 255.0f, ((argb >> 8) & 255) / 255.0f, (argb & 255) / 255.0f};
    for (int k = 0; k < 3; k++) fb[y][x][k] = fb[y][x][k] * (1 - a) + c[k] * a;
}
static void host_fill(void *drawer, void *ctx, const float *r, const u8 *c, int layer)
{
    (void)drawer; (void)ctx; (void)r; (void)c; (void)layer;
}
#define FillRect host_fill
static float snap(float v) { return (float)(int)(v + 0.5f); }
static int heap_ptr(const void *p) { return p != 0; }
static int mapped_ptr(const void *p, u32 n) { (void)n; return heap_ptr(p); }
#define IMAGE_LO 0x00400000u
#define IMAGE_HI 0x02268000u
static void log_s(const char *s) { fputs(s, stdout); }
#include "patch-stub.h"
static void QueryPerformanceCounter(long long *t) { *t = 0; }
static u32 GetTickCount(void) { return 0; }
static void QueryPerformanceFrequency(long long *t) { *t = 1; }
#define WINAPI
typedef void *HANDLE;
static HANDLE GetModuleHandleA(const char *n) { (void)n; return 0; }
static void *GetProcAddress(HANDLE h, const char *n) { (void)h; (void)n; return 0; }
/* No dui.ini: every setting is the one the mod ships with. */
static u32 GetPrivateProfileIntA(const char *section, const char *key, int fallback, const char *path)
{ (void)section; (void)key; (void)path; return (u32)fallback; }
static u32 GetPrivateProfileStringA(const char *section, const char *key, const char *fallback, char *out, u32 cap, const char *path)
{ (void)section; (void)key; (void)path; snprintf(out, cap, "%s", fallback); return (u32)strlen(out); }
#include "lib/module.h"
#include "module-settings.h"
#define PANEL_NO_GAME
#define PB_SPILL(d) 0

#define WG_HOST_NOGUARD   /* guards run their body once: the asm is i386 (tests/crash-log.c covers it) */
#include "lib/fault_guard.h"
#include "modules/panel/panel.h"
#include "modules/events/event_queue.h"
#include "lib/colors.h"
#include "modules/los/los_controls.h"
#include "modules/rail/rail_layout.h"
#include "modules/settings/settings_layout.h"

/* dui.ini's [panel] font and [objectives] names, and the page told of them. */
static void remember(const char *font, int objectives)
{ panel_font_choose(font); g_zone_names_choice = (u32)(objectives+1); st_remember(); }

/* As the core does it at the start, but in an order of its own: the places alone decide where a row goes. */
static u32 added;
static void configure(void)
{
#define MODULE(name,config) config(""); st_add(name##_rows, sizeof name##_rows/sizeof name##_rows[0]); added += sizeof name##_rows/sizeof name##_rows[0]
    MODULE(settings, settings_config); MODULE(zone_names, zone_names_config); MODULE(selection, selection_config);
    MODULE(labels, labels_config); MODULE(events, events_settings); MODULE(rail, rail_config); MODULE(minimap, minimap_config);
    MODULE(panel, panel_config); MODULE(artillery, artillery_config); MODULE(orders, orders_config); MODULE(los, los_config);
    MODULE(weapon_icons, weapon_icons_config); MODULE(airport, airport_config); MODULE(income, income_config);
    g_panel_scale = 100;
    remember("BOMBARD_.ttf", -1);
}

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static float edge(const float *a, const float *b, float px, float py)
{
    return (b[0] - a[0]) * (py - a[1]) - (b[1] - a[1]) * (px - a[0]);
}
static void tri(const float *a, const float *b, const float *c, u32 argb, int closed)
{
    float x0 = a[0], x1 = a[0], y0 = a[1], y1 = a[1];
    const float *p[2] = {b, c};
    for (int i = 0; i < 2; i++) {
        if (p[i][0] < x0) x0 = p[i][0];
        if (p[i][0] > x1) x1 = p[i][0];
        if (p[i][1] < y0) y0 = p[i][1];
        if (p[i][1] > y1) y1 = p[i][1];
    }
    for (int y = (int)y0; y <= (int)y1; y++)
        for (int x = (int)x0; x <= (int)x1; x++) {
            float px = x + 0.5f, py = y + 0.5f;
            float e0 = edge(a, b, px, py), e1 = edge(b, c, px, py), e2 = edge(c, a, px, py);
            /* a pixel centre on a quad's diagonal belongs to its first triangle only */
            if (closed ? (e0 >= 0 && e1 >= 0 && e2 >= 0) || (e0 <= 0 && e1 <= 0 && e2 <= 0)
                       : (e0 > 0 && e1 > 0 && e2 > 0) || (e0 < 0 && e1 < 0 && e2 < 0))
                blend(x, y, argb);
        }
}
static void flush(void)
{
    u32 n = g_pb_n;
    float *v = malloc(16 * 4 * n + 16);
    u32 *idx = malloc(4 * 6 * n + 4);
    pb_write(g_pb, n, v, idx, 0, 0, 0);
    for (u32 k = 0; k < n; k++) {
        const u32 *t = idx + 6 * k;
        u32 argb = ((u32 *)(v + 4 * t[0]))[3];
        tri(v + 4 * t[0], v + 4 * t[1], v + 4 * t[2], argb, 1);
        tri(v + 4 * t[3], v + 4 * t[4], v + 4 * t[5], argb, 0);
    }
    free(v); free(idx);
    g_pb_n = 0;
}

static void fill(float x0, float y0, float x1, float y1, u32 rgb)
{
    for (int y = (int)y0; y < (int)y1; y++) for (int x = (int)x0; x < (int)x1; x++) blend(x, y, 0xFF000000u | rgb);
}

static u32 at(const char *section, const char *key)
{
    for (u32 i = 0; i < g_st_count; i++) if (!strcmp(g_st_rows[i].key, key) && !strcmp(g_st_rows[i].section, section)) return i;
    printf("no row %s\n", key); exit(1);
}
static const st_row *find(const char *key)
{
    for (u32 i = 0; i < g_st_count; i++) if (!strcmp(g_st_rows[i].key, key)) return &g_st_rows[i];
    printf("no row %s\n", key); exit(1);
}

/* A press and a release at the middle of r, as the page's input does it. */
static int click(const st_layout *l, const float *r)
{
    static int pressed;
    float x = (r[0]+r[2])/2, y = (r[1]+r[3])/2;
    int hit = st_hit(l, x, y);
    wd_click(&pressed, hit, 1, 0);
    return wd_click(&pressed, hit, 2, 0);
}

static void steps(void)
{
    const st_row *scale = find("scale"), *opacity = find("opacity"), *grid = find("grid_m"), *cells = find("cells");
    CHECK(st_next(scale, 125, 1) == 130 && st_next(scale, 125, -1) == 120);
    CHECK(st_next(scale, 200, 1) == 200 && st_next(scale, 75, -1) == 75);
    CHECK(st_next(scale, 127, 1) == 130 && st_next(scale, 127, -1) == 125);
    CHECK(st_next(opacity, 5, 1) == 10 && st_next(opacity, 5, -1) == 10 && st_next(opacity, 100, 1) == 100);
    CHECK(st_next(grid, 0, -1) == 0 && st_next(grid, 0, 1) == 50 && st_next(grid, 100, 1) == 200 && st_next(grid, 70, -1) == 50);
    CHECK(st_next(grid, 1000, 1) == 1000 && st_next(cells, 512, 1) == 512 && st_next(cells, 16, -1) == 16);
    for (u32 i = 0; i < g_st_count; i++) {   /* every step can be reached, and both directions end */
        const st_row *r = &g_st_rows[i];
        if (r->kind == ST_TOGGLE) { CHECK(st_next(r, 0, 1) == 1 && st_next(r, 1, 1) == 0); continue; }
        if (r->kind == ST_COLOR) { u32 k = (u32)(r->value-g_co); CHECK(k < CO_COUNT && !strcmp(r->key, g_co_keys[k]) && st_next(r, 1, 1) == g_co_default[k]); continue; }
        u32 v = r->listed ? r->list[0] : r->lo, n = 0, next;
        while ((next = st_next(r, v, 1)) != v) { CHECK(next > v && st_next(r, next, -1) == v); v = next; if (++n > 100) break; }
        CHECK(n && n <= 100 && v == (r->listed ? r->list[r->listed-1] : r->hi));
    }
}

static void clicks(void)
{
    float screen[4] = {0, 0, 1920, 1080}, page[4] = {710, 300, 1210, 780};
    st_layout l, o;
    u32 seen = 0;
    CHECK(st_arrange(&l, page, screen, 1, 0, 0, 0));
    for (int sub = 0; sub < ST_SUBS; sub++) {
        CHECK(st_arrange(&o, page, screen, 1, 1, sub, 0));
        CHECK(!memcmp(l.tab, o.tab, sizeof l.tab));      /* the tab stays under the mouse */
        CHECK(l.tab[3] <= page[1] && click(&l, l.tab) == ST_TAB && click(&o, o.tab) == ST_TAB);
        CHECK(!st_over(&l, 960, 500) && st_over(&o, 960, 500));
        for (int k = 0; k < ST_SUBS; k++) {
            CHECK(click(&o, o.sub[k]) == ST_SUB0+k && click(&l, o.sub[k]) == ST_NONE && st_apply(ST_SUB0+k) == -1);
            CHECK(o.sub[k][0] >= o.body[0] && o.sub[k][2] <= o.body[2] && (!k || o.sub[k][1] >= o.sub[k-1][3]) && o.sub[k][3] <= o.body[3]-ST_FOOT);
        }
        const float *before_row = 0;
        for (u32 i = 0; i < g_st_count; i++) {
            const st_row *r = &g_st_rows[i];
            if (r->sub != sub && sub == ST_START && r->main) continue;
            if (r->sub != sub) { CHECK(o.row[i][2] == 0 && o.up[i][2] == 0 && o.down[i][2] == 0); continue; }
            seen++;
            u32 *value = st_value(i), before = *value, running = *r->value;
            CHECK(click(&l, o.up[i]) == ST_NONE);        /* nothing of the page is live while it is closed */
            CHECK(!!o.track[i][2] == (st_slides(r) || r->kind == ST_COLOR));
            if (r->kind == ST_COLOR) *value = before = running = 0x010203;      /* RESET has something to do */
            CHECK(o.row[i][3] <= o.body[3]-ST_FOOT && o.row[i][0] >= o.body[0] && o.up[i][2] <= o.body[2]);
            CHECK(o.row[i][1] >= (before_row ? before_row[3] : o.sub[0][1]));
            before_row = o.row[i];
            CHECK(st_row_at(&o, o.row[i][0]+1, o.row[i][1]+1) == (int)i);
            int hit = click(&o, r->kind == ST_TOGGLE || r->kind == ST_COLOR || st_next(r, before, 1) != before ? o.up[i] : o.down[i]);
            CHECK(st_apply(hit) == (int)i && *value != before);
            if (r->when == ST_RESTART) CHECK(*r->value == running && st_pending(i));   /* what runs is left alone */
            else CHECK(*r->value != running && !st_pending(i));
            for (u32 k = 0; k < g_st_count; k++) if (k != i) CHECK(!st_pending(k));
            if (r->kind == ST_COLOR) before = g_co_default[r->value-g_co];
            *value = before;
            CHECK(!st_pending(i));
        }
    }
    CHECK(seen == g_st_count && seen == added);
    /* START has the main switches first; their names lead to their sub-tabs, their buttons work there as on those */
    CHECK(st_arrange(&o, page, screen, 1, 1, ST_START, 0));
    u32 mains = 0;
    for (u32 i = 0; i < g_st_count; i++) if (g_st_rows[i].main) {
        CHECK(st_row_of(ST_START, (int)mains) == (int)i && g_st_rows[i].kind == ST_TOGGLE && g_st_rows[i].sub != ST_START);
        CHECK(!strcmp(st_heading(ST_START, i) ? st_heading(ST_START, i) : "", mains ? "" : "MAIN SWITCHES"));
        CHECK(o.row[i][2] > 0 && st_hit(&o, o.row[i][0]+3, o.row[i][1]+3) == ST_SUB0+g_st_rows[i].sub && click(&o, o.up[i]) == ST_UP0+(int)i);
        mains++;
    }
    CHECK(mains == 8);
    CHECK(st_apply(ST_NONE) == -1 && st_apply(ST_TAB) == -1 && st_apply(ST_HITS) == -1);
    u32 i = at("panel","scale"), was = g_panel_scale;
    g_panel_scale = 200; CHECK(st_apply(ST_UP0+(int)i) == -1 && g_panel_scale == 200); g_panel_scale = was;   /* at the end: no write */
}

static void colors(void)
{
    float screen[4] = {0, 0, 1920, 1080}, page[4] = {710, 300, 1210, 780};
    for (int size = 1; size <= 3; size++) for (u32 i = 0; i < g_st_count; i++) {
        const st_row *r = &g_st_rows[i];
        if (r->kind != ST_COLOR) continue;
        st_layout l;
        int k = 0;
        while (st_row_of(ST_COLORS, k) != (int)i) k++;
        CHECK(st_arrange(&l, page, screen, (float)size*.75f, 1, ST_COLORS, k));
        const float *t = l.track[i];
        if (!(t[2] > 0)) { CHECK(st_arrange(&l, page, screen, (float)size*.75f, 1, ST_COLORS, 99)); }
        float w = (t[2]-t[0])/CO_COLUMNS, h = (t[3]-t[1])/CO_SHADES;
        CHECK(w == (float)(int)w && h == (float)(int)h && w >= 5 && h >= 4 && t[2] < l.up[i][0] && t[1] >= l.row[i][1] && t[3] <= l.row[i][3]);
        for (u32 c = 0; c < CO_CELLS; c++) {
            float x = t[0]+w*((float)(c%CO_COLUMNS)+.5f), y = t[1]+h*((float)(c/CO_COLUMNS)+.5f);
            CHECK(st_hit(&l, x, y) == ST_TRACK0+(int)i && st_cell_at(&l, i, x, y) == c);
            int changed = st_slide(i, st_cell_at(&l, i, x, y));
            CHECK((changed == (int)i || changed < 0) && *r->value == g_co_cells[c]);
            sbuf b = SBUF(24); st_ini_text(&b, i); CHECK(co_parse(b.b, 1) == g_co_cells[c]);
        }
        CHECK(st_cell_at(&l, i, -50, -50) == 0 && st_cell_at(&l, i, 9000, 9000) == CO_CELLS-1);
        CHECK(st_apply(ST_UP0+(int)i) == (int)i && *r->value == g_co_default[r->value-g_co] && st_apply(ST_UP0+(int)i) == -1);
    }
    for (u32 a = 0; a < CO_CELLS; a++) for (u32 b = 0; b < a; b++) CHECK(g_co_cells[a] != g_co_cells[b]);
    CHECK(co_parse("#1e8cFF", 7) == 0x1E8CFF && co_parse(" 1E8CFF ; blue", 7) == 0x1E8CFF);
    CHECK(co_parse("", 7) == 7 && co_parse("red", 7) == 7 && co_parse("12345", 7) == 7 && co_parse("1234567", 7) == 7 && co_parse("12345G", 7) == 7);
    CHECK(co_shade(0x6480C8, -255) == 0 && co_shade(0x6480C8, 255) == 0xFFFFFF && co_shade(0x6480C8, 0) == 0x6480C8);
}

static int hint_is(u32 row, int unsaved, const char *part)
{
    sbuf b = SBUF(160);
    st_hint(&b, ST_PANELS, (int)row, unsaved);
    if (strstr(b.b, part)) return 1;
    printf("hint: %s\n", b.b); return 0;
}
static int ini_is(u32 row, const char *text) { sbuf b = SBUF(64); st_ini_text(&b, row); return !strcmp(b.b, text); }
static int shows(u32 row, const char *text) { sbuf b = SBUF(24); st_value_text(&b, row); return !strcmp(b.b, text); }

static void words(void)
{
    u32 los = at("los","enabled"), tap = at("los","alt_double_tap"), orders = at("orders","enabled"), rail = at("rail","redraw");
    u32 log = at("events","enabled"), hits = at("events","offscreen_only"), font = at("panel","font"), names = at("objectives","names");
    CHECK(hint_is((u32)-1, 0, "Changes are saved") && hint_is((u32)-1, 1, "could not") && hint_is(tap, 0, "Double-tap again"));
    /* switched off for the next start: what runs keeps working, what will not start says so */
    g_st_want[los] = 0;
    CHECK(st_blocker(tap, 1) < 0 && st_blocker(tap, 0) == (int)los && st_blocker(orders, 0) < 0);    /* orders do without */
    g_st_want[rail] = 0; CHECK(st_blocker(log, 0) == (int)rail && hint_is(log, 0, "without \"")); g_st_want[rail] = 1;
    CHECK(hint_is((u32)-1, 0, "AFTER RESTART"));
    /* and the other way round */
    g_st_want[los] = 1; g_st_was[los] = 0; g_los_overlay = 0;
    CHECK(st_blocker(tap, 1) == (int)los && hint_is(tap, 0, "restarted with") && st_blocker(orders, 0) < 0 && st_pending(los));
    CHECK(hint_is(los, 0, "Hold left Alt"));
    /* on in dui.ini, switched off by a failed install or a fault guard */
    g_st_was[los] = 1;
    CHECK(hint_is(los, 0, "because of a problem") && hint_is(orders, 0, "The current order"));
    g_los_overlay = 1;
    /* two levels up */
    g_rail_redraw = 0; CHECK(st_blocker(hits, 1) == (int)rail && st_blocker(log, 0) < 0); g_rail_redraw = 1;
    g_st_want[font] = 0; CHECK(ini_is(font, "") && shows(font, "BUILT-IN"));
    g_st_want[font] = 1; CHECK(ini_is(font, "BOMBARD_.ttf") && shows(font, "BOMBARDIER"));
    CHECK(ini_is(names, "0")); g_st_want[names] = 1; CHECK(ini_is(names, "blue")); g_st_want[names] = 2; CHECK(ini_is(names, "red"));
    remember("own.ttf", 1); CHECK(ini_is(font, "own.ttf") && ini_is(names, "red") && !st_pending(names));
    remember("", -1); CHECK(ini_is(font, "") && ini_is(names, "0"));
    g_st_want[font] = 1; CHECK(ini_is(font, "own.ttf") && st_pending(font));
    memcpy(g_panel_font_file, "BOMBARD_.ttf", 13); remember("BOMBARD_.ttf", -1);
    CHECK(shows(at("events","merge_ms"), "15 s") && shows(at("events","sound_cooldown_ms"), "1.5 s") && shows(at("los","budget_us"), "3 ms"));
    u32 keep = g_events_merge_ms; g_events_merge_ms = 0; CHECK(shows(at("events","merge_ms"), "OFF")); g_events_merge_ms = keep;
}

/* A module made for another library version: its rows and the page itself say so. */
static void texts(void);
static void versions(void)
{
    static wg_module old = {.library = WG_LIBRARY_AT(WG_LIBRARY_MAJOR+1,2), WG_ROWS(minimap_rows), .on = &g_minimap_compass};
    u32 compass = at("minimap","compass"), los = at("los","enabled");
    CHECK(!st_misfit(compass));
    g_modules[WF_MINIMAP] = &old;
    CHECK(st_misfit(compass) == WF_MINIMAP && !st_misfit(los) && hint_is(los, 0, "Hold left Alt"));
    char expect[80]; snprintf(expect, sizeof expect, "MINIMAP stays off: it was made for library version %d.2, this is %d.%d.", WG_LIBRARY_MAJOR+1, WG_LIBRARY_MAJOR, WG_LIBRARY_MINOR);
    CHECK(hint_is(compass, 0, expect) && hint_is((u32)-1, 0, expect) && hint_is((u32)-1, 1, "could not"));
    g_st_want[los] ^= 1; CHECK(hint_is((u32)-1, 0, "AFTER RESTART")); g_st_want[los] ^= 1;
    texts();
    old.library = 0;
    CHECK(hint_is(compass, 0, "does not say which library version"));
    texts();
    old.library = WG_LIBRARY; CHECK(!st_misfit(compass) && hint_is((u32)-1, 0, "Changes are saved"));
    g_modules[WF_MINIMAP] = 0;
}

static void sliders(void)
{
    float screen[4] = {0, 0, 1920, 1080}, page[4] = {710, 300, 1210, 780};
    for (u32 i = 0; i < g_st_count; i++) {
        const st_row *r = &g_st_rows[i];
        if (!st_slides(r)) continue;
        st_layout l;
        CHECK(st_arrange(&l, page, screen, 1, 1, r->sub, 0));
        u32 n = st_steps(r), *value = st_value(i), before = *value;
        CHECK(n > 1 && st_step_at(&l, i, -100) == 0 && st_step_at(&l, i, 5000) == n-1);
        for (u32 k = 0; k < n; k++) {
            float knob[4];
            st_knob(&l, i, k, knob);
            CHECK(knob[0] >= l.track[i][0] && knob[2] <= l.track[i][2]+1);
            CHECK(st_step_near(r, st_step(r, k)) == k);
            CHECK(n > 40 || st_step_at(&l, i, (knob[0]+knob[2])/2) == k);       /* the knob is where dragging it puts it */
            *value = before;
            CHECK(st_slide(i, k) == (st_step(r, k) == before ? -1 : (int)i) && *value == st_step(r, k));
        }
        CHECK(st_step(r, 0) == (r->listed ? r->list[0] : r->lo) && st_step(r, n-1) == (r->listed ? r->list[r->listed-1] : r->hi));
        *value = before;
    }
    CHECK(st_step_near(find("scale"), 127) == 10 && st_step_near(find("grid_m"), 0) == 0);
}

static void texts(void)     /* at the page's least width: two lines hold every hint, and a row its name and mark */
{
    static const float sizes[] = {0.75f, 1, 1.35f, 2, 3};
    for (u32 k = 0; k < sizeof sizes/sizeof sizes[0]; k++) {
        float s = sizes[k];
        const pf_size *small = pf_pick(11*s), *text = pf_pick(12*s);
        for (u32 i = 0; i < g_st_count; i++) {
            const st_row *r = &g_st_rows[i];
            sbuf b = SBUF(160);
            float width = (ST_WIDTH-2*ST_PAD)*s;
            st_hint(&b, r->sub, (int)i, 0);
            u32 cut = st_break(small, b.b, width);
            if (wd_text_w(small, b.b+(cut ? cut+1 : 0)) > width) { printf("%s at %.2f: ", b.b, s); CHECK(!"the hint fits two lines"); }
            float room = width-ST_SIDE*s-(r->kind == ST_COLOR ? ST_VALUE : 0)*s-(ST_CONTROL+ST_PAD+20+(st_slides(r) ? ST_VALUE : 0))*s;
            float name = wd_text_w(text, r->label)+(r->when == ST_RESTART ? wd_text_w(small, "AFTER RESTART")+8*s : 0);
            if (name > room) { printf("%s at %.2f (%.0f of %.0f): ", r->label, s, name, room); CHECK(!"the name fits"); }
        }
    }
}

static void bounds(void)   /* odd windows and native rectangles: always on screen, or refused */
{
    static const float screens[][2] = {{800,600},{1024,768},{1280,720},{1920,1080},{2560,1440},{3840,2160},{5120,1440}};
    for (u32 k = 0; k < sizeof screens/sizeof screens[0]; k++) for (int s4 = 3; s4 <= 12; s4++) for (int p = 0; p < 5; p++) for (int sub = 0; sub < ST_SUBS; sub++) {
        float w = screens[k][0], h = screens[k][1], s = s4/4.0f, screen[4] = {0, 0, w, h};
        const float pages[5][4] = {{w/2-250,h/4,w/2+250,h*3/4}, {0,0,w,h}, {w/2-250,10,w/2+250,h-10},
                                   {w-120,h/3,w+300,h/2}, {-400,h-20,-10,h+300}};
        st_layout l;
        if (!st_arrange(&l, pages[p], screen, s, 1, sub, 0)) { CHECK(w < 1024); continue; }
        CHECK(l.s == s || l.s*ST_WIDTH > w-1 || l.s*500 > h-ST_FOOT*l.s*4);     /* smaller than asked only if it must be */
        u32 all = 0;
        for (u32 i = 0; i < g_st_count; i++) all += g_st_rows[i].sub == sub || (sub == ST_START && g_st_rows[i].main);
        int last = l.scrolls;
        for (int at = 0; at <= last; at++) {
            CHECK(st_arrange(&l, pages[p], screen, s, 1, sub, at) && l.scroll == at && l.scrolls == last);
            CHECK(l.tab[0] >= 0 && l.tab[1] >= 0 && l.tab[2] <= w && l.tab[3] <= h);
            CHECK(l.body[0] >= 0 && l.body[1] >= l.tab[3] && l.body[2] <= w+.5f && l.body[3] <= h+.5f);
            u32 shown = 0;
            for (u32 i = 0; i < g_st_count; i++) if (l.row[i][2] > 0) {
                CHECK(g_st_rows[i].sub == sub || (sub == ST_START && g_st_rows[i].main));
                CHECK(l.row[i][3] <= l.body[3]-(float)(int)(ST_FOOT*l.s) && l.row[i][1] >= l.body[1]+ST_HEAD*l.s-1 && l.row[i][0] >= l.sub[0][2] && l.row[i][2] <= l.body[2]);
                if (l.scrolls) CHECK(l.row[i][2] <= l.bar[0]);
                shown++;
            }
            CHECK(shown >= 3 && (last || shown == all));
            if (last) {
                CHECK(l.bar[2] <= l.body[2] && l.thumb[1] >= l.bar[1] && l.thumb[3] <= l.bar[3]+1 && l.thumb[3]-l.thumb[1] >= 10);
                CHECK(st_scroll_at(&l, (l.thumb[1]+l.thumb[3])/2) == at);       /* the thumb is where dragging it puts it */
            } else CHECK(!l.bar[2]);
            if (at == last) {
                int end = -1;
                for (u32 i = 0; i < g_st_count; i++) if (g_st_rows[i].sub == sub) end = (int)i;
                CHECK(l.row[end][2] > 0);                                       /* the end can be reached */
            }
        }
        CHECK(st_arrange(&l, pages[p], screen, s, 1, sub, 99) && l.scroll == last);
        CHECK(st_arrange(&l, pages[p], screen, s, 1, sub, -5) && !l.scroll);
        CHECK(l.sub[ST_SUBS-1][3] <= l.body[3]-(float)(int)(ST_FOOT*l.s));
    }
}

static int show_scroll, show_drag; static u32 show_step;
static void show(const float *page, float s, int open, int sub, int hover, int row, int unsaved)
{
    static float screen[4] = {0, 0, W, H};
    st_layout l;
    CHECK(st_arrange(&l, page, screen, s, open, sub, show_scroll));
    pdraw d = {0, 0, l.s, 0, 0};
    g_pb_n = g_pb_dropped = 0;
    if (!open) fill(page[0], page[1], page[2], page[3], 0x303828);
    st_draw(&d, &l, hover, row, unsaved, show_drag, show_step);
    CHECK(!g_pb_dropped);
    flush();
}

static void save(const char *path)
{
    FILE *f = fopen(path, "wb");
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) for (int k = 0; k < 3; k++) fputc((int)(fb[y][x][k]*255+0.5f), f);
    fclose(f);
}

int main(void)
{
    configure();
    steps(); clicks(); colors(); sliders(); texts(); words(); versions(); bounds();
    fill(0, 0, W, H, 0x5B6650);
    u32 compass = at("minimap","compass"), los = at("los","enabled"), opacity = at("los","opacity");
    g_st_want[compass] = 0; g_st_want[at("panel","font")] = 0;
    show((float[4]){20, 30, 620, 700}, 1, 1, ST_PANELS, ST_UP0+(int)compass, (int)compass, 0);
    show((float[4]){650, 30, 1250, 700}, 1, 1, ST_LABELS, ST_SUB0+ST_SIGHT, -1, 0);
    g_st_want[los] = 0; g_los_overlay = 0; g_los_overlay_grid_metres = 0;
    show((float[4]){20, 840, 620, 1500}, 1, 1, ST_SIGHT, ST_UP0+(int)opacity, (int)opacity, 0);
    show((float[4]){650, 840, 1250, 1500}, 1, 1, ST_LOG, ST_NONE, -1, 1);
    save("build/settings.ppm");
    /* as in a 1600x1200 or so game: the picture of the laptop's screen is 777x602 at the HUD scale 0.9 */
    static const float seen[4] = {25, 25, 802, 627}, whole[4] = {0, 0, 827, 652};
    remember("BOMBARD_.ttf", -1); g_los_overlay = 1; g_st_want[los] = 1; g_los_overlay_grid_metres = 100;
    for (int k = 0; k < 2; k++) {
        fill(0, 0, W, H, 0x5B6650);
        st_layout l;
        CHECK(st_arrange(&l, whole, seen, 0.9f*(float)g_menu_scale/100, 1, k ? ST_LOG : ST_START, k ? 5 : 0));
        CHECK(l.s > 1.3f);                                     /* readable */
        pdraw d = {0, 0, l.s, 0, 0};
        u32 merge = at("events","merge_ms");
        g_pb_n = g_pb_dropped = 0;
        st_draw(&d, &l, ST_NONE, k ? (int)merge : (int)at("panel","menu_scale"), 0, k ? ST_TRACK0+(int)merge : 0, 2);
        CHECK(!g_pb_dropped);
        flush();
        save(k ? "build/settings-log.ppm" : "build/settings-start.ppm");
    }
    fill(0, 0, W, H, 0x5B6650);
    g_co[CO_REVERSE] = 0xFF35B5; g_co[CO_FAST] = 0x123456;
    for (int k = 0; k < 2; k++) {
        static const float seen2[4] = {25, 25, 802, 627}, whole2[4] = {0, 0, 827, 652};
        st_layout l;
        CHECK(st_arrange(&l, whole2, seen2, 0.9f*1.4f, 1, ST_COLORS, k*99));
        pdraw d = {0, 0, l.s, 0, 0};
        fill(0, 0, W, H, 0x5B6650);
        g_pb_n = g_pb_dropped = 0;
        st_draw(&d, &l, ST_NONE, (int)at("colors", k ? "los_supply" : "reverse"), 0, 0, 0);
        CHECK(!g_pb_dropped);
        flush();
        save(k ? "build/settings-colors-end.ppm" : "build/settings-colors.ppm");
    }
    static const wg_module newer = {.library = WG_LIBRARY_AT(WG_LIBRARY_MAJOR+1,0), WG_ROWS(minimap_rows), .on = &g_minimap_compass};
    g_modules[WF_MINIMAP] = &newer;
    fill(0, 0, W, H, 0x5B6650);
    show((float[4]){20, 30, 620, 700}, 1, 1, ST_PANELS, ST_NONE, (int)compass, 0);
    show((float[4]){650, 30, 1250, 700}, 1, 1, ST_LABELS, ST_NONE, -1, 0);
    save("build/settings-library.ppm");
    if (!fails) puts("options page: steps, clicks and bounds checked; render in build/settings.ppm");
    return fails ? 1 : 0;
}
