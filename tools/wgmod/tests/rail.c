/* Host render/input regression for the right HUD, with the same software
 * rectangle and batch rasterisers as the bottom-panel regression. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned int u32;
typedef unsigned char u8;
#define THISCALL
typedef void (*fn_void)(void *);
typedef void *(*fn_ptr)(void *);
typedef float (*fn_float)(void *);

#define W 960
#define H 720
static float fb[H][W][3];
static long rect_calls;

static void blend(int x, int y, u32 argb)
{
    if (x < 0 || y < 0 || x >= W || y >= H) return;
    float a = (argb >> 24) / 255.0f;
    float c[3] = {((argb >> 16) & 255) / 255.0f, ((argb >> 8) & 255) / 255.0f, (argb & 255) / 255.0f};
    for (int k = 0; k < 3; k++) fb[y][x][k] = fb[y][x][k] * (1 - a) + c[k] * a;
}

static void host_fill(void *drawer, void *ctx, const float *r, const u8 *c, int layer)   /* c is B,G,R,A */
{
    (void)drawer; (void)ctx; (void)layer;
    rect_calls++;
    u32 argb = (u32)c[0] | (u32)c[1] << 8 | (u32)c[2] << 16 | (u32)c[3] << 24;
    for (int y = (int)r[1]; y < (int)r[3]; y++)
        for (int x = (int)r[0]; x < (int)r[2]; x++) blend(x, y, argb);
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
static int g_panel_redraw = 1;
#define PANEL_NO_GAME
static int g_panel_detail_always;

/* A full queue mid-draw: the host stands in for the engine flush by rasterising what is queued (test_spill). */
static int test_spill(void);
#define PB_SPILL(d) test_spill()
#define WG_HOST_NOGUARD   /* guards run their body once: the asm is i386 (tests/crash-log.c covers it) */
#define PW_RENDER test_wide_glyph
#include "lib/fault_guard.h"
#include "modules/panel/panel.h"

static int fails;

/* Stands in for GDI: a hollow box a pixel size square for Chinese characters and kana, nothing for the rest. */
static u32 wide_renders;
static int test_wide_glyph(u32 c, int px, pf_glyph *g, u8 *data, u32 cap)
{
    if (c < 0x3040 || c >= 0xA000) return 0;
    u32 stride = (u32)(px+1)/2, n = 0;
    if (stride*px > cap) return 0;
    memset(g,0,sizeof *g);
    g->adv16 = (unsigned short)(px*16); g->y = (signed char)(1-px); g->w = g->h = (u8)px;
    for (int y = 0; y < px; y++) for (u32 x = 0; x < stride; x++)
        data[n++] = y == 1 || y == px-2 ? 0xFF : x == 0 ? 0x0F : x == stride-1 ? 0xF0 : 0;
    wide_renders++;
    return 1;
}

static int inside(const float *a, const float *b, const float *c, float px, float py)
{
    float e0 = (b[0] - a[0]) * (py - a[1]) - (b[1] - a[1]) * (px - a[0]);
    float e1 = (c[0] - b[0]) * (py - b[1]) - (c[1] - b[1]) * (px - b[0]);
    float e2 = (a[0] - c[0]) * (py - c[1]) - (a[1] - c[1]) * (px - c[0]);
    return (e0 >= 0 && e1 >= 0 && e2 >= 0) || (e0 <= 0 && e1 <= 0 && e2 <= 0);
}

/* Rasterises a vertex/index buffer written by pb_write: each quad's two triangles must cover exactly its rectangle. */
static void raster_batch(const float *v, const void *idx, int idx16, u32 base, u32 n)
{
    for (u32 k = 0; k < n; k++) {
        u32 t[6];
        for (int j = 0; j < 6; j++)
            t[j] = (idx16 ? ((const unsigned short *)idx)[6 * k + j] : ((const u32 *)idx)[6 * k + j]) - base;
        for (int j = 0; j < 6; j++)
            if (t[j] < 4 * k || t[j] >= 4 * k + 4) { printf("FAIL: quad %u uses vertex %u\n", k, t[j]); fails++; return; }
        const float *p[6];
        for (int j = 0; j < 6; j++) p[j] = v + 4 * t[j];
        u32 argb = ((const u32 *)p[0])[3];
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        for (int j = 0; j < 6; j++) {
            if (((const u32 *)p[j])[3] != argb) { printf("FAIL: quad %u mixed colours\n", k); fails++; }
            if (p[j][2] != 1.0f) { printf("FAIL: quad %u z != 1\n", k); fails++; }
            if (p[j][0] < x0) x0 = p[j][0];
            if (p[j][0] > x1) x1 = p[j][0];
            if (p[j][1] < y0) y0 = p[j][1];
            if (p[j][1] > y1) y1 = p[j][1];
        }
        for (int y = (int)y0; y < (int)y1; y++)
            for (int x = (int)x0; x < (int)x1; x++) {
                float px = x + 0.5f, py = y + 0.5f;
                if (inside(p[0], p[1], p[2], px, py) || inside(p[3], p[4], p[5], px, py)) blend(x, y, argb);
                else { printf("FAIL: quad %u leaves pixel %d,%d uncovered\n", k, x, y); fails++; return; }
            }
    }
}

/* Rasterises the queued quads in the engine path's chunks, so 16-bit indices never overflow. */
static void raster_queue(int idx16)
{
    float *v = malloc(16*4*PB_CHUNK);
    void *indices = malloc((idx16 ? 2 : 4)*6*PB_CHUNK);
    for (u32 k = 0; k < g_pb_n; k += PB_CHUNK) {
        u32 n = g_pb_n-k < PB_CHUNK ? g_pb_n-k : PB_CHUNK;
        pb_write(g_pb+k,n,v,indices,idx16,1000,0);
        raster_batch(v,indices,idx16,1000,n);
    }
    free(v); free(indices);
}

static int g_spill_idx16;
static u32 g_spilled;
static int test_spill(void)
{
    g_spilled += g_pb_n;
    raster_queue(g_spill_idx16);
    g_pb_n = 0;
    return 1;
}

static void backdrop(void)
{
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        fb[y][x][0] = 0.23f + 0.04f * ((x / 23 + y / 17) & 1); fb[y][x][1] = 0.26f; fb[y][x][2] = 0.20f;
    }
}


#include "modules/los/los_controls.h"
static int g_los_overlay = 1, los_held = 1;
static int (*g_los_key_state)(void) = (int (*)(void))1;
static int los_input_active(void) { return los_held; }
#include "modules/los/los_rail.h"
#include "modules/events/event_page.h"
#include "modules/rail/rail_layout.h"
static const int page_on = 1;
static const rail_page log_page = {WF_EVENTS, &page_on, "LOG", "EVENT LOG", "BATTLEFIELD LOG", "No events yet", 0, 0};
#include "modules/minimap/minimap_layout.h"

#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n",__LINE__,#c); fails++; } } while (0)

static void render_rail_h(rh_model *m, float scale, const char *name, int hover)
{
    rh_layout l;
    CHECK(rh_arrange(&l,W-8,24,H-24,scale,m));
    CHECK(l.rect[2] == W-8 && l.rect[3] <= H-24);
    CHECK(l.players[2] <= l.rect[0]+l.s);
    for (int i = 1; i <= RH_TIMER; i++) {
        const float *r = l.button[i];
        if (r[2] <= r[0]) continue;
        CHECK(wd_in(l.rect,r[0],r[1]));
        CHECK(r[2] <= l.rect[2] && r[3] <= l.rect[3]);
        CHECK(rh_hit(&l,(r[0]+r[2])/2,(r[1]+r[3])/2) == i);
    }
    CHECK(rh_hit(&l,W-7,25) == RH_NONE);
    CHECK(l.button[m->tool ? RH_MARK0 : RH_TOOL0][2] == 0);
    if (!m->speeds) CHECK(l.button[RH_FASTER][2] == 0);
    if (m->open == 1 && m->count[0]+m->count[1] == 20)
        CHECK(l.players[3] >= l.players[1]+392*l.s);

    static float ref[H][W][3];
    pdraw d = {0,0,l.s,0,0};
    g_panel_batch = 0; backdrop();
    rh_draw(&d,&l,m,hover);
    memcpy(ref,fb,sizeof fb);
    for (int idx16 = 0; idx16 < 2; idx16++) {
        g_panel_batch = 1; backdrop(); g_pb_n = g_pb_dropped = g_spilled = 0; g_spill_idx16 = idx16;
        pdraw batch = {0,0,l.s,0,0};
        rh_draw(&batch,&l,m,hover);
        CHECK(!g_pb_dropped && g_spilled+g_pb_n == d.rects);
        raster_queue(idx16);
        CHECK(memcmp(ref,fb,sizeof fb) == 0);
    }
    char path[100]; snprintf(path,sizeof path,"build/rail-%s.ppm",name);
    FILE *out = fopen(path,"wb"); CHECK(out != NULL);
    if (out) {
        fprintf(out,"P6 %d %d 255\n",W,H);
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++)
            for (int c = 0; c < 3; c++) fputc((int)(fb[y][x][c]*255+0.5f),out);
        fclose(out);
    }
    printf("%s: %.2fx, %u rectangles, both batch index widths match\n",path,l.s,d.rects);
}
static void render_rail(rh_model *m, float scale, const char *name) { render_rail_h(m,scale,name,RH_NONE); }

static void test_minimap(void)
{
    static const float bearings[][2] = {{1,0},{0,1},{-1,0},{0,-1},{0.70710678f,0.70710678f}};
    static const char letters[] = "NESW";
    /* Small/large HUD scales, square/wide minimaps, every quarter turn and an intermediate animation frame. */
    for (int scale_index = 0; scale_index < 3; scale_index++) for (int wide = 0; wide < 2; wide++) {
        float scale = 0.75f+0.5f*scale_index;
        float r[4] = {40,40,40+(wide ? 300 : 180)*scale,40+180*scale};
        const pf_size *font = pf_pick(12*scale);
        for (int angle = 0; angle < 5; angle++) {
            mm_label label[4];
            CHECK(mm_arrange(label,r,scale,font,bearings[angle][0],bearings[angle][1]));
            for (int i = 0; i < 4; i++) {
                const pf_glyph *g = pf_glyph_for(font,letters[i]);
                float x = label[i].x+g->x, y = label[i].y+g->y;
                CHECK(x >= r[0]+7*scale && x+g->w+1 <= r[2]-6*scale);
                CHECK(y >= r[1]+7*scale && y+g->h+1 <= r[3]-6*scale);
                for (int j = 0; j < i; j++) {
                    const pf_glyph *other = pf_glyph_for(font,letters[j]);
                    float ox = label[j].x+other->x, oy = label[j].y+other->y;
                    CHECK(x+g->w+1 < ox || ox+other->w+1 < x || y+g->h+1 < oy || oy+other->h+1 < y);
                }
            }
            if (angle < 4) {
                /* The north label cycles top/right/bottom/left; east is one edge clockwise. */
                for (int i = 0; i < 4; i++) {
                    const pf_glyph *g = pf_glyph_for(font,letters[i]);
                    float x = label[i].x+g->x+g->w*0.5f, y = label[i].y+g->y+g->h*0.5f;
                    int edge = (angle+i)%4;
                    CHECK(edge == 0 ? y < r[1]+20*scale : edge == 1 ? x > r[2]-20*scale :
                          edge == 2 ? y > r[3]-20*scale : x < r[0]+20*scale);
                }
            }
            static float ref[H][W][3];
            pdraw d = {0,0,scale,0,0};
            g_panel_batch = 0; backdrop();
            mm_draw(&d,font,label); memcpy(ref,fb,sizeof fb);
            for (int idx16 = 0; idx16 < 2; idx16++) {
                g_panel_batch = 1; g_pb_n = 0; backdrop();
                mm_draw(&d,font,label); raster_queue(idx16);
                CHECK(!memcmp(ref,fb,sizeof fb));
            }
            if (scale_index == 1 && !wide && angle == 0) {
                FILE *out = fopen("build/minimap-compass.ppm","wb"); CHECK(out != NULL);
                if (out) {
                    fprintf(out,"P6 %d %d 255\n",W,H);
                    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++)
                        for (int c = 0; c < 3; c++) fputc((int)(fb[y][x][c]*255+0.5f),out);
                    fclose(out);
                }
            }
        }
    }
    mm_label label[4];
    const float hidden[4] = {10,10,10,10}, r[4] = {10,10,190,190};
    CHECK(!mm_arrange(label,hidden,1,pf_pick(12),1,0));
    CHECK(!mm_arrange(label,r,0,pf_pick(12),1,0));
    CHECK(!mm_arrange(label,r,1,pf_pick(12),0,0));
    puts("minimap: rotated bearings, HUD scales, rectangular rims and both batch index widths pass");
}

/* Names outside the font's ASCII: conversion, measuring, cutting, drawing and the glyph cache. */
static void test_wide_text(void)
{
    static const unsigned short name[] = {'[','K',']',0x6B66,0x5668,0xE9,0x416,0xD83D,0xDE00,0x3042,' '};
    static const char utf8[] = "[K]\xE6\xAD\xA6\xE5\x99\xA8" "e" "\xD0\x96" "?" "\xE3\x81\x82";
    char out[64];
    CHECK(wg_text(name,11,out,sizeof out) == strlen(utf8) && !strcmp(out,utf8));
    CHECK(wg_text(name,11,out,8) == 6 && !strcmp(out,"[K]\xE6\xAD\xA6"));   /* never half a character */
    const pf_size *f = pf_pick(14);
    float bracket = wd_text_w(f,"[K]");
    CHECK(wd_text_w(f,"[K]\xE6\xAD\xA6\xE5\x99\xA8") == bracket+28);
    CHECK(wd_text_w(f,"\xD0\x96") == wd_text_w(f,"?"));                       /* no font has it */
    CHECK(wd_text_w(f,"[K]\xE6\xAD") == bracket && wd_text_w(f,"\xAD[K]") == bracket);   /* broken: nothing */
    u32 renders = wide_renders;
    for (int i = 0; i < 100; i++) wd_text_w(f,utf8);
    CHECK(wide_renders-renders <= 1);
    /* Cut between characters, with the dots inside the width; both renderers agree in render_rail. */
    pdraw d = {0,0,1,0,0};
    g_panel_batch = 1; g_pb_n = 0;
    float dots = wd_text_w(f,"...");
    float end = wd_text_fit(&d,f,10,40,"\xE6\xAD\xA6\xE5\x99\xA8\xE3\x81\x82\xE3\x81\x82\xE3\x81\x82",28+dots+1,WD_TEXT);
    CHECK(end == 10+28+dots && g_pb_n > 0);
    g_pb_n = 0;
    /* More characters than the cache holds: it starts over and stays right. */
    for (u32 c = 0x4E00; c < 0x4E00+3*PW_SLOTS; c++) {
        char s[4] = {(char)(0xE0|c>>12),(char)(0x80|(c>>6&63)),(char)(0x80|(c&63)),0};
        CHECK(wd_text_w(f,s) == 14);
        CHECK(g_pw_n <= PW_SLOTS*3/4+1 && g_pw_used <= PW_DATA);
    }
    CHECK(wd_text_w(f,"[K]\xE6\xAD\xA6") == bracket+14);
}

/* Game clock: derivation from the raw rules fields, layout and click geometry. */
static void test_clock(void)
{
    rh_model m = {0};
    const int hq[4] = {30,0,15,0};   /* a 60 minute match: half time at 30:00, quarter at 15:00 */
    rh_clock_derive(&m,1,3600.0f,2,hq);
    CHECK(m.has_left && m.has_spent && m.timer_left == 3600 && m.timer_spent == 0);
    rh_clock_derive(&m,1,2699.4f,2,hq);
    CHECK(m.timer_left == 2700 && m.timer_spent == 900);
    rh_clock_derive(&m,1,0.0f,2,hq);
    CHECK(m.timer_left == 0 && m.timer_spent == 3600);
    /* The tick leaves the finished countdown below zero: 0:00, but only once it has run. */
    int ran = 0;
    CHECK(rh_clock_floor(&ran,1,-1) == -1 && !ran);
    CHECK(rh_clock_floor(&ran,1,12.5f) == 12.5f && ran);
    CHECK(rh_clock_floor(&ran,1,-0.1f) == 0 && rh_clock_floor(&ran,2,-1) == -1);
    const int odd[4] = {12,30,6,15};   /* 25 minutes: half 12:30, quarter 6:15 */
    rh_clock_derive(&m,1,600.0f,2,odd);
    CHECK(m.timer_left == 600 && m.timer_spent == 900);
    rh_clock_derive(&m,1,1500.0f,1,odd);   /* half time alone is enough */
    CHECK(m.has_spent && m.timer_spent == 0);
    const int bad[4] = {30,0,9,0};   /* inconsistent pair: no match length, so only the countdown */
    rh_clock_derive(&m,1,1200.0f,2,bad);
    CHECK(m.has_left && !m.has_spent && m.timer_left == 1200);
    rh_clock_derive(&m,1,1200.0f,0,hq);
    CHECK(m.has_left && !m.has_spent);
    rh_clock_derive(&m,1,4000.0f,2,hq);   /* more time left than the whole match: not trusted */
    CHECK(m.has_left && !m.has_spent);
    rh_clock_derive(&m,2,754.9f,0,hq);   /* count-up: elapsed only */
    CHECK(!m.has_left && m.has_spent && m.timer_spent == 754);
    rh_clock_derive(&m,0,10.0f,2,hq);
    CHECK(!m.has_left && !m.has_spent);
    rh_clock_derive(&m,1,-1.0f,2,hq);
    CHECK(!m.has_left && !m.has_spent);
    sbuf b = SBUF(160);
    rh_clock_text(&b,0); CHECK(!strcmp(b.b,"0:00"));
    sb_clear(&b); rh_clock_text(&b,3605); CHECK(!strcmp(b.b,"60:05"));
    sb_clear(&b); rh_clock_text(&b,754); CHECK(!strcmp(b.b,"12:34"));

    /* The block sits above everything else and only a clock with both readings is a button. */
    rh_model plain = {0}; plain.speeds = 6; plain.speed = 3; plain.markers = 1; plain.marker = -1;
    rh_layout a, c;
    CHECK(rh_arrange(&a,W-8,24,H-24,1,&plain));
    CHECK(a.head == 0 && a.timer[2] == 0 && a.button[RH_TIMER][2] == 0);
    rh_model both = plain; rh_clock_derive(&both,1,1800.0f,2,hq);
    CHECK(rh_arrange(&c,W-8,24,H-24,1,&both));
    CHECK(c.head == 30 && c.timer[1] > c.rect[1] && c.timer[3] < c.button[RH_FASTER][1]);
    CHECK(c.rect[3]-c.rect[1] == a.rect[3]-a.rect[1]+30);
    CHECK(c.button[RH_FASTER][1] == a.button[RH_FASTER][1]+30 && c.button[RH_PLAYERS_TOGGLE][1] == a.button[RH_PLAYERS_TOGGLE][1]+30);
    CHECK(rh_hit(&c,(c.timer[0]+c.timer[2])/2,(c.timer[1]+c.timer[3])/2) == RH_TIMER);
    CHECK(rh_hit(&c,(c.timer[0]+c.timer[2])/2,c.button[RH_FASTER][1]+3) == RH_FASTER);
    rh_model left_only = plain; rh_clock_derive(&left_only,1,1800.0f,0,hq);
    CHECK(rh_arrange(&c,W-8,24,H-24,1,&left_only));
    CHECK(c.timer[2] > c.timer[0] && rh_hit(&c,(c.timer[0]+c.timer[2])/2,(c.timer[1]+c.timer[3])/2) == RH_TIMER);
    CHECK(rh_clock_shows_spent(&both) == 0);
    both.timer_view = 1; CHECK(rh_clock_shows_spent(&both) == 1);
    rh_model up = plain; rh_clock_derive(&up,2,90.0f,0,hq); up.timer_view = 0;
    CHECK(rh_clock_shows_spent(&up) == 1);   /* a count-up match has nothing else to show */
    CHECK(rh_arrange(&c,W-8,24,H-24,1,&up) && rh_hit(&c,(c.timer[0]+c.timer[2])/2,(c.timer[1]+c.timer[3])/2) == RH_TIMER);
    /* Squeezed for height, the clock must still fit inside the rail. */
    CHECK(rh_arrange(&c,W-8,24,24+300,1,&both) && c.rect[3] <= 24+300.01f && c.timer[3] <= c.rect[3]);
    render_rail(&both,1,"clock-left");
    both.timer_view = 1; render_rail_h(&both,1,"clock-elapsed-hover",RH_TIMER);
    both.open = 1; both.count[0] = both.count[1] = 10;
    render_rail(&both,1.5f,"clock-roster");
    up.speeds = 0; render_rail(&up,1,"clock-count-up");
}

int main(void)
{
    test_minimap();
    rh_model m = {0};
    m.score[0] = 18420; m.score[1] = 12960;
    m.target[0] = m.target[1] = 25000;
    m.speeds = 6; m.speed = 3; m.markers = 1; m.marker = -1;
    static const char *const gains[][2] = {
        {"[+0]#conquest","+0"}, {"#conquest[+10]","+10"}, {"[-3] #conquest","-3"}, {"#reco2 [+7]","+7"},
        {"12","+12"}, {"#conquest",""}, {"",""},
    };
    for (unsigned i = 0; i < sizeof gains/sizeof *gains; i++) {
        char g[24]; strcpy(g,gains[i][0]); rh_gain_number(g); CHECK(!strcmp(g,gains[i][1]));
    }
    strcpy(m.gain[0],"+12");
    static const char *const names[] = {"Vex","Marlow","Kit","Oduya","Rune","Sable","Tamsin","Ilo","Brandt","Quill"};
    m.count[0] = m.count[1] = 10;
    for (int t = 0; t < 2; t++) for (int i = 0; i < 10; i++) {
        rh_player *p = &m.player[t][i];
        strcpy(p->name,names[(i+t*3)%10]); p->score = 14820/(i+1); p->ping = i ? i*19 : -1; p->state = -1;
    }
    strcpy(m.player[1][3].name,"A very long player name that must be ellipsized");
    {   /* Gone = ping read before and silent RH_GONE_MS; such rows sink in order, and come back if it reads again. */
        static rh_roster r;
        static rh_model g;
        g = m;
        rh_roster_update(&r,&g,1000);
        for (int t = 0; t < 2; t++) for (int i = 0; i < 10; i++) CHECK(!g.player[t][i].gone);
        g = m; g.player[0][2].ping = g.player[0][5].ping = -1;
        rh_roster_update(&r,&g,2000);
        CHECK(!g.player[0][2].gone && !g.player[0][5].gone);
        g = m; g.player[0][2].ping = g.player[0][5].ping = -1;
        rh_roster_update(&r,&g,2000+RH_GONE_MS);
        CHECK(!strcmp(g.player[0][0].name,m.player[0][0].name) && !g.player[0][0].gone);   /* never heard: stays */
        CHECK(!strcmp(g.player[0][2].name,m.player[0][3].name));
        CHECK(!strcmp(g.player[0][8].name,m.player[0][2].name) && g.player[0][8].gone);
        CHECK(!strcmp(g.player[0][9].name,m.player[0][5].name) && g.player[0][9].gone);
        CHECK(!g.player[0][7].gone && !g.player[1][9].gone);
        g = m; g.player[0][5].ping = -1;
        rh_roster_update(&r,&g,9000);
        CHECK(!g.player[0][2].gone && g.player[0][9].gone && !strcmp(g.player[0][9].name,m.player[0][5].name));
        g = m; g.player[0][5].ping = 260; g.player[1][4].ping = 250; g.player[1][6].ping = 249;
        rh_roster_update(&r,&g,9100);
        CHECK(!g.player[0][9].gone);
        g = m; g.player[0][2].ping = g.player[0][5].ping = -1; g.player[1][4].ping = 312; g.player[1][6].ping = 249;
        rh_roster_update(&r,&g,9200);
        rh_roster_update(&r,&g,9200+RH_GONE_MS);
        g.open = 1; render_rail(&g,1.5f,"roster-gone-s150");
        /* The team state, when linked, wins over the ping at once: surrendered with a live ping, left, playing with
         * no ping (host/AI or a slow update), and an unknown state falls back to the ping. */
        static rh_roster r2;
        g = m;
        for (int i = 0; i < 10; i++) g.player[1][i].state = RH_TEAM_PLAYING;
        g.player[1][1].state = RH_TEAM_SURRENDERED; g.player[1][4].state = RH_TEAM_LEFT; g.player[1][4].ping = -1;
        g.player[1][6].ping = -1;
        rh_roster_update(&r2,&g,100);
        CHECK(g.player[1][8].gone && !strcmp(g.player[1][8].name,m.player[1][1].name));
        CHECK(g.player[1][9].gone && !strcmp(g.player[1][9].name,m.player[1][4].name));
        for (int i = 0; i < 8; i++) CHECK(!g.player[1][i].gone);
        CHECK(!strcmp(g.player[1][4].name,m.player[1][6].name));   /* no ping, but playing */
        g = m; g.player[0][3].ping = -1;
        rh_roster_update(&r2,&g,200); rh_roster_update(&r2,&g,200+RH_GONE_MS);
        CHECK(g.player[0][9].gone && !strcmp(g.player[0][9].name,m.player[0][3].name));
        g.player[0][9].state = RH_TEAM_PLAYING;
        rh_roster_update(&r2,&g,300+RH_GONE_MS);
        CHECK(!g.player[0][9].gone);
        /* Two players of one name: only the one whose ping stopped is gone. */
        static rh_roster r3;
        static rh_model twins;
        twins = m;
        memcpy(twins.player[0][4].name,twins.player[0][1].name,sizeof twins.player[0][1].name);
        twins.player[0][1].ping = 40; twins.player[0][4].ping = 50;
        g = twins; rh_roster_update(&r3,&g,100);
        g = twins; g.player[0][4].ping = -1; rh_roster_update(&r3,&g,200);
        g = twins; g.player[0][4].ping = -1; rh_roster_update(&r3,&g,200+RH_GONE_MS);
        CHECK(!g.player[0][1].gone && g.player[0][9].gone && !strcmp(g.player[0][9].name,twins.player[0][4].name));
        /* Chinese names: in both renderers, and in the picture. */
        g = m; g.open = 1;
        strcpy(g.player[0][0].name,"\xE6\xAD\xA6\xE5\x99\xA8 Ivan");
        strcpy(g.player[1][3].name,"[\xE6\xAD\xA6]\xE5\x99\xA8\xE6\xAD\xA6\xE5\x99\xA8\xE6\xAD\xA6\xE5\x99\xA8\xE6\xAD\xA6\xE5\x99\xA8\xE6\xAD\xA6\xE5\x99\xA8\xE6\xAD\xA6");
        render_rail(&g,1.25f,"roster-wide");
    }
    render_rail(&m,1,"collapsed-s100");
    m.dim[1] = 1; render_rail(&m,1.5f,"score-leading"); m.dim[0] = 1; render_rail(&m,1.5f,"score-draw");
    m.dim[0] = m.dim[1] = 0;
    render_rail_h(&m,1,"hover-speed",RH_FASTER);
    render_rail_h(&m,1,"hover-players",RH_PLAYERS_TOGGLE);
    for (int id = RH_FASTER; id <= RH_TIMER; id++) CHECK(id >= RH_TOOL0 && id <= RH_TOOL4 ? !rh_tip(&m,id) : rh_tip(&m,id) != 0);
    CHECK(rh_tip(&m,RH_NONE) == 0);
    m.open = 1; render_rail(&m,1,"roster-s100");
    render_rail(&m,1.5f,"roster-s150");
    m.tool = &los_tool;
    for (int id = RH_TOOL0; id <= RH_TOOL4; id++) CHECK(rh_tip(&m,id) != 0);
    CHECK(los_tool_open()); los_held = 0; CHECK(!los_tool_open()); los_held = 1;
    los_toggle_weapons(); los_toggle_stealth(); los_toggle_front_armor();
    m.lit = los_tool_lit();
    CHECK(los_controls_state() == (LOS_CONTROL_STEALTH|LOS_CONTROL_ARMOR) && m.lit == (1u|1u<<3));
    render_rail(&m,1,"los");
    los_toggle_optics(); CHECK(!(los_controls_state() & LOS_CONTROL_STEALTH));
    CHECK(los_controls_state() & LOS_CONTROL_OPTICS);
    los_toggle_weapons(); CHECK(!(los_controls_state() & (LOS_CONTROL_STEALTH|LOS_CONTROL_OPTICS)));
    CHECK(los_controls_state() & LOS_CONTROL_WEAPONS);
    /* Alt repurposes only the collapse button; hit IDs prevent a press from
     * becoming a roster click when Alt is released before the mouse. */
    rh_layout mesh_layout, idle_layout;
    CHECK(rh_arrange(&mesh_layout,W-8,24,H-24,1,&m));
    const float *mesh_button = mesh_layout.button[RH_TOOL4];
    float mesh_x = (mesh_button[0]+mesh_button[2])/2, mesh_y = (mesh_button[1]+mesh_button[3])/2;
    CHECK(rh_hit(&mesh_layout,mesh_x,mesh_y) == RH_TOOL4);
    int mesh_press = 0; wd_click(&mesh_press,RH_TOOL4,1,0);
    m.tool = 0; CHECK(rh_arrange(&idle_layout,W-8,24,H-24,1,&m));
    CHECK(rh_hit(&idle_layout,mesh_x,mesh_y) == RH_PLAYERS_TOGGLE);
    CHECK(!wd_click(&mesh_press,RH_PLAYERS_TOGGLE,2,0));
    m.tool = &los_tool; los_tool_click(4); m.lit = los_tool_lit(); CHECK(m.lit & 1u<<4);
    render_rail_h(&m,1,"los-mesh-hover",RH_TOOL4);
    m.speeds = 0; m.open = 1; render_rail(&m,1.5f,"multiplayer");
    render_rail(&m,2,"fit-gap");

    m.tool = 0; m.speeds = 6; m.open = 2; rail_page_add(&log_page); rail_page_add(&log_page);
    CHECK(g_rail_page[0] == &log_page && !g_rail_page[1]);
    m.pages = g_rail_page; m.pages_on = 1;
    static rail_lines lines; m.lines = &lines;
    eq_queue events = {0}; eq_lines(&events,&lines);
    render_rail(&m,1,"event-log-empty");
    for (u32 i = 0; i < 20; i++) {
        float pos[3] = {100+(float)i,200,30};
        char text[EQ_TEXT]; u32 kind = i%EQ_KINDS;
        snprintf(text,sizeof text,"%s%s",eq_labels[kind],kind == EQ_DAMAGED || kind == EQ_DESTROYED ? ": LEOPARD 2A5" : "");
        eq_push(&events,kind,text,kind == EQ_HALF || kind == EQ_QUARTER ? 0 : pos,1000+i*5000,0);
    }
    eq_push(&events,EQ_BEACON,events.row[0].text,events.row[0].position,96500,3000);
    eq_lines(&events,&lines);
    render_rail_h(&m,1,"event-log-s100",RH_LINE0);
    render_rail_h(&m,1.5f,"event-log-s150",RH_LINE0);
    /* Twenty long lines are more quads than the queue holds (about 39,000 already at 1.25x): nothing may be lost,
     * and the picture must not depend on where the queue filled up. */
    eq_queue busy = {0};
    for (u32 i = 0; i < 20; i++) {
        float pos[3] = {100+(float)i,200,30};
        char text[EQ_TEXT];
        snprintf(text,sizeof text,"Unit suppressed: BRADLEY M2A2 ODS %u COMMAND",i);
        eq_push(&busy,EQ_SUPPRESSED,text,pos,1000+i*5000,0);
        busy.row[0].count = 12;
    }
    eq_lines(&busy,&lines);
    render_rail_h(&m,2,"event-log-spill",RH_NONE);
    CHECK(g_spilled > 0);
    eq_lines(&events,&lines);
    rh_layout log_layout;
    CHECK(rh_arrange(&log_layout,W-8,24,H-24,1,&m));
    CHECK(log_layout.line_count == 20 && log_layout.players[3] <= log_layout.rect[3]);
    for (u32 i = 0; i < events.count; i++) {
        float x = log_layout.players[0]+50, y = log_layout.players[1]+(30+17*i+8)*log_layout.s;
        CHECK(rh_line_hit(&log_layout,x,y) == (events.row[i].located ? (int)i : -1));
        CHECK(rh_hit(&log_layout,x,y) == (events.row[i].located ? RH_LINE0+(int)i : RH_NONE));
    }
    CHECK(rh_line_hit(&log_layout,log_layout.players[0]+5,log_layout.players[1]+5) == -1);
    m.open = 0;
    CHECK(rh_cycle(0,1) == 1 && rh_cycle(1,1) == 2 && rh_cycle(2,1) == 0);
    CHECK(rh_cycle(1,0xA) == 3 && rh_cycle(3,0xA) == 5 && rh_cycle(5,0xA) == 0);   /* past pages that are off */
    test_clock();
    test_wide_text();
    {
        /* A new event row moves no control: the press under way survives it. A tool opening does not. */
        rh_layout a = log_layout, b = log_layout;
        b.line_count++; b.clickable = 0; b.players[3] += 17;
        CHECK(rh_same_controls(&a,&b));
        b.tool = &los_tool; CHECK(!rh_same_controls(&a,&b));
    }
    CHECK(rh_cycle(0,0) == 1 && rh_cycle(1,0) == 0);
    rh_layout l;
    CHECK(rh_arrange(&l,1280,200,480,1.5f,&m));
    CHECK(l.rect[2] == 1280 && l.rect[3] <= 480.01f && l.s < 1);
    CHECK(!rh_arrange(&l,1280,200,250,1,&m));
    CHECK(!rh_arrange(&l,1280,200,100,1,&m));
    int pressed = 0;
    CHECK(!wd_click(&pressed,RH_TOOL0,2,0)); /* release without press */
    CHECK(!wd_click(&pressed,RH_TOOL0,1,0));
    CHECK(!wd_click(&pressed,RH_TOOL0,0,0)); /* hovering does not repeat */
    CHECK(wd_click(&pressed,RH_TOOL0,2,0) == RH_TOOL0);
    CHECK(!wd_click(&pressed,RH_TOOL0,2,0));
    wd_click(&pressed,RH_MARK0,1,0);
    CHECK(!wd_click(&pressed,RH_MARK1,2,0)); /* release elsewhere */
    wd_click(&pressed,RH_TOOL1,1,0);
    wd_click(&pressed,RH_TOOL1,0,1); /* modal/consumed event cancels */
    CHECK(!wd_click(&pressed,RH_TOOL1,2,0));
    printf("rail regression: %s\n",fails ? "FAILED" : "passed");
    return fails ? 1 : 0;
}
