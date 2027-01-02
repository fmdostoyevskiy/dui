/* Airport countdown cache, drawing and hooks. Requires config.h, game_api.h and patch.h. */
#ifndef WGMOD_AIRPORT_H
#define WGMOD_AIRPORT_H

/* Airport refit countdown                                                                           */
/*
 * Sim side, TModernWarfareTeamAirportModule keeps per-plane maps of remaining refuel / rearm / repair
 * steps (one step per 0.2 s logic tick) and publishes, per plane, ftol(max(steps) * 0.2) = whole
 * seconds until ready (airport snapshot record +0x10). The airport panel (TUIWargame2InGameHUDAirportMenu)
 * remembers the first value it saw (T0) and on every snapshot update calls
 *   0x120AFC0 SetRefitBar(icon, float T0, float done)      done = 1 - remaining / T0
 * on the plane's TUIWargame2InGameUnitIconComponent, which starts a UI-clock animation that the icon's
 *   0x120CF90 Draw(icon+8, ctx, ?, ?)
 * renders as a dark overlay plus a gradient sliding across the icon. That bar is drawn when
 * state (+0x584) == 3 "refitting" or while the bar animation runs (+0x654 "stopped" flag clear).
 *
 * We recover remaining = T0 * (1 - done) from SetRefitBar, and in Draw we hide the bar for that one call,
 * then paint the number with the same uniform-colour rectangle drawer the bar uses (a 5x7 pixel font, since
 * the icon has no text widget of its own).
 */

#define ICON_STATE        0x584   /* icon object offsets (the Draw `this` is icon + 8) */
#define ICON_BAR_STOPPED  0x654
#define ICON_RECT         (0x14 + 8)          /* x0, y0, x1, y1 */
#define ICON_BADGE_RECT   0x5D0               /* top-left badge, 31 x 20 at scale 1: gives the HUD scale */
#define ICON_RENDER       (0xC8 + 8)          /* -> [+4] -> [+0xC] = drawer set, [+0x10] = uniform drawer */
#define STATE_REFITTING   3

typedef void(THISCALL *fn_set_refit_bar)(void *icon, float t0, float done);
typedef void(THISCALL *fn_icon_draw)(void *icon8, void *ctx, void *a2, void *a3);

#define REFIT_SLOTS 64
#define REFIT_DEAD  ((void *)1)   /* a destroyed icon's slot: reusable, but keeps later probes reachable */
static struct { void *icon; int secs; } g_refit[REFIT_SLOTS];

static int *refit_slot(void *icon, int create)
{
    u32 h = ((u32)icon >> 3) * 2654435761u, spare = REFIT_SLOTS;
    for (u32 i = 0; i < REFIT_SLOTS; i++) {
        u32 k = (h + i) & (REFIT_SLOTS - 1);
        if (g_refit[k].icon == icon) return &g_refit[k].secs;
        if (g_refit[k].icon == REFIT_DEAD) { if (spare == REFIT_SLOTS) spare = k; continue; }
        if (g_refit[k].icon == 0) { if (spare == REFIT_SLOTS) spare = k; break; }
    }
    if (!create) return 0;
    if (spare == REFIT_SLOTS) spare = h & (REFIT_SLOTS - 1);   /* 64 live plane icons: shouldn't happen */
    g_refit[spare].icon = icon;
    g_refit[spare].secs = -1;
    return &g_refit[spare].secs;
}

/* The icon's deleting destructor (0x1203B20, reached from its primary vtable and all three this-adjusting thunks)
 * frees the slot, so a new icon at the same address never inherits a dead one's countdown. */
static void refit_forget(void *icon)
{
    u32 h = ((u32)icon >> 3) * 2654435761u;
    for (u32 i = 0; i < REFIT_SLOTS; i++) {
        u32 k = (h + i) & (REFIT_SLOTS - 1);
        if (g_refit[k].icon == icon) { g_refit[k].icon = REFIT_DEAD; return; }
        if (g_refit[k].icon == 0) return;
    }
}

typedef void *(THISCALL *fn_icon_dtor)(void *icon, int flags);
static fn_icon_dtor orig_icon_dtor;
static void *THISCALL hk_icon_dtor(void *icon, int flags)
{
    refit_forget(icon);
    return orig_icon_dtor(icon, flags);
}

static fn_set_refit_bar orig_set_refit_bar;
static void THISCALL hk_set_refit_bar(void *icon, float t0, float done)
{
    float rem = t0 * (1.0f - done);
    int *slot = refit_slot(icon, 1);
    if (slot) *slot = rem > 0 ? (int)(rem + 0.5f) : 0;
    orig_set_refit_bar(icon, t0, done);
}

/* 5x7 digits, one byte per row, bit 4 = leftmost column */
static const u8 g_font[10][7] = {
    {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}, {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E},
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}, {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E},
    {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}, {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E},
    {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}, {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08},
    {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}, {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C},
};


static void draw_countdown(u8 *icon, void *ctx, int secs)
{
    u8 *r1 = *(u8 **)(icon + ICON_RENDER);
    u8 *r2 = r1 ? *(u8 **)(r1 + 4) : 0;
    u8 *set = r2 ? *(u8 **)(r2 + 0xC) : 0;
    void *drawer = set ? *(void **)(set + 0x10) : 0;
    if (!drawer || !ctx) return;

    const float *r = (const float *)(icon + ICON_RECT);
    const float *badge = (const float *)(icon + ICON_BADGE_RECT);
    float s = (badge[2] - badge[0]) / 31.0f;
    if (!(s > 0.25f && s < 8.0f)) s = 1.0f;

    char dig[6];
    int n = 0;
    if (secs > 99999) secs = 99999;
    do { dig[n++] = (char)(secs % 10); secs /= 10; } while (secs && n < 6);

    float px = snap(2.0f * s);
    if (px < 1.0f) px = 1.0f;
    float pad = px, gap = px;
    float w = n * 5 * px + (n - 1) * gap + 2 * pad;
    float h = 7 * px + 2 * pad;
    float right = snap(r[2] - 4.0f * s), top = snap(r[1] + 4.0f * s);
    float left = right - w;

    static const u8 bg[4] = {0, 0, 0, 179}, fg[4] = {255, 255, 255, 255};   /* palette Block[29], Block[2] */
    float box[4] = {left, top, right, top + h};
    FillRect(drawer, ctx, box, bg, -1);

    for (int i = 0; i < n; i++) {
        const u8 *g = g_font[(int)dig[n - 1 - i]];
        float ox = left + pad + i * (5 * px + gap), oy = top + pad;
        for (int row = 0; row < 7; row++) {
            int start = -1;
            for (int c = 0; c <= 5; c++) {   /* one rect per horizontal run of lit pixels */
                int on = c < 5 && ((g[row] >> (4 - c)) & 1);
                if (on && start < 0) start = c;
                if (!on && start >= 0) {
                    float q[4] = {ox + start * px, oy + row * px, ox + c * px, oy + (row + 1) * px};
                    FillRect(drawer, ctx, q, fg, -1);
                    start = -1;
                }
            }
        }
    }
}

static fn_icon_draw orig_icon_draw;
static void THISCALL hk_icon_draw(void *icon8, void *ctx, void *a2, void *a3)
{
    u8 *icon = (u8 *)icon8 - 8;
    int *state = (int *)(icon + ICON_STATE);
    int *slot = refit_slot(icon, 0);
    if (*state != STATE_REFITTING) {
        /* The next refit starts without a number until its first update. The bar outlives the refit (its animation
         * finishes on the UI clock): not drawn for a plane whose countdown has just ended. */
        u8 stopped = icon[ICON_BAR_STOPPED];
        if (slot) { *slot = -1; icon[ICON_BAR_STOPPED] = 1; }
        orig_icon_draw(icon8, ctx, a2, a3);
        if (slot) icon[ICON_BAR_STOPPED] = stopped;
        return;
    }
    if (!slot || *slot < 0 || WG_FEATURE_OFF(WF_AIRPORT)) { orig_icon_draw(icon8, ctx, a2, a3); return; }

    /* The game publishes whole seconds rounded down, but the panel never shows a refitting 0: its update
     * (0x11D0288) drops the icon out of state 3 the moment the published value reaches 0, so the published 1
     * is the last number we ever see. Show the value as is (3, 2, 1, ready); adding 1 ended the count on 2.
     * The one refitting 0 (snapshot +0xD set) is still under a second, so it shows 1. */
    int secs = *slot > 0 ? *slot : 1;
    u8 stopped = icon[ICON_BAR_STOPPED];
    *state = 0;
    icon[ICON_BAR_STOPPED] = 1;
    orig_icon_draw(icon8, ctx, a2, a3);
    *state = STATE_REFITTING;
    icon[ICON_BAR_STOPPED] = stopped;

    WG_GUARD(WF_AIRPORT) { draw_countdown(icon, ctx, secs); }
}

static void install_airport(void)
{
    if (!g_countdown) { if (!WG_FEATURE_OFF(WF_AIRPORT)) log_s("dui: airport countdown off in dui.ini\n"); return; }

    static const u8 b_setbar[7] = {0x80, 0xB9, 0x54, 0x06, 0x00, 0x00, 0x00};       /* cmp byte [ecx+0x654],0 */
    static const u8 b_draw[8] = {0x83, 0xEC, 0x48, 0xA1, 0x18, 0x17, 0xDD, 0x01};   /* sub esp,0x48; mov eax,[cookie] */
    /* Offsets the hooks rely on, checked where Draw and the panel use them. */
    static const u8 c_state[9] = {0x8B, 0x87, 0x7C, 0x05, 0x00, 0x00, 0x83, 0xF8, 0x03}; /* mov eax,[edi+0x57c]; cmp eax,3 */
    static const u8 c_stop[7] = {0x80, 0xBF, 0x4C, 0x06, 0x00, 0x00, 0x00};        /* cmp byte [edi+0x64c],0 */
    static const u8 c_render[6] = {0x8B, 0x8F, 0xC8, 0x00, 0x00, 0x00};            /* mov ecx,[edi+0xc8] */
    static const u8 c_chain[9] = {0x8B, 0x41, 0x04, 0x8B, 0x40, 0x0C, 0x8B, 0x50, 0x0C}; /* [ecx+4] -> [+0xc] */
    static const u8 c_drawer[3] = {0x8B, 0x40, 0x10};                              /* mov eax,[eax+0x10] */
    static const u8 c_fill[5] = {0xE9, 0x4B, 0x82, 0xFF, 0xFF};                    /* FillRect thunk */
    static const u8 c_badge[8] = {0xF3, 0x0F, 0x11, 0x96, 0xD0, 0x05, 0x00, 0x00}; /* movss [esi+0x5d0],xmm2 */
    /* Deleting destructor: push esi; mov esi,ecx; lea ecx,[esi+0x660], and its primary vtable slot 0. */
    static const u8 b_dtor[9] = {0x56, 0x8B, 0xF1, 0x8D, 0x8E, 0x60, 0x06, 0x00, 0x00};

    if (!bytes_match(0x120AFC0, b_setbar, 7) || !bytes_match(0x120CF90, b_draw, 8) ||
        !bytes_match(0x120D248, c_state, 9) || !bytes_match(0x120D253, c_stop, 7) ||
        !bytes_match(0x120CFB6, c_render, 6) || !bytes_match(0x120CFBC, c_chain, 9) ||
        !bytes_match(0x120CFCC, c_drawer, 3) || !bytes_match(0x10DF610, c_fill, 5) ||
        !bytes_match(0x120C5EF, c_badge, 8) || !bytes_match(0x1203B20, b_dtor, 9) ||
        original_u32(0x01A028C0) != 0x1203B20) {
        log_s("dui: airport countdown disabled (expected WarGame3.exe build 131544)\n");
        return;
    }
    /* Destructor first: without it the slot table would keep dead icons, so no countdown at all. */
    hook(0x1203B20, b_dtor, 9, (void *)hk_icon_dtor, &orig_icon_dtor);
    if (!orig_icon_dtor) { log_s("dui: airport countdown disabled (icon destructor hook failed)\n"); return; }
    hook(0x120AFC0, b_setbar, 7, (void *)hk_set_refit_bar, &orig_set_refit_bar);
    hook(0x120CF90, b_draw, 8, (void *)hk_icon_draw, &orig_icon_draw);
    log_s("dui: airport countdown enabled\n");
}

#endif
