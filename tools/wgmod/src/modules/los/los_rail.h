/* The LoS buttons on the rail, in place of its markers while Alt is held or latched. */
#ifndef WGMOD_LOS_RAIL_H
#define WGMOD_LOS_RAIL_H

#include "lib/rail_parts.h"
#include "los_controls.h"

static const u32 g_los_tool_control[RAIL_TOOL_BUTTONS] =
    {LOS_CONTROL_STEALTH, LOS_CONTROL_OPTICS, LOS_CONTROL_WEAPONS, LOS_CONTROL_ARMOR, LOS_CONTROL_MESH};

static int los_tool_open(void) { return g_los_overlay && g_los_key_state && los_input_active(); }
static u32 los_tool_lit(void)
{
    u32 controls = los_controls_state(), lit = 0;
    for (u32 i = 0; i < RAIL_TOOL_BUTTONS; i++) if (controls & g_los_tool_control[i]) lit |= 1u << i;
    return lit;
}
static void los_tool_click(int button) { los_control_toggle(g_los_tool_control[button]); }

static const rail_tool los_tool = {
    WF_LOS, {"SLT","OPT","WPN","FA","MESH"},
    {"STEALTH / EXPOSURE","OPTICS / SPOTTING","WEAPON RANGES","FRONT ARMOR","LINE OF SIGHT MESH"},
    los_tool_open, los_tool_lit, los_tool_click
};

#endif
