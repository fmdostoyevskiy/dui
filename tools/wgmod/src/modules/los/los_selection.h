/* Identification belongs to the viewing team, not the unit's owner. BA6C60
 * resolves allies/shared spotting into visibility+28+16*team: 0 hidden,
 * 1 visible/unidentified, 2 identified, 3 unresolved. BA9AE0 publishes that
 * same state to the UI; the selected panel requires 2 at 11E0339. */
#ifndef WGMOD_LOS_SELECTION_H
#define WGMOD_LOS_SELECTION_H

static volatile u32 g_los_authorized_id = 0xFFFFFFFFu;

static int los_selection_identified(const u8 *unit)
{
    const u8 *world = *g_world_terrain_manager;
    if (!mapped_ptr(world,0x68)) return 0;
    /* BD5A4E -> 70AC20: current viewing player is world+64; team is player+5C. */
    const u8 *player = (const u8 *)*(const u32 *)(world+0x64);
    if (!mapped_ptr(player,0x60)) return 0;
    u32 team = *(const u32 *)(player+0x5C);
    if (team >= 25) return 0;
    if (!mapped_ptr(unit,0x144)) return 0;
    const u8 *visibility = (const u8 *)(*(const u32 *)(unit+0x140) & ~3u);
    return mapped_ptr(visibility,0x28+25*16) && visibility[0x28+team*16] == 2;
}

#endif
