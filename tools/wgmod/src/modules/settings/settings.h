/* The mod's page in the game's options menu (tools/re/options-menu-notes.md).
 *
 * The menu's five pages are plain widgets, the same ones from the main menu and from the Escape menu in battle. Its tab
 * buttons are nine hardcoded slots, all in use, so ours is drawn on the page: a tab in its top right corner. While
 * ours is open the native page is neither drawn nor given input; it stays alive underneath and comes back when ours
 * closes. Clicking a native tab closes ours too (the menu's button listener), as does leaving the menu.
 *
 * The menu is a picture of a laptop, and the pages are drawn into a picture of their own that fills its screen: they are
 * laid out from that picture's corner, while the mouse comes in screen coordinates.
 *
 * Changes go to the live variables, or for the next start (settings_layout.h), and to dui.ini through WritePrivateProfileStringA, which leaves
 * the file's comments and other keys alone. Requires rail.h and patch.h. */
#ifndef WGMOD_SETTINGS_H
#define WGMOD_SETTINGS_H

#include "settings_layout.h"

#define ST_LISTENER_VT  0x01A05770      /* options menu, its buttons' listener: slot 0 (button, id), ret 8 */
#define ST_LISTENER     0x01238C80
#define ST_OFFSCREEN_VT 0x01A09B2C      /* TUIOutgameOffscreenContainer: its children are drawn into a picture */
#define ST_BEZEL        28              /* the laptop's frame and its shadow lie over the picture's edges */
#define ST_WHEEL_ROWS   3               /* rows per notch of the wheel */
#define ST_TAB_IDS      5               /* ids 0..4 are the five pages; Credits, Apply and the rest follow */

/* A page's vtable, where it keeps the menu's main container, and its own draw and input. */
static const struct { u32 vt, container, draw, input; } g_st_pages[] = {
    {0x01A05508,0x100,0x01243220,0x010D4780},   /* gameplay */
    {0x01A05578,0x100,0x01243220,0x010D4780},   /* video */
    {0x01A055F8,0x100,0x01243220,0x010D4780},   /* audio */
    {0x01A05668,0x100,0x01243220,0x010D4780},   /* interface */
    {0x01A05AE8,0x06C,0x01243410,0x010C5290},   /* controls */
};
#define ST_PAGES (sizeof g_st_pages/sizeof g_st_pages[0])

typedef void (THISCALL *st_input_fn)(void *, void *, u8 *);
typedef void (THISCALL *st_listener_fn)(void *, void *, u32);

/* What each page had before. */
static struct { fn_panel_draw draw; st_input_fn input; } g_st_native[ST_PAGES];
static st_listener_fn g_st_native_button;

IMPORT BOOL WINAPI WritePrivateProfileStringA(const char *, const char *, const char *, const char *);

/* UI thread only. page: compared, never followed. */
static struct {
    const void *page; u32 tick; int open, sub, drawn, pressed, hover, row, unsaved; float at[2]; st_layout l;
    int scroll[ST_SUBS];                /* kept while the game runs */
    int wheel;                          /* turned, not yet a whole row */
    st_hold hold;
    int drag; u32 drag_step;            /* the slider held (ST_TRACK0..) or ST_SCROLL, and the step it is at */
    float rect[4], seen[4], s;          /* what the page was laid out in, to do it again after scrolling */
} g_st;
static int g_st_batch = 1;      /* the batched path works in this menu too; apart from the battle HUD's own switch */
static u32 g_st_logged;

/* Only these vtables lead here, so the first entry's functions are as good as any for a page none matches. */
static u32 st_page_index(const void *w)
{
    for (u32 i = 0; i < ST_PAGES; i++) if (*(const u32 *)w == g_st_pages[i].vt) return i;
    return 0;
}

static void st_close(void) { g_st.open = g_st.pressed = g_st.hover = g_st.drag = g_st.wheel = g_st.hold.hit = 0; g_st.row = -1; }
static int st_lay_out(void)
{
    int ok = st_arrange(&g_st.l,g_st.rect,g_st.seen,g_st.s*(float)g_menu_scale/100,g_st.open,g_st.sub,g_st.scroll[g_st.sub]);
    if (ok && g_st.open) g_st.scroll[g_st.sub] = g_st.l.scroll;
    return ok;
}

/* Where the page can be seen, in its own coordinates, and where those start on the screen. The picture's container takes
 * its parent's corner off the mouse (0x129AD70); without one the page is on the screen itself. [w+8] is the parent's child
 * list, 0x54 into the parent (0x10C1EC0). */
static int st_visible(u8 *w, float s, float *seen, float *at)
{
    float in = 0;
    u8 *box = 0;
    for (int i = 0; i < 24; i++) {
        u8 *list = *(u8 **)(w+8);
        if (!list) break;
        if (!readable(list-0x54,0x24)) return 0;
        u8 *up = list-0x54;
        if (box) { at[0] = ((float *)(up+0x14))[0]; at[1] = ((float *)(up+0x14))[1]; break; }
        w = up;
        if (*(u32 *)w == ST_OFFSCREEN_VT) box = w;
    }
    if (!box) at[0] = at[1] = 0; else in = ST_BEZEL*s;
    const float *r = (const float *)(w+0x14);
    for (int i = 0; i < 4; i++) seen[i] = r[i]+(i < 2 ? in : -in);
    return seen[2]-seen[0] > 300 && seen[2]-seen[0] < 20000 && seen[3]-seen[1] > 200 && seen[3]-seen[1] < 20000;
}

/* The menu style's 2D drawer and scale: what the pages' own Draw uses for its frame (0x1243249..0x124327B). */
static void *st_drawer(u8 *w, u32 page, float *scale)
{
    u8 *c = *(u8 **)(w+g_st_pages[page].container);
    u8 *res = readable(c,0x20) ? *(u8 **)(c+0x1C) : 0;
    u8 *style = readable(res,0x74) ? *(u8 **)(res+0x70) : 0;
    u8 *guide = readable(style,4) ? *(u8 **)style : 0;
    u8 *parts = readable(guide,0x14) ? *(u8 **)(guide+0x10) : 0;
    if (!readable(parts,0x20)) return 0;
    void *drawer = *(void **)(parts+0x10), *so = *(void **)(parts+0x1C);
    if (!readable(drawer,0x10) || !readable(so,4) || !vt_ptr(*(void **)so)) return 0;
    *scale = ((fn_float)(**(void ***)so))(so);
    return drawer;
}

static void st_log_page(u32 page, const float *r, const float *seen, const float *at, float s)
{
    if (!first_time(&g_st_logged,page)) return;
    sbuf b = SBUF(200);
    sb_s(&b,"dui: options page "); sb_u(&b,page); sb_s(&b," rect");
    for (int i = 0; i < 4; i++) { sb_s(&b,i ? "," : " "); sb_f(&b,r[i],1); }
    sb_s(&b,", visible");
    for (int i = 0; i < 4; i++) { sb_s(&b,i ? "," : " "); sb_f(&b,seen[i],1); }
    sb_s(&b,", from "); sb_f(&b,at[0],1); sb_s(&b,","); sb_f(&b,at[1],1);
    sb_s(&b,", scale "); sb_f(&b,s,2);
    sb_log(&b);
}

/* Before the native draw: notices another page, or the menu opened again. */
static void st_follow(const void *w)
{
    u32 now = GetTickCount();
    if (w != g_st.page || now-g_st.tick > 1000) { st_close(); g_st.page = w; g_st.unsaved = 0; }
    g_st.tick = now; g_st.drawn = 0;
}

static void st_draw_page(u8 *w, void *ctx)
{
    u32 page = st_page_index(w);
    float s = 0;
    void *drawer = ctx ? st_drawer(w,page,&s) : 0;
    const float *r = (const float *)(w+0x14);
    float seen[4];
    if (!drawer || !(s > 0 && s <= 8) || !st_visible(w,s,seen,g_st.at)) return;
    memcpy(g_st.rect,r,16); memcpy(g_st.seen,seen,16); g_st.s = s;
    if (!st_lay_out()) return;
    st_log_page(page,r,seen,g_st.at,s);
    pf_load_once();
    pdraw d = {drawer,ctx,g_st.l.s,0,0};
    int batch = g_panel_batch;
    g_panel_batch = batch && g_st_batch;
    g_pb_n = 0;
    st_draw(&d,&g_st.l,g_st.hover,g_st.row,g_st.unsaved,g_st.drag,g_st.drag_step);
    if (pd_submit(&d,"options page")) { g_st_batch = 0; st_draw(&d,&g_st.l,g_st.hover,g_st.row,g_st.unsaved,g_st.drag,g_st.drag_step); }
    g_panel_batch = batch;
    g_st.drawn = 1;
}

static void THISCALL st_page_draw(void *w, void *ctx)
{
    WG_GUARD(WF_SETTINGS) { st_follow(w); }
    u32 page = st_page_index(w);
    int off = WG_FEATURE_OFF(WF_SETTINGS);
    if (off || !g_st.open || g_st.page != w) g_st_native[page].draw(w,ctx);
    if (off) return;
    WG_GUARD(WF_SETTINGS) { st_draw_page(w,ctx); }
    /* Nothing of ours on screen (a check failed, or a fault): the native page is back with the next frame. */
    if (!g_st.drawn) st_close();
}

static void st_save(int row)
{
    char path[300];
    const st_row *r = &g_st_rows[row];
    path[0] = 0; scat(path,g_dir); scat(path,"dui.ini");
    sbuf v = SBUF(64);
    st_ini_text(&v,(u32)row);
    g_st.unsaved = !WritePrivateProfileStringA(r->section,r->key,v.b,path);
    sbuf b = SBUF(180);
    sb_s(&b,"dui: options page: ["); sb_s(&b,r->section); sb_s(&b,"] "); sb_s(&b,r->key); sb_s(&b,"="); sb_s(&b,v.b);
    if (st_pending((u32)row)) sb_s(&b," (after restart)");
    if (g_st.unsaved) sb_s(&b," (dui.ini not written)");
    sb_log(&b);
}

/* A slider or the scroll bar follows the mouse from the press on it to the release, wherever that is. held: the left button is
 * down in this event. The game also passes on touch events, with the place of the last touch: those never have it. */
static void st_drag(float x, float y, int held, int release)
{
    int bar = g_st.drag == ST_SCROLL;
    u32 row = (u32)(g_st.drag-ST_TRACK0);
    if (bar ? !g_st.l.scrolls : !(g_st.l.track[row][2] > 0)) { g_st.drag = 0; return; }     /* no longer there */
    if (!held && !release) return;
    if (bar) { g_st.scroll[g_st.sub] = st_scroll_at(&g_st.l,y); st_lay_out(); }
    else { g_st.drag_step = g_st_rows[row].kind == ST_COLOR ? st_cell_at(&g_st.l,row,x,y) : st_step_at(&g_st.l,row,x); g_st.row = (int)row; }
    if (!release) return;
    g_st.drag = 0;
    if (!bar && st_slide(row,g_st.drag_step) >= 0) st_save((int)row);
}

/* The wheel's turn since the last event, 120 a notch and less from fine wheels; read and cleared as 0x10E2840 does. */
static void st_wheel(int *turn)
{
    int t = *turn;
    *turn = 0;
    if (t > 1200 || t < -1200) return;
    g_st.wheel += t > -10 && t < 10 ? t*120 : t;       /* in case a notch is 1 */
    int rows = g_st.wheel/(120/ST_WHEEL_ROWS);
    if (!rows) return;
    g_st.wheel -= rows*(120/ST_WHEEL_ROWS);
    g_st.scroll[g_st.sub] = g_st.l.scroll-rows;
    st_lay_out();
}

/* 1: the event is ours and the native page must not see it. The event's fields are as in rail.h. */
static int st_input(const void *w, u8 *event)
{
    if (w != g_st.page || !g_st.drawn || GetTickCount()-g_st.tick > 1000 || !readable(event,0x40)) return 0;
    u32 owner = *(u32 *)(event+0x34);
    int blocked = event[0x2C] || ((event[0x33] || owner) && owner != 2);
    float x = *(float *)(event+0x20)-g_st.at[0], y = *(float *)(event+0x24)-g_st.at[1];
    int left = *(int *)(event+0x38), ours = st_over(&g_st.l,x,y);
    if (g_st.drag && !blocked && left != 1) { st_drag(x,y,event[0x2E],left == 2); event[0x33] = 1; *(u32 *)(event+0x34) = 0; return 1; }
    g_st.drag = 0;
    if (!blocked && ours && g_st.open) st_wheel((int *)(event+0x28));
    int hit = st_held(&g_st.hold,st_hit(&g_st.l,x,y),x,y);
    if (!blocked && left == 1 && hit >= ST_TRACK0 && hit <= ST_SCROLL) {
        g_st.drag = g_st.hover = hit; g_st.pressed = ST_NONE;
        st_drag(x,y,1,0);
        event[0x33] = 1; *(u32 *)(event+0x34) = 0;
        return 1;
    }
    int action = rh_click(&g_st.pressed,hit,left,blocked);
    g_st.hover = blocked ? ST_NONE : hit;
    g_st.row = blocked ? -1 : st_row_at(&g_st.l,x,y);
    if (!blocked && ours) { event[0x33] = 1; *(u32 *)(event+0x34) = 0; }
    if (action == ST_TAB) { int open = !g_st.open; st_close(); g_st.open = open; g_st.drawn = 0; }
    else if (action >= ST_SUB0 && action < ST_DOWN0) { g_st.sub = action-ST_SUB0; g_st.row = -1; g_st.drawn = 0; }
    else {
        int row = st_apply(action);
        if (row >= 0) st_save(row);
        if (row >= 0 && st_value((u32)row) == &g_menu_scale) { g_st.hold.hit = action; g_st.hold.x = x; g_st.hold.y = y; }
    }
    return ours;
}

static void THISCALL st_page_input(void *w, void *input, u8 *event)
{
    /* The hidden native page gets nothing, not even between a click that opens ours and its first draw. A volatile:
     * the guard may resume here with the registers it had at its start. */
    volatile int ours = 0;
    WG_GUARD(WF_SETTINGS) { ours = w == g_st.page && g_st.open; ours |= st_input(w,event); }
    if (!ours) g_st_native[st_page_index(w)].input(w,input,event);
}

/* A native tab pressed while ours is open, even the one underneath: the player wants the native page. */
static void THISCALL st_menu_button(void *listener, void *button, u32 id)
{
    if (id < ST_TAB_IDS) st_close();
    g_st_native_button(listener,button,id);
}

static void install_settings(void)
{
    if (WG_FEATURE_OFF(WF_SETTINGS)) return;
    static const wg_fingerprint guards[] = {
        /* generated from the shipped build; see tests/check-settings.py */
        /* Pages: vtables (draw, input), the shared constructor (container at +100), the controls page's (+6C). */
        {0x1A05508,0x40,0x8B499775u}, {0x1A05578,0x40,0x457D860Eu}, {0x1A055F8,0x40,0xC0E84CD5u}, {0x1A05668,0x40,0xF481EDE5u},
        {0x1A05AE8,0x3C,0x1D384562u}, {0x122C3E0,0x9A,0xA916C7B4u}, {0x122CEF0,0x38,0x6BFAF0C0u},
        /* Their draws and inputs, the frame drawing that reads the style, the parent lookup. */
        {0x1243220,0x6A,0x82E1F1CFu}, {0x1243410,0x79,0xB08ACB53u}, {0x10D4780,0x5B,0x03D73FDBu}, {0x10C5290,0xC8,0x4DA4FCEDu},
        {0x10D3A00,0x48,0x12EDC2E6u}, {0x10C4B90,0xAE,0x2307B49Bu}, {0x1167DB0,0xCE,0xA0550EF0u}, {0x11A8490,0x9,0x626C62C0u},
        {0x10C1EC0,0x4,0x15B675A2u}, {0x129B796,0x1B,0xDD389501u},
        /* The picture the pages are drawn into: vtable with its converter, the converter, input, draw. */
        {0x1A09B2C,0x48,0x41FE37F0u}, {0x129AD70,0x41,0xA75A4BF0u}, {0x10D4B80,0x5C,0x23495B16u}, {0x10D3D90,0x70,0x2DAD7DE4u},
        /* The menu's button listener, its jump table, and the constructor part that numbers the buttons. */
        {0x1A05770,0x4,0x35FF8E6Du}, {0x1238C80,0x37C,0x749F0420u}, {0x1238FFC,0x30,0x87B724FBu}, {0x122B04B,0x35A,0x4CC0F7B7u},
        /* Rectangles: FillRect and the batch lookups. */
        {0x10DF610,0x5,0xD8E0D5EBu}, {0x10D7860,0x500,0x6CD3E98Fu}, {0x10E2F90,0x40,0xE45AAE27u}, {0x10E3370,0x40,0x59C96E6Du},
        {0x96DDF0,0x20,0x127275CAu},
        /* An input event's wheel, and where mouse buttons, moves and the wheel become events. */
        {0x10E2840,0xB,0x98B458E2u}, {0x10E4FC0,0x1C2,0xFB668F10u}, {0x10E5E00,0x2D0,0x4ED63CCAu},
    };
    if (!images_match(guards,sizeof guards/sizeof guards[0])) {
        log_s("dui: options page disabled (build/layout fingerprint mismatch)\n"); return;
    }
    st_close();
    for (u32 i = 0; i < ST_PAGES; i++) {
        hook_slot_replace(g_st_pages[i].vt+8,g_st_pages[i].draw,(void *)st_page_draw,&g_st_native[i].draw);
        hook_slot_replace(g_st_pages[i].vt+12,g_st_pages[i].input,(void *)st_page_input,&g_st_native[i].input);
    }
    hook_slot(ST_LISTENER_VT,ST_LISTENER,(void *)st_menu_button,&g_st_native_button);
    log_s("dui: options page on\n");
}

#endif
