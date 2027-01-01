/* ------------------------------------------------------------------------------------------------ */
/* The game's olive HUD palette                                                                      */
/*
 * Every colour the mod draws comes from here (what is on the ground by default: the player can pick others, colors.h): the in-game HUD's olive theme, TUIWargame2CockpitStyleGuide #76 in
 * pc\ndf\patchable\ui\components.ndfbin (MainStyleGuides[0] of TUIWargame2InGameResources #2204; #326 is a
 * blue-grey variant we don't use). Values are copied unchanged, alpha included, as 0xRRGGBBAA (the UI drawer's
 * order; GP_ARGB converts for the LoS meshes, whose vertices are 0xAARRGGBB). Generated from an ndf-dump of
 * that file; the index in each name is the game's own list index, which the game's widgets refer to.
 *
 * Roles worth knowing:
 *   GP_TEXT_0    #9FD099  the HUD's text (also GP_BLOCK_34, and the text glow)
 *   GP_TEXT_15   #FAFFFF  white text
 *   GP_BLOCK_5   #2B351D  a179: the selected-unit panel's background (Draw 0x11E3EE0 fills "colour 5")
 *   GP_BLOCK_32  #4A5333  olive block (GP_BLOCK_0 is the same at a150)
 *   GP_LINE_0    #9CA874  a179: the HUD's lines and borders
 *   Morale states, as the game's panel colours its word (0x11DE900 -> 0x117EA80, the style's text list):
 *     calm GP_TEXT_9 #75FFFF, worried GP_TEXT_12 #7FFF75, shaken GP_TEXT_3 #FFA845, panicked GP_TEXT_6 #FF5454.
 */
#ifndef WGMOD_GAME_PALETTE_H
#define WGMOD_GAME_PALETTE_H

#define GP_ARGB(rgba) (((rgba) >> 8) | ((rgba) << 24))

/* BlockColorList */
#define GP_BLOCK_0   0x4A533396u
#define GP_BLOCK_1   0x829656B3u
#define GP_BLOCK_2   0xFFFFFFFFu
#define GP_BLOCK_3   0x757575B3u
#define GP_BLOCK_4   0x222426B3u
#define GP_BLOCK_5   0x2B351DB3u
#define GP_BLOCK_6   0x0C2C2EFFu
#define GP_BLOCK_7   0x383C3DFFu
#define GP_BLOCK_8   0xFFFFFFFFu
#define GP_BLOCK_9   0x0000004Bu
#define GP_BLOCK_10  0x191919F0u
#define GP_BLOCK_11  0x35793DFFu
#define GP_BLOCK_12  0x354045FFu
#define GP_BLOCK_13  0x7FFF75FFu
#define GP_BLOCK_14  0x517A8CFFu
#define GP_BLOCK_15  0x75FFFFFFu
#define GP_BLOCK_16  0x8C6E51FFu
#define GP_BLOCK_17  0xFFA845FFu
#define GP_BLOCK_18  0x8C5151FFu
#define GP_BLOCK_19  0xFF5454FFu
#define GP_BLOCK_20  0x222426B3u
#define GP_BLOCK_21  0xFFFFFF4Bu
#define GP_BLOCK_22  0x000000FFu
#define GP_BLOCK_23  0x35793DB3u
#define GP_BLOCK_24  0x795335FFu
#define GP_BLOCK_25  0x757575FFu
#define GP_BLOCK_26  0x4E4237FFu
#define GP_BLOCK_27  0x356579FFu
#define GP_BLOCK_28  0x793535FFu
#define GP_BLOCK_29  0x000000B3u
#define GP_BLOCK_30  0xCDD700FFu
#define GP_BLOCK_31  0x00000096u
#define GP_BLOCK_32  0x4A5333FFu
#define GP_BLOCK_33  0x1D2820FFu
#define GP_BLOCK_34  0x9FD099FFu

/* LineColorList */
#define GP_LINE_0   0x9CA874B3u
#define GP_LINE_1   0xFFFFFFFFu
#define GP_LINE_2   0x000000FFu
#define GP_LINE_3   0xFF0000FFu
#define GP_LINE_4   0x525252FFu
#define GP_LINE_5   0x265034FFu
#define GP_LINE_6   0xFF5454FFu
#define GP_LINE_7   0xFFFFFFB3u
#define GP_LINE_8   0xFFFFFF96u

/* TextColorList */
#define GP_TEXT_0   0x9FD099FFu
#define GP_TEXT_1   0x000000FFu
#define GP_TEXT_2   0x141414F0u
#define GP_TEXT_3   0xFFA845FFu
#define GP_TEXT_4   0xBABABAFFu
#define GP_TEXT_5   0x7FFF75FFu
#define GP_TEXT_6   0xFF5454FFu
#define GP_TEXT_7   0x7FFF75FFu
#define GP_TEXT_8   0xD6D6D6FFu
#define GP_TEXT_9   0x75FFFFFFu
#define GP_TEXT_10  0xDE5A0FFFu
#define GP_TEXT_11  0xFF0000FFu
#define GP_TEXT_12  0x7FFF75FFu
#define GP_TEXT_13  0xFF0000FFu
#define GP_TEXT_14  0xDE5A0FFFu
#define GP_TEXT_15  0xFAFFFFFFu
#define GP_TEXT_16  0xFFFFFF64u
#define GP_TEXT_17  0xFFFFFF28u
#define GP_TEXT_18  0x00FF00FFu
#define GP_TEXT_19  0x27A137FFu
#define GP_TEXT_20  0xFEA901FFu
#define GP_TEXT_21  0x878787FFu
#define GP_TEXT_22  0xB3B3B3FFu
#define GP_TEXT_23  0xFFAF31FFu

/* OverBlockColorList */
#define GP_OVERBLOCK_0   0x0000004Bu
#define GP_OVERBLOCK_1   0xFFFFFF4Bu
#define GP_OVERBLOCK_2   0x75FF754Bu
#define GP_OVERBLOCK_3   0x00000066u
#define GP_OVERBLOCK_4   0x000000B3u
#define GP_OVERBLOCK_5   0xFFFFFFFFu
#define GP_OVERBLOCK_6   0x00000099u

/* Player colours, outside the olive style: pc\ndf\nonpatchable\systemcolor.ndfbin, TPlayerColorHelper #0,
 * ColorByAllegiance[0] (#1): SelfColor #5 is the local player's, PlayerColors[0] #6 an ally's. Color (translucent)
 * tints the unit labels' plates; Color_Secondary is the same hue, lighter and opaque. The artillery ring uses them
 * (user, 2026-12-12: the ring starts in the label colour, then the lighter one as the aim fills). GP_TEAL is
 * Color_03_Teal of pc\ndf\patchable\gfx\gdconstanteoriginal.ndfbin. */
#define GP_PLAYER_SELF        0x1E366899u
#define GP_PLAYER_SELF_LIGHT  0x5A96B4FFu
#define GP_PLAYER_ALLY        0x4D693CC8u
#define GP_PLAYER_ALLY_LIGHT  0x66B621FFu
#define GP_TEAL               0x00D1FFFFu
/* Not the game's: a dark, dull violet for reverse orders (user, 2026-12-30, from DUI-karolcha-edition; burnt orange
 * was close to a hunt's orange). */
#define GP_VIOLET             0x7A3D9CFFu
/* The artillery ring's resting colour (user, 2026-12-12: "a much darker blue"): the label colours at 45% of their
 * brightness and a higher alpha, so the dark ring still reads on the ground. The one derived pair here: the game
 * has no such shade. */
#define GP_PLAYER_SELF_DARK   0x0D182ECCu
#define GP_PLAYER_ALLY_DARK   0x232F1BCCu

#endif
