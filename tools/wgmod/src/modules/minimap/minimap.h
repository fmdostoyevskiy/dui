/* Compass overlay for every native in-game minimap instance, independent of the rail/panel switches.
 * All state is read after native Draw on the UI thread; no widget pointer is retained.
 * Native layouts and the north texture's transforms are documented in tools/re/minimap-notes.md. */
#ifndef WGMOD_MINIMAP_H
#define WGMOD_MINIMAP_H

#include "minimap_layout.h"
#include "lib/view.h"

#define MM_VT 0x01A02AF8u
static fn_panel_draw mm_native_draw = (fn_panel_draw)0x0120DF10;
typedef void *(__attribute__((cdecl)) *mm_sincos_fn)(float *, float);

/* Ground captions turn with the map (view.h): its applied rotation while RotateWithCamera is on, else the
 * world frame. Read after native Draw, which refreshes +0xD0 only while the minimap is shown. UI thread only. */
static void view_follow_minimap(u8 *w)
{
    if (!readable(w,0xD4) || *(u32 *)w != MM_VT || !(*(float *)(w+0xC4) > 0)) return;
    u8 *resource = *(u8 **)(w+0x90);
    if (!readable(resource,0x59)) return;
    view_set_angle(resource[0x58] ? *(float *)(w+0xD0) : 0);
}

static void mm_draw_compass(void *widget, void *ctx)
{
    u8 *w = widget;
    if (!ctx || !readable(w,0xD4) || !widget_shown(w) || !w[0x98]) return;
    float size = *(float *)(w+0xC4);
    if (!(size > 0 && size <= 8)) return;  /* native minimap size option 0 hides it */
    u8 *world = *(u8 **)0x204E280;
    u8 *resource = *(u8 **)(w+0x90), *style_ref = *(u8 **)(w+0x8C);
    if (!readable(world,0x20) || !readable(resource,0x59) || !readable(style_ref,0x48)) return;
    float scale;
    void *drawer = pd_drawer(*(u8 **)(style_ref+0x44),&scale,0);
    if (!drawer || !(scale > 0 && scale <= 8)) return;
    float angle = *(float *)(world+0x1C)*0.017453292519943295f;
    if (resource[0x58]) angle += *(float *)(w+0xD0);
    if (!(angle > -1000 && angle < 1000)) return;
    /* 531870 writes four floats (cos, sin, 0, 0), as used by native Draw's 2D rotation. */
    float cs[4];
    ((mm_sincos_fn)0x531870)(cs,angle);
    pf_load_once();
    const pf_size *font = pf_pick(12*scale);
    mm_label label[4];
    if (!mm_arrange(label,(const float *)(w+0x14),scale,font,cs[0],cs[1])) return;
    pdraw d = {drawer,ctx,scale,0,0};
    g_pb_n = 0;
    mm_draw(&d,font,label);
    if (pd_submit(&d,"minimap")) mm_draw(&d,font,label);
}

static void THISCALL mm_draw_minimap(void *widget, void *ctx)
{
    mm_native_draw(widget,ctx);
    WG_GUARD(WF_MINIMAP) { view_follow_minimap(widget); }
    camera_follow();
    WG_GUARD(WF_MINIMAP) { mm_draw_compass(widget,ctx); }
}

static void install_minimap(void)
{
    if (!g_minimap_compass) return;
    /* Independent of install_panel_redraw: the compass also works with the stock HUD.
     * Include the complete native Draw/layout and shared renderer paths before staging the vtable patch. */
    static const wg_fingerprint guards[] = {
        /* Generated from build 131544; checked by tests/check-minimap.py. */
        {0x1A02AF8,0x38,0x0CA54732u},
        {0x120DF10,0x1D14,0x12655C6Au},
        {0x1210100,0x27F,0x162E2165u},
        {0x531870,0xC0,0x5D02BB5Fu},
        {0x117CDD0,0x20,0x9F621330u},
        {0x10DF610,0x5,0xD8E0D5EBu},
        {0x10D7860,0x500,0x6CD3E98Fu},
        {0x10E2F90,0x40,0xE45AAE27u},
        {0x10E3370,0x40,0x59C96E6Du},
        {0x96DDF0,0x20,0x127275CAu},
    };
    if (!images_match(guards,sizeof guards/sizeof guards[0])) {
        log_s("dui: minimap compass disabled (build/layout fingerprint mismatch)\n"); return;
    }
    hook_slot(MM_VT+8,0x120DF10,(void *)mm_draw_minimap,&mm_native_draw);
    log_s("dui: minimap compass enabled (N/E/S/W)\n");
}

#endif
