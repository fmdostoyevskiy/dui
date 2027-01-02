/* Service: each frame the camera's matrix and the HUD's size for view.h, and after the minimap's own draw its rotation.
 * The eye stays off unless the chain's layouts are this build's. */
#ifndef WGMOD_CAMERA_FOLLOW_H
#define WGMOD_CAMERA_FOLLOW_H

#include "lib/pointers.h"
#include "lib/camera.h"
#include "lib/view.h"
#include "lib/hud_root.h"

static void camera_hud_draw(void *root, void *ctx)
{
    (void)ctx;
    const float *screen = (const float *)((const u8 *)root+0x14);
    if (readable(root,0x24)) view_set_screen(screen[2]-screen[0],screen[3]-screen[1]);
    float matrix[16];
    if (g_view_camera_ok && camera_matrix(matrix)) view_set_camera(matrix,GetTickCount());
}

#define MINIMAP_VT 0x01A02AF8u
/* Ground captions turn with the map (view.h): its applied rotation while RotateWithCamera is on, else the
 * world frame. Read after native Draw, which refreshes +0xD0 only while the minimap is shown. UI thread only. */
static void view_follow_minimap(u8 *w)
{
    if (!readable(w,0xD4) || *(u32 *)w != MINIMAP_VT || !(*(float *)(w+0xC4) > 0)) return;
    u8 *resource = *(u8 **)(w+0x90);
    if (!readable(resource,0x59)) return;
    view_set_angle(resource[0x58] ? *(float *)(w+0xD0) : 0);
}
static ui_draw_fn orig_camera_minimap = (ui_draw_fn)0x0120DF10;
static void THISCALL hk_camera_minimap(void *widget, void *ctx)
{
    orig_camera_minimap(widget,ctx);
    WG_GUARD(WF_CAMERA) { view_follow_minimap(widget); }
}

static void install_camera(void)
{
    /* HUD getter, Space descriptor, camera layouts and the world-to-clip matrix at camera +10. */
    static const wg_fingerprint camera[] = {
        {0xBB7F70,0x30,0x8EA9FF17u}, {0x19873E8,0x2C,0x80C2781Au}, {0x19444EC,0x40,0xA5958296u},
        {0x195A6F0,0x40,0x4B20B20Eu}, {0x5A4030,0x185,0x03BE612Bu}
    };
    static const wg_fingerprint map[] = {{0x1A02AF8,0x38,0x0CA54732u}, {0x120DF10,0x1D14,0x12655C6Au}};
    g_view_camera_ok = images_match(camera,sizeof camera/sizeof camera[0]);
    if (!g_view_camera_ok) log_s("dui: camera layout fingerprint mismatch, lines not pulled toward the eye\n");
    handler_add(WH_HUD_DRAW,WF_CAMERA,0,(void *)camera_hud_draw);
    if (images_match(map,2)) hook_slot(MINIMAP_VT+8,0x120DF10,(void *)hk_camera_minimap,&orig_camera_minimap);
    else log_s("dui: minimap layout fingerprint mismatch, captions do not turn with it\n");
}

#endif
