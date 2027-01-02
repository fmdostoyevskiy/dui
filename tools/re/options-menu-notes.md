# The options menu

Build 131544, static analysis (2026-12-27), and the page rectangles from one run's `dui.log`. Used by
`tools/wgmod/src/modules/settings/settings.h`.

## Menu and tabs

`TUIWargame2OptionsMenu`, constructor `0x122AF90`.

| Offset | |
|---|---|
| +0x08 | main container `TUIWargame2OutGameMainContainer` (vtable `0x1A09B78`); its +0x154 is the screen manager |
| +0x0C | button bar `TUIWargame2OutGameCubeAction` (vtable `0x1A06638`), buttons at +0xBC, nine slots, all in use |
| +0x18 | the buttons' listener, vtable `0x1A05770`: slot 0 = `0x1238C80(button, id)`, ret 8 |

Listener ids: 0 gameplay, 1 controls, 2 audio, 3 video, 4 interface, 5 credits, 8 apply (jump table `0x1238FFC`).
The five pages are screen states 1 to 5 in that order (`0x1294F60`, pages built in `0x1295A90`).

The Escape menu in battle (`TUIWargame2EscapeMenuScreenMenu`, listener `0x11CAEE0`, id 9) calls `0x12930D0` with state 1
on the same kind of manager, so it opens the same pages.

## Pages

| Page | Vtable | Container | Draw (+8) | Input (+12) |
|---|---|---|---|---|
| gameplay | `0x1A05508` | +0x100 | `0x1243220` | `0x10D4780` |
| video | `0x1A05578` | +0x100 | `0x1243220` | `0x10D4780` |
| audio | `0x1A055F8` | +0x100 | `0x1243220` | `0x10D4780` |
| interface | `0x1A05668` | +0x100 | `0x1243220` | `0x10D4780` |
| controls | `0x1A05AE8` | +0x6C | `0x1243410` | `0x10C5290` |

The first four share the constructor `0x122C3E0`; the controls page's is `0x122CEF0`. Their contents are data
(`pc\ndf\patchable\gameoptionsinterface.ndfbin`), the tab buttons are not, hence the mod's own tab on the page.

- Widget: rectangle +0x14, flags +0x26, parent = `[w+8] - 0x54` (`0x10C1EC0`), or none when `[w+8]` is 0.
- Style: `[[container+0x1C]+0x70]`, then `[[style]+0x10]`: rectangle drawer +0x10, scale object +0x1C.
- The menu is a picture of a laptop (`HQ_ForeGround_Computer.png`, drawn over the pages). The pages are children of a
  `TUIOutgameOffscreenContainer` (vtable `0x1A09B2C`, draw `0x10D3D90`, input `0x10D4B80`), which is drawn into a picture
  that fills the laptop's screen. A page fills it: `0,0,919,725` at scale 1.00 on 1920x1200 (from `dui.log`), which is
  277,283 to 1196,1008 on the screen. The laptop's frame covers the outer 8 pixels, its shadow about 26.
- Pages are laid out from the picture's corner, but input events carry screen coordinates. The container passes a
  converter down (`0x129AD70`): the point minus the corner of the container's parent.
- Mouse input as the pages get it: the window message handler `10E5E00` sends moves and the wheel itself and buttons through
  `10E4FC0`. `+2E` is 1 while the left button is held (also in moves), `+38` is 1 in the press and 2 in the release, and
  `+28` is the wheel's turn, read and cleared by `10E2840`. `10E4200` runs before each of them for touch input: its
  events carry the last touch's position and never `+2E`, and it sends a tap's press and release together.

## To check in the game

The tab and its first page (seven settings) worked in the game on 2026-12-27; the log sent with that report was from a
start in which the options menu was not opened. Still to check:

- the eight sub-tabs in the left column, the names on START that lead to them, and every setting on them, from the main menu and from the Escape menu in battle
- a row marked AFTER RESTART: `dui.ini` has the new value, and the next start follows it
- the font: built-in and back
- `dui.log`: one `options page N rect` line per page seen, one `options page: [section] key=value` line per change
