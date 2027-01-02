/* What the HUD's panels are made of: the palette's roles, buttons, bars and measured text. Pure drawing (draw.h). */
#ifndef WGMOD_WIDGETS_H
#define WGMOD_WIDGETS_H

#include "lib/draw.h"

/* Colours: only the game's olive HUD palette (game_palette.h), alpha included, so what the modules draw sits in the
 * game's HUD without colours of their own. Every module's buttons and lines use these roles. */
#define WD_BG        GP_BLOCK_5      /* the vanilla panel's background */
#define WD_HEAD      GP_OVERBLOCK_0  /* a darker strip */
#define WD_EDGE      GP_LINE_0
#define WD_LINE      GP_LINE_0
#define WD_TEXT      GP_TEXT_0
#define WD_MUTE      GP_LINE_0
#define WD_BTN       GP_BLOCK_0
#define WD_BTN_EDGE  GP_LINE_0
#define WD_OFF       GP_BLOCK_3
#define WD_OFF_EDGE  GP_LINE_2
#define WD_OFF_T     GP_TEXT_2       /* text and icons on a button that is off */
#define WD_HP_EMPTY  GP_BLOCK_33
#define WD_BAD       GP_TEXT_6
/* A unit's state, as the selected-unit panel draws it. */
#define PX_BLOCK     GP_BLOCK_32     /* weapon blocks, identity block, supply */
#define PX_CRIT      GP_TEXT_6       /* red: critical, empty, rearm */
#define PX_TRACK     GP_BLOCK_33     /* empty part of every bar */
#define PX_TEXT      GP_TEXT_0
#define PX_NAME      GP_TEXT_15      /* the unit type's name */
#define PX_MUTE      GP_LINE_0       /* secondary text, veterancy tag, health at full */
#define PX_AMBER     GP_TEXT_3

/* Upper-case copy, as the game's HUD writes names and labels. */
static const char *wd_up(char *dst, u32 cap, const char *s)
{
    u32 n = 0;
    for (; s[n] && n + 1 < cap; n++) dst[n] = s[n] >= 'a' && s[n] <= 'z' ? (char)(s[n] - 32) : s[n];
    dst[n] = 0;
    return dst;
}

/* A game-style button: fill and 1 px border; grey when off. (The rail's buttons.) */
static void wd_button(pdraw *d, float x0, float y0, float x1, float y1, float t, int off)
{
    pd_rect(d, x0 + t, y0 + t, x1 - t, y1 - t, off ? WD_OFF : WD_BTN);
    pd_frame(d, x0, y0, x1, y1, t, off ? WD_OFF_EDGE : WD_BTN_EDGE);
}

/* The mouse over a clickable control: a light wash and a bright border, drawn over the control. Shared by the
 * selected-unit panel and the right-side rail so every button reacts the same way. */
#define WD_HOVER_WASH GP_OVERBLOCK_1
static void wd_hover(pdraw *d, float x0, float y0, float x1, float y1, float t)
{
    pd_rect(d, x0 + t, y0 + t, x1 - t, y1 - t, WD_HOVER_WASH);
    pd_frame(d, x0, y0, x1, y1, t, WD_TEXT);
}

static float wd_text_w(const pf_size *f, const char *s)
{
    float w = 0;
    const u8 *rows;
    while (*s) w += pf_next(f, &s, &rows)->adv16 / 16.0f;
    return w;
}

/* Where s starts in a field width wide from x: 0 at its left, 1 centred, 2 at its right; at the left if it doesn't fit. */
static float wd_align(const pf_size *f, float x, float width, const char *s, int align)
{
    float room = width - wd_text_w(f, s);
    return room > 0 && align ? x + (align == 1 ? room / 2 : room) : x;
}

/* Text cut to max_w with "..." when it doesn't fit. */
static float wd_text_fit(pdraw *d, const pf_size *f, float x, float y, const char *s, float max_w, u32 rgba)
{
    if (wd_text_w(f, s) <= max_w) return pd_text(d, f, x, y, s, rgba);
    char b[256];
    float dots = wd_text_w(f, "..."), w = 0;
    u32 n = 0;
    while (s[n]) {
        const u8 *rows;
        const char *next = s + n;
        float a = pf_next(f, &next, &rows)->adv16 / 16.0f;
        if (w + a + dots > max_w || (u32)(next - s) > sizeof b - 4) break;
        w += a;
        for (; s + n < next; n++) b[n] = s[n];
    }
    while (n && b[n - 1] == ' ') n--;
    b[n] = '.'; b[n + 1] = '.'; b[n + 2] = '.'; b[n + 3] = 0;
    return pd_text(d, f, x, y, b, rgba);
}

static float pd_text_r(pdraw *d, const pf_size *f, float right, float y, const char *s, u32 rgba)
{
    float x = right - wd_text_w(f, s);
    pd_text(d, f, x, y, s, rgba);
    return x;
}

/* Baseline that centres f's capitals between y0 and y1. */
static float wd_base(const pf_size *f, float y0, float y1) { return snap((y0 + y1) / 2 + f->ascent / 2 - 1); }

/* Segmented bar of v out of max, filled from the left. */
static void wd_seg_bar(pdraw *d, float x0, float y0, float x1, float y1, float v, float max, int segs, float gap,
                       u32 fill, u32 empty)
{
    if (segs < 1) segs = 1;
    float seg = (x1 - x0 - (segs - 1) * gap) / segs, per = max / segs;
    for (int i = 0; i < segs; i++) {
        float sx = snap(x0 + i * (seg + gap)), ex = i == segs - 1 ? x1 : snap(x0 + i * (seg + gap) + seg);
        float f = per > 0 ? v / per - i : 0;
        if (f < 0) f = 0;
        if (f > 1) f = 1;
        pd_rect(d, sx, y0, ex, y1, empty);
        if (f > 0) pd_rect(d, sx, y0, snap(sx + (ex - sx) * f), y1, fill);
    }
}

static void wd_set(float *r, float x0, float y0, float x1, float y1) { r[0] = x0; r[1] = y0; r[2] = x1; r[3] = y1; }
/* Pixel edges: the right and bottom ones are outside. */
static int wd_in(const float *r, float x, float y) { return x >= r[0] && x < r[2] && y >= r[1] && y < r[3]; }

/* Health segments: one per point while they stay at least 3 px wide, else one per 2, 5, 10, 20, 50... points. */
static int wd_hp_segs(float max, float w)
{
    static const int step[] = {1, 2, 5, 10, 20, 50, 100, 200, 500, 1000};
    int pts = (int)(max + 0.5f);
    if (pts < 1) return 1;
    for (u32 k = 0; k < sizeof step / sizeof step[0]; k++) {
        int n = (pts + step[k] - 1) / step[k];
        if (n * 3 <= w) return n;
    }
    return 1;
}

/* Only a press and release on the same live control constitute a click. */
static int wd_click(int *pressed, int hit, int left, int blocked)
{
    if (blocked) { *pressed = 0; return 0; }
    if (left == 1) *pressed = hit;
    if (left != 2) return 0;
    int action = hit && *pressed == hit ? hit : 0;
    *pressed = 0;
    return action;
}

#endif
