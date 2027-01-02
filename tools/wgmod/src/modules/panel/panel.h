/* ------------------------------------------------------------------------------------------------ */
#ifndef WGMOD_PANEL_H
#define WGMOD_PANEL_H

/* Selected-unit panel redraw                                                                         */
/*
 * The selected-unit panel (TUIWargame2InGameHUDSelectedCompanyInfoPanel P, a TUIFramedContainer) is laid out in
 * C++, not NDF. Its draw is vtable slot 2:
 *   0x11E3EE0 Draw(P, ctx)   thiscall, ret 4
 *     0x11E0040 Update(P)                          (refreshes every child widget from the selection)
 *     if P+0xDC (shown) and S > 0 and P+0x26 & 8:  S = style->vt[0](), style = 0x117CDD0(P+0xC0): the HUD scale
 *       FillRect(drawer, ctx, inset(P+0x14), colour 5, -1)   drawer = [[[P+0xC0]+4]+0xC]+0x10
 *       0x10C4B90 DrawChildren(P, ctx)             (TUIFramedContainer: draws every child widget)
 * P+0x14 is the panel's screen rectangle (x0, y0, x1, y1). FillRect clips to the rectangle at [ctx+0x34].
 *
 * With [panel] redraw=1 the hook runs Update, so the children keep their data (and the vanilla buttons keep
 * working, invisibly, where they normally sit), but skips the vanilla background and children and draws our own
 * panel instead: data from panel_model.h, layout from panel_layout.h, text with our own anti-aliased font
 * (lib/draw.h). The panel sits on the vanilla rectangle's bottom
 * edge, centred on the game window (the vanilla rectangle itself is off centre: 449..1281 on a 1920 px screen);
 * drawing outside that rectangle is not clipped (tested in game). It logs the rectangle, scale, clip rectangle and
 * the time the model and drawing take.
 */

#include "lib/draw.h"
#include "lib/widgets.h"
#include "lib/ui_input.h"
#include "lib/game_clock.h"
#include "lib/game_text.h"

#define PANEL_DRAW      0x011E3EE0
#define P_RECT          0x14
#define P_FLAGS         0x26
#define P_STYLE         0xC0
#define P_SHOWN         0xDC

#define PanelUpdateFn   ((fn_void)0x011E0040)


static fn_panel_draw orig_panel_draw;

/* Timing and one-off logging */
static long long g_pd_freq;
static u32 g_pd_frames, g_pd_us_sum, g_pd_us_max, g_pd_rects_last, g_pd_us_last;
static float g_pd_logged[5];
static u32 g_pd_log_count;

static void pd_log_geometry(const float *r, float s, const float *clip)
{
    if (g_pd_log_count >= 20) return;
    if (r[0] == g_pd_logged[0] && r[1] == g_pd_logged[1] && r[2] == g_pd_logged[2] && r[3] == g_pd_logged[3] &&
        s == g_pd_logged[4]) return;
    for (int i = 0; i < 4; i++) g_pd_logged[i] = r[i];
    g_pd_logged[4] = s;
    g_pd_log_count++;
    sbuf b = SBUF(160);
    sb_s(&b, "dui: panel rect "); sb_f(&b, r[0], 2); sb_s(&b, ","); sb_f(&b, r[1], 2); sb_s(&b, " - ");
    sb_f(&b, r[2], 2); sb_s(&b, ","); sb_f(&b, r[3], 2); sb_s(&b, " scale "); sb_f(&b, s, 2);
    if (clip) {
        sb_s(&b, " clip "); sb_f(&b, clip[0], 2); sb_s(&b, ","); sb_f(&b, clip[1], 2); sb_s(&b, " - ");
        sb_f(&b, clip[2], 2); sb_s(&b, ","); sb_f(&b, clip[3], 2);
    } else sb_s(&b, " clip none");
    sb_log(&b);
}

#include "panel_layout.h"
#ifndef PANEL_NO_GAME
#include "panel_model.h"
#include "lib/camera.h"

#else
static int pm_collect(const u8 *panel, pm_model *pm) { (void)panel; (void)pm; return 0; }
static int install_panel_model(void) { return 1; }
static void camera_follow(void) {}
#endif

static pm_model g_pm;
#ifndef PANEL_NO_GAME
#include "panel_buttons.h"
#else
static void wb_relocate(u8 *panel) { (void)panel; }
static void install_panel_input(void) {}
#endif

/* Horizontal centre of the picture the game draws (camera.h). Not the window's:
 * "fullscreen windowed" stretches a smaller picture over the whole monitor. The vanilla rectangle's centre without it. */
static float pd_center_x(const float *rect)
{
#ifndef PANEL_NO_GAME
    u32 size[2];
    if (display_size(size)) {
        float cx = size[0] / 2.0f;
        if (cx > rect[0] - 2000 && cx < rect[2] + 2000) return cx;
    }
#endif
    return (rect[0] + rect[2]) / 2;
}

static void pd_draw_frame(void *panel, void *ctx)
{
    u8 *p = panel;
    if (!p[P_SHOWN] || !ctx) return;
    pf_load_once();
    float s;
    void *texture_drawer, *drawer = pd_drawer(*(u8 **)(p + P_STYLE), &s, &texture_drawer);
    if (!drawer || !(s > 0) || !(p[P_FLAGS] & 8)) return;
    if (s > 8) s = 8;

    const float *rect = (const float *)(p + P_RECT);
    const float *clip = *(const float **)((u8 *)ctx + CTX_CLIP);
    pd_log_geometry(rect, s, heap_ptr(clip) ? clip : 0);

    long long t0, t1;
    QueryPerformanceCounter(&t0);
    pdraw d = {drawer, ctx, s, 0, texture_drawer};
    g_pb_n = 0;
    g_pi_n = 0;
    g_pl_hits.shown = 0;
    if (pm_collect(p, &g_pm)) pd_panel(&d, pd_center_x(rect), rect[3], &g_pm);
    wb_relocate(p);
    pd_submit(&d, "panel");
    pi_flush(&d);
    QueryPerformanceCounter(&t1);

    u32 us = g_pd_freq ? (u32)((double)(t1 - t0) * 1000000.0 / (double)g_pd_freq) : 0;
    g_pd_us_last = us; g_pd_rects_last = d.rects;
    g_pd_us_sum += us; if (us > g_pd_us_max) g_pd_us_max = us;
    if (++g_pd_frames == 600) {
        sbuf b = SBUF(160);
        sb_s(&b, "dui: panel draw over 600 frames: avg "); sb_i(&b, (int)(g_pd_us_sum / 600));
        sb_s(&b, " us, max "); sb_i(&b, (int)g_pd_us_max); sb_s(&b, " us, "); sb_i(&b, (int)d.rects);
        sb_s(&b, " rects per frame"); sb_s(&b, g_panel_batch ? " (batched)" : " (FillRect each)");
        if (g_pb_dropped) { sb_s(&b, ", "); sb_i(&b, (int)g_pb_dropped); sb_s(&b, " dropped"); g_pb_dropped = 0; }
        sb_log(&b);
        g_pd_frames = g_pd_us_sum = g_pd_us_max = 0;
    }
}

/* The replacement draws nothing of the game's panel. If it has been switched off (fault_guard.h) the game's own
 * draw takes over; a frame in which it faults is left empty. */
static void THISCALL hk_panel_draw(void *panel, void *ctx)
{
    if (WG_FEATURE_OFF(WF_PANEL)) {
#ifndef PANEL_NO_GAME
        wb_release();
#endif
        orig_panel_draw(panel, ctx);
        return;
    }
    PanelUpdateFn(panel);
    camera_follow();
    WG_GUARD(WF_PANEL) { pd_draw_frame(panel, ctx); }
}

static void install_panel_redraw(void)
{
    if (!g_panel_redraw && !WG_FEATURE_OFF(WF_PANEL)) log_s("dui: panel redraw off in dui.ini\n");
    if (g_panel_redraw && !install_panel_model()) {
        log_s("dui: panel redraw disabled (no unit data)\n");
        g_panel_redraw = 0;
    }
    if (!g_panel_redraw) return;

    static const u8 b_draw[8] = {0x83, 0xEC, 0x1C, 0xA1, 0x18, 0x17, 0xDD, 0x01};  /* sub esp,0x1c; mov eax,[cookie] */
    /* What the hook repeats or relies on, checked inside the original Draw and its helpers. */
    static const u8 c_update[5] = {0xE8, 0x45, 0xC1, 0xFF, 0xFF};                 /* call 0x11E0040 */
    static const u8 c_shown[7] = {0x80, 0xBF, 0xDC, 0x00, 0x00, 0x00, 0x00};      /* cmp byte [edi+0xdc],0 */
    static const u8 c_style[6] = {0x8B, 0x8F, 0xC0, 0x00, 0x00, 0x00};            /* mov ecx,[edi+0xc0] */
    static const u8 c_chain[9] = {0x8B, 0x41, 0x04, 0x8B, 0x40, 0x0C, 0x8B, 0x68, 0x10}; /* drawer chain */
    static const u8 c_scale[13] = {0xE8, 0xB3, 0x8E, 0xF9, 0xFF, 0x8B, 0xC8, 0x8B, 0x10, 0x8B, 0x02, 0xFF, 0xD0};
    static const u8 c_flags[4] = {0xF6, 0x47, 0x26, 0x08};                        /* test byte [edi+0x26],8 */
    static const u8 c_rect[4] = {0x8D, 0x41, 0x14, 0xC3};                         /* 0x5A3840: lea eax,[ecx+0x14] */
    static const u8 c_fill[5] = {0xE9, 0x4B, 0x82, 0xFF, 0xFF};                   /* FillRect thunk */
    static const u8 c_clip[3] = {0x8B, 0x7A, 0x34};                               /* FillRect: clip = [ctx+0x34] */
    static const u8 c_style_obj[6] = {0x8B, 0x01, 0x85, 0xC0, 0x75, 0x09};        /* 0x117CDD0 */
    static const u8 c_layout[9] = {0x53, 0x56, 0x8B, 0xF1, 0xBB, 0xAC, 0xFF, 0xFF, 0xFF}; /* 0x10C4250 Layout(w) */
    /* FillRect body (0x10D792F..0x10D798C): layer, manager, format, material and allocation as pb_flush repeats them */
    static const u8 c_fill_body[] = {
        0x8B, 0x4A, 0x40, 0x8D, 0x75, 0xDC, 0x6A, 0x01, 0x56, 0x52, 0x8B, 0x01, 0x8B, 0x40, 0x28, 0xFF, 0xD0,
        0x89, 0x43, 0x14, 0x8B, 0x4D, 0xD8, 0x8B, 0x75, 0xA4, 0x8B, 0x3D, 0x98, 0xE2, 0x00, 0x02, 0x8B, 0x49,
        0x40, 0x8B, 0x76, 0x0C, 0xE8, 0x36, 0xB6, 0x00, 0x00, 0x6A, 0x04, 0x56, 0x57, 0x8B, 0xC8, 0xE8, 0x0B,
        0xBA, 0x00, 0x00, 0xC7, 0x45, 0xA8, 0x00, 0x00, 0x00, 0x00, 0xC7, 0x45, 0xC8, 0x00, 0x00, 0x00, 0x00,
        0x8B, 0x30, 0x85, 0xF6, 0x74, 0x4F, 0xFF, 0x73, 0x14, 0x8B, 0x06, 0x8D, 0x4D, 0x90, 0x6A, 0x02, 0x6A,
        0x06, 0x6A, 0x04, 0x51, 0x8B, 0xCE, 0xFF, 0x10};
    static const u8 c_mgr[6] = {0x51, 0x56, 0x8B, 0xF1, 0x8B, 0x46};               /* 0x10E2F90 */
    static const u8 c_lookup[5] = {0x83, 0xEC, 0x18, 0x53, 0x8B};                  /* 0x10E3370 */
    static const u8 c_vcol[12] = {0x89, 0x46, 0x3C, 0x89, 0x46, 0x2C, 0x89, 0x46, 0x1C, 0x89, 0x46, 0x0C}; /* stride 16 */
    static const u8 c_xform[24] = {0x83, 0x78, 0x30, 0x00, 0x0F, 0x84, 0x86, 0x02, 0x00, 0x00, 0x8D, 0x8D, 0x50,
                                   0xFF, 0xFF, 0xFF, 0x51, 0x8B, 0xC8, 0xE8, 0x4E, 0x63, 0x89, 0xFF};
    static const u8 c_commit[8] = {0x8B, 0x01, 0xFF, 0x75, 0xAC, 0xFF, 0x50, 0x08};   /* batch->vt[2](handle) */

    if (!bytes_match(PANEL_DRAW, b_draw, 8) || !bytes_match(0x11E3EF6, c_update, 5) ||
        !bytes_match(0x11E3EFB, c_shown, 7) || !bytes_match(0x11E3F08, c_style, 6) ||
        !bytes_match(0x11E3F0F, c_chain, 9) || !bytes_match(0x11E3F18, c_scale, 13) ||
        !bytes_match(0x11E3F37, c_flags, 4) || !bytes_match(0x5A3840, c_rect, 4) ||
        !bytes_match(0x10DF610, c_fill, 5) || !bytes_match(0x10DF6A0, c_clip, 3) ||
        !bytes_match(0x117CDD0, c_style_obj, 6) || !bytes_match(0x10C4250, c_layout, 9)) {
        log_s("dui: panel redraw disabled (expected WarGame3.exe build 131544)\n");
        g_panel_redraw = 0;     /* no draw hook: later installers must not treat the panel as on */
        return;
    }
    if (g_panel_batch && (!bytes_match(0x10D792F, c_fill_body, sizeof c_fill_body) ||
                          !bytes_match(0x10E2F90, c_mgr, 6) || !bytes_match(0x10E3370, c_lookup, 5) ||
                          !bytes_match(0x10D7A10, c_vcol, 12) || !bytes_match(0x10D7A8A, c_xform, 24) ||
                          !bytes_match(0x10D7D28, c_commit, 8))) {
        log_s("dui: panel batch path does not match this exe, using one FillRect per rectangle\n");
        g_panel_batch = 0;
    }
#ifndef PANEL_NO_GAME
    if (!install_panel_damage()) {
        g_panel_redraw = 0;
        g_patch_failed = 1; /* roll back the model hook staged earlier in this transaction */
        return;
    }
#endif
    QueryPerformanceFrequency(&g_pd_freq);
    hook_replace(PANEL_DRAW, b_draw, 8, (void *)hk_panel_draw, &orig_panel_draw);
    if (orig_panel_draw) {
        install_panel_textures();
        log_s(g_panel_batch ? "dui: panel redraw enabled (batched)\n"
                            : "dui: panel redraw enabled (one FillRect per rectangle)\n");
        install_panel_input();
    }
}

#endif
