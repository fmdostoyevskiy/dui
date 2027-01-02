/* Ring captions use the existing mesh material and font coverage data. Four
 * producer-side terrain probes define each small ground-aligned label patch;
 * the renderer interpolates values only, with no simulation queries/resources. */
#ifndef WGMOD_LOS_LABELS_DRAW_H
#define WGMOD_LOS_LABELS_DRAW_H

/* The same, moved by shift (x and y). */
static int los_overlay_draw_label_at(void *batch, const world_overlay_point *corners, const float *shift, const char *text,
                                     u32 rgb, u32 *quads)
{
    world_overlay_point at[4];
    for (u32 i = 0; i < 4; i++) { at[i] = corners[i]; at[i].position[0] += shift[0]; at[i].position[1] += shift[1]; }
    return gd_overlay_draw_label(batch,at,text,rgb,quads);
}

static int los_overlay_draw_labels(void *batch, const los_overlay_frame *frame, const float *shift, u32 *quads)
{
    for (u32 ring = 0; ring < frame->header.detection.count; ring++)
        if (!los_overlay_draw_label_at(batch,&frame->labels[ring*4],shift,
                los_detection_label(frame->header.detection.mode,ring),
                los_detection_colour(frame->header.detection.mode,ring),quads)) return 0;
    return 1;
}

#endif
