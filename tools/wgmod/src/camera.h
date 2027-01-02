/* The game's camera, read on the UI thread for the event log (what is on screen, where to jump) and, through view.h,
 * for ground ribbons and captions. Requires fn_ptr, readable, WG_GUARD, view.h, and screen_log() from
 * system_log.h. */
#ifndef WGMOD_CAMERA_H
#define WGMOD_CAMERA_H

/* The Space descriptor (it moves the camera to an event), or 0. */
static u8 *camera_space_descriptor(void)
{
    u8 *hud = ((fn_ptr)0xBB7F70)(0);
    u8 *history = readable(hud,0x48) ? *(u8 **)(hud+0x44) : 0;
    u8 *descriptor = readable(history,0x10) ? *(u8 **)(history+0xC) : 0;
    return readable(descriptor,0x30) && *(u32 *)descriptor == 0x19873E8 ? descriptor : 0;
}

/* Camera chain is the native Space descriptor's 9AABD0 path: the camera is the controller's own
 * +70 (esi is reloaded with the controller at 9AAC2D; 9AA8C0 reads both), a sibling of its scene at +60.
 * 5A4030 builds camera+10 from view/projection and its frustum from that same matrix.
 * Gameplay threads use the snapshots copied from it, never the live camera. */
static int camera_matrix(float *matrix)
{
    u8 *descriptor = camera_space_descriptor();
    u8 *controller = descriptor ? *(u8 **)(descriptor+0x2C) : 0;
    u8 *camera = readable(controller,0x74) ? *(u8 **)(controller+0x70) : 0;
    int valid = readable(camera,0x50) && (*(u32 *)camera == 0x19444EC || *(u32 *)camera == 0x195A6F0);
    if (valid) for (u32 i = 0; i < 16; i++) {
        matrix[i] = ((float *)(camera+0x10))[i];
        if (!(matrix[i] >= -1e30f && matrix[i] <= 1e30f)) valid = 0;
    }
    return valid;
}

/* Width and height of the picture the game draws, from the display mode it stores (0x5B6E26). 0 when not readable. */
#define GAME_DISPLAY   0x200A41C
#define GAME_DISPLAY_W 0x80
static int display_size(u32 size[2])
{
    const u8 *display = *(const u8 *const *)GAME_DISPLAY;
    if (!readable(display,GAME_DISPLAY_W+8)) return 0;
    for (u32 i = 0; i < 2; i++) {
        size[i] = *(const u32 *)(display+GAME_DISPLAY_W+4*i);
        if (size[i] < 200 || size[i] > 16384) return 0;
    }
    return 1;
}

/* From every HUD Draw hook that runs in a match (rail, panel, minimap): the screen, and the eye ground ribbons pull
 * toward (view.h). The eye is off unless install_orders found the chain's layouts. */
static void camera_follow(void)
{
    WG_GUARD(WF_CAMERA) {
        u32 size[2];
        if (display_size(size)) {
            if (!g_rail_redraw) view_set_screen((float)size[0],(float)size[1]);   /* the rail sets the HUD root's */
            screen_log(size);
        }
    }
    if (!g_view_camera_ok) return;
    WG_GUARD(WF_CAMERA) {
        float matrix[16];
        if (camera_matrix(matrix)) view_set_camera(matrix,GetTickCount());
    }
}

#endif
