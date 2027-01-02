/* Uses the same mesh submission and render lock as the LOS consumer. */
#ifndef WGMOD_LOS_EXTRAS_DRAW_H
#define WGMOD_LOS_EXTRAS_DRAW_H

static los_extras_frame g_los_extras_render;

/* One gray per weapon, in panel column order: the palette's white, Text[4],
 * Text[21] and Text[8]; a fifth weapon starts over. A minimum is the same gray,
 * dashed. Darker palette grays vanish on terrain. */
static u32 los_weapon_ring_colour(const los_weapon_ring *ring)
{
    static const u32 rgb[4] = {GP_LINE_1 >> 8,GP_TEXT_4 >> 8,GP_TEXT_21 >> 8,GP_TEXT_8 >> 8};
    return 0xFF000000u | rgb[ring->weapon%4];
}

/* The frame's points from the unit, x and y, and how they are shown: g_los_extras_shown has them where they are drawn. */
static struct { u32 id, flags, total; long long last; float origin[2]; float at[LOS_EXTRA_MAX_POINTS][3]; u8 known[LOS_EXTRA_MAX_POINTS]; } g_los_extras_ease;
static los_overlay_point g_los_extras_shown[LOS_EXTRA_MAX_POINTS];
static void los_extras_step(const los_extras_frame *frame, const float *centre)
{
    const los_extras_header *h = &frame->header;
    float part = los_ease_part(&g_los_extras_ease.last);
    int same = g_los_extras_ease.id == h->id && g_los_extras_ease.flags == h->flags && g_los_extras_ease.total == h->total &&
        los_way_near(h->origin,g_los_extras_ease.origin,h->units);
    memcpy(g_los_extras_ease.origin,h->origin,sizeof g_los_extras_ease.origin);
    u32 labels = los_extras_label_base(h);
    g_los_extras_ease.id = h->id; g_los_extras_ease.flags = h->flags; g_los_extras_ease.total = h->total;
    for (u32 i = 0; i < h->total && i < LOS_EXTRA_MAX_POINTS; i++) {
        const los_overlay_point *p = &frame->points[i];
        int known = i < h->next && p->state == 1, ease = same && known && g_los_extras_ease.known[i] && i < labels;
        for (u32 k = 0; k < 3; k++) {
            float target = p->position[k]-(k < 2 ? h->origin[k] : 0), *at = &g_los_extras_ease.at[i][k];
            *at = ease ? *at+(target-*at)*part : target;
            g_los_extras_shown[i].position[k] = *at+(k < 2 ? centre[k] : 0);
        }
        g_los_extras_ease.known[i] = (u8)known; g_los_extras_shown[i].state = i < h->next ? p->state : 0;
    }
}

static int los_extras_draw_strip(const los_extras_frame *frame, u32 start, u32 pairs, u32 colour, int dashed)
{
    static los_ribbon_row row[LOS_EXTRA_SEGMENTS+1];
    u32 from = 0, n = 0;
    for (u32 i = 0; i < pairs; i++) {
        const los_overlay_point *p = &g_los_extras_shown[start+i*2];
        int known = start+(i+1)*2 <= frame->header.next && p[0].state == 1 && p[1].state == 1;
        if (known) { los_ribbon_pair(&row[i],p,colour,2*LOS_PULL); n++; }
        if (!known || i+1 == pairs || (dashed && (i & 1))) {     /* a stretch ends here */
            if (n > 1 && !los_ribbon(&row[from],n,0)) return 0;
            n = 0; from = i+1;
        }
    }
    return 1;
}

static void los_render_extras(void *batch)
{
    if (!los_input_active()) return;
    if (!los_render_enter()) return;
    los_extras_frame *frame = &g_los_extras_render;
    /* A busy exchange keeps this thread's previous copy, as los_render_overlay; a stale one is rejected below. */
    if (__sync_bool_compare_and_swap(&g_los_extras_exchange,0,1)) {
        los_extras_copy_frame(frame,&g_los_extras_published);
        __sync_lock_release(&g_los_extras_exchange);
    }
    const los_extras_header *h = &frame->header;
    u32 controls = los_controls_state();
    u32 flags = controls & (LOS_CONTROL_WEAPONS | LOS_CONTROL_ARMOR);
    if (!(controls & LOS_CONTROL_HELD) || !flags ||
        h->flags != flags || h->id != g_los_extras_authorized_id ||
        GetTickCount()-h->tick > 250) goto done;
    u32 quads = 0;
    float centre[2] = {h->origin[0],h->origin[1]};
    los_way_take(); los_way_centre(h->id,h->units,centre);
    los_extras_step(frame,centre);
    los_ribbon_begin(batch,h->units);
    if (h->armor) {
        if (!los_extras_draw_strip(frame,0,25,co_argb(0xFF,CO_ARMOR),0) ||
            !los_extras_draw_strip(frame,50,9,co_argb(0xFF,CO_ARMOR),0) ||
            !los_extras_draw_strip(frame,68,9,co_argb(0xFF,CO_ARMOR),0)) goto done;
    }
    for (u32 i = 0; i < h->count; i++) {
        u32 start = los_extras_ring_base(h)+i*LOS_EXTRA_RING_POINTS;
        if (!los_extras_draw_strip(frame,start,LOS_EXTRA_SEGMENTS+1,
                i < h->supply ? co_argb(0xFF,CO_RESUPPLY) : los_weapon_ring_colour(&h->rings[i]),
                h->rings[i].minimum)) goto done;
    }
    if (!los_soft_flush()) goto done;
    /* Each weapon ring's name, as the detection rings' captions. */
    for (u32 i = h->supply; i < h->count; i++) {
        u32 start = los_extras_label_base(h)+(i-h->supply)*4;
        const char *name = h->names[h->rings[i].weapon];
        if (!*name || start+4 > h->next) continue;
        if (!los_overlay_draw_label(batch,&g_los_extras_shown[start],name,
                los_weapon_ring_colour(&h->rings[i]),&quads)) goto done;
    }
    if (quads) los_overlay_flush(batch,quads);
done:
    __sync_lock_release(&g_los_overlay_render_busy);
}

#endif
