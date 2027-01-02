# Making an addon

An addon is a module: a folder of C headers under `src/modules/`, compiled into `dui.dll` with the rest. The game loads one
`dui.dll`, so there are two ways to hand an addon out: send the folder as a pull request, or build a `dui.dll` of your own
(`sh package.sh` makes the zip). Two addons together need one build with both.

To build you need clang and lld 20, and for the tests Python 3, 32-bit libc and an unmodified `WarGame3.exe`; see
[DEVELOPMENT.md](../../DEVELOPMENT.md). Findings about the game's code are in [`tools/re`](../re/).

## Start from the compass

`src/modules/minimap` is the smallest module: one hook, one switch. To make `mine` from it:

1. Copy the folder to `src/modules/mine`. Keep `config.h` (settings) and `module.h` (what the module is), and put the code in
   `mine.h`, in place of `minimap.h` and `minimap_layout.h`. Every name at the top level needs a prefix of your own, as the whole mod is compiled as one file.
2. Add a line to `src/modules/list.h`, below everything the module needs: `X(MINE,mine,"mine")`. That gives the id `WF_MINE`,
   the description `module_mine` and the name in the log.
3. Add `#include "mine/module.h"` to `src/modules/modules.h`, above the table.
4. Add your settings to `dui.ini` with the same defaults as in `config.h`; `tests/check-config.py` compares the two.
5. `sh build.sh`, then `sh tests/run-all.sh` ([below](#test-it)).

There is room for 31 modules, 128 rows on the options page and 16 handlers on one shared hook.

## The description

`module.h` holds one `wg_module` (`src/lib/module.h`):

| Field | |
| --- | --- |
| `.library` | The library version it was made for: `WG_LIBRARY_AT(1,0)`. Required |
| `.config` | Reads its settings from `dui.ini`, before anything is installed |
| `WG_ROWS(..)` | Its settings on the options page |
| `.on` | Its switch. While that is 0 at the start, nothing below happens |
| `.guards` | The stretches of the game it was written against, its own and those of the library parts it reads with |
| `.install` | Places its hooks and adds its handlers |
| `.installed` | Called after that, with 0 when it was undone |
| `.disable` | More to clear than the switch, when a fault turns the module off |
| `.needs` | Services and modules it cannot do without: `WG_NEEDS(DRAW) \| WG_NEEDS(HUD)`. It stays off without them |
| `.uses` | The same, but it only does less without them |

The core does the rest. It compares the guards, installs each module as a whole or not at all, and logs `mine on` or why not.

The options page is filled from the rows, each a macro with a sub-tab, a place on it and a heading; `module.h` lists the
sub-tabs and the arguments. `ST_MAIN` is for the switch of your whole feature: it is on START as well, where its name leads to your sub-tab. A row's place must be free, and the rows under one heading follow each other. Write each on one line, as
`tests/check-settings.py` reads them from the source.

## The library version

The library has a version of its own, `major.minor` (`src/lib/version.h`). The log and the options page show it.

- **Minor** goes up when something is added. An addon made for 1.0 works with 1.3.
- **Major** goes up when something listed under [What the library offers](#what-the-library-offers) is removed or changed. An
  addon made for 1.0 has to be looked at before it can be used with 2.0.

State the lowest version that has what you use. An addon made for another major version or a newer minor one stays off, as does one
that states none. Its rows on the options page are greyed and say which version it was made for. After checking it against a
new major version, change the number.

A changed library can also keep an old addon from compiling; the compiler then names the place. Anything in `src/lib` that is not
listed here can change without a new version.

| Version | |
| --- | --- |
| 1.0 | The first one |
| 1.1 | `ST_MAIN`; the sub-tabs START, PANELS, SIGHT, ORDERS, ARTILLERY and LOG. `ST_HUD`, `ST_FIELD` and `ST_EVENTS` still work and mean PANELS, SIGHT and LOG |

## Hooks

**A hook that several modules want is already there.** Add a handler in your installer and name the service in `.needs`:

```c
static void mine_hud_gone(void) { ... }
static void install_mine(void) { handler_add(WH_HUD_GONE,WF_MINE,0,(void *)mine_hud_gone); }
```

The third argument is the place among the other handlers; lower runs earlier. Each handler runs behind its own module's guard.

**For anything else, hook the game yourself.** Any number of modules can hook the same function or vtable slot:

```c
static fn_panel_draw mine_next = (fn_panel_draw)0x0120DF10;
static void THISCALL mine_draw(void *widget, void *ctx)
{
    mine_next(widget,ctx);                              /* the other modules, then the game */
    WG_GUARD(WF_MINE) { mine_draw_more(widget,ctx); }   /* ours */
}
static void install_mine(void) { hook_slot(0x1A02AF8+8,0x120DF10,(void *)mine_draw,&mine_next); }
```

Always call `mine_next`, and outside the guard. A hook that sometimes leaves it out takes `hook_replace` or `hook_slot_replace`,
and only one module can do that to a function.

**Guard the game's code.** Whatever your code relies on (the function you hook, a layout you read) goes into a table of
fingerprints named in `.guards`. On another version of the game the module then stays off instead of crashing it:

```sh
python3 ../re/fingerprint.py 0x1A02AF8:0x38 0x120DF10:0x1D14
```

## Rules

- **Only change what is on the screen.** Every player's game runs the same simulation; writing to its memory breaks the match.
- **Know your thread.** HUD handlers run on the UI thread, `WH_WORLD_DRAW` on the render thread, and the simulation's objects may
  only be followed on the thread that owns them (`WH_WORLD_TICK`, `WH_GROUND_FILL`, `WH_LABEL_UNIT`, `WH_DAMAGE_TICK`). Copy
  values from one to the other, never pointers.
- **Check every pointer** out of the game's memory before following it: `readable` for the HUD's objects, `mapped_ptr` or
  `probe_copy` for the simulation's.
- **Put code that reads the game behind `WG_GUARD`.** After three faults within five seconds the module is off, and the game goes on.
- **No C runtime and no large locals.** `runtime.h` has the few functions there are. A function may use up to 4 KB of stack;
  larger buffers are `static`.
- **Use the library** and, in `tests/modules.txt`, as little of other modules as possible. What two modules need belongs in `src/lib`.
- Colours come from the game's own palette (`game_palette.h`, `widgets.h`).

## What the library offers

These names are what a library version promises. How each is used is written in its file in `src/lib`.

### Modules, hooks and log

| Name | File | |
| --- | --- | --- |
| `wg_module` `WG_ROWS` `WG_GUARDS` `WG_NEEDS` `WG_LIBRARY_AT` | `module.h` `version.h` | The description |
| `ST_MAIN` `ST_SWITCH` `ST_STEPS` `ST_LIST` `ST_PICK` | `module.h` | Rows of the options page |
| `hook` `hook_replace` `hook_slot` `hook_slot_replace` | `patch.h` | Hooking a function or a vtable slot |
| `patch_bytes` `patch_u32` `patch_call` | `patch.h` | Changing the game's code in place |
| `wg_fingerprint` `images_match` | `patch.h` | The game's code as it was made for |
| `handler_add` | `handlers.h` | Hearing of a shared hook |
| `WG_GUARD` | `fault_guard.h` | Containing a fault |
| `readable` `mapped_ptr` `probe_copy` | `pointers.h` `game_api.h` | Checking a pointer |
| `log_s` `log_hex` `sbuf` `SBUF` `sb_s` `sb_i` `sb_u` `sb_f` `sb_clock` `sb_log` `first_time` | `runtime.h` `text.h` `util.h` | Log and text |

### Shared hooks

| List | Handler | Needs | When |
| --- | --- | --- | --- |
| `WH_HUD_DRAW` | `hud_draw_fn` | `HUD` | Before the HUD of a match draws itself |
| `WH_HUD_INPUT` | `hud_input_fn` | `HUD` | An input event, after the game's own widgets |
| `WH_HUD_GONE` | `hud_gone_fn` | `HUD` | The HUD of the match is gone |
| `WH_WORLD_TICK` | `world_tick_fn` | `WORLD` | On the simulation's thread, while the match runs |
| `WH_WORLD_DRAW` | `world_draw_fn` | `WORLD` | Drawing on the ground |
| `WH_GROUND_FILL` | `ground_fill_fn` | `GROUND` | Lines, rings and captions on the ground are laid out |
| `WH_GROUND_STEP` | `ground_step_fn` | `GROUND` | Moving them along with a unit |
| `WH_GROUND_OVER` | `ground_over_fn` | `GROUND` | The match is over |
| `WH_LABEL_UNIT` | `label_unit_fn` | `UNIT_LABELS` | Each unit of a label |
| `WH_LABEL_TICK` | `label_tick_fn` | `UNIT_LABELS` | Then the label |
| `WH_DAMAGE_TICK` | `damage_tick_fn` | `DAMAGE_TICK` | A unit's suppression was worked out |
| `WH_PANEL_GONE` | `panel_gone_fn` | `UNIT_PANEL` | The selected-unit panel is about to be freed |
| `WH_SCORE` | `score_fn` | `RAIL` | The rail has read the score |

### Drawing

| Name | File | |
| --- | --- | --- |
| `pdraw` `pd_drawer` `pd_rect` `pd_frame` `pd_text` `pd_submit` | `draw.h` | Rectangles and text on the HUD; needs `DRAW` |
| `pf_load_once` `pf_pick` `pf_num` | `draw.h` `panel_gdifont.h` | The mod's font, and the one for numbers that change |
| `wd_button` `wd_hover` `wd_text_w` `wd_text_fit` `wd_align` `wd_base` `wd_set` `wd_in` `wd_click` | `widgets.h` | Buttons, measured text, clicks |
| `rail_page` `rail_page_add` `rail_lines` `rail_line` `rail_tool` `rail_tool_add` | `rail_parts.h` | A list or a set of buttons on the rail |
| `gm_frame` `gm_round` `gm_strip` `gm_room` `gm_spare_room` `gm_strip_new` `gm_point` `gm_height` `gm_half` | `ground_marks.h` | Lines and rings on the ground |
| `gm_follow_add` `gm_aim_way` `gm_bind` `gm_step` | `ground_marks.h` | Moving them along with a unit |
| `gm_text` `gm_caption` | `ground_marks.h` | Captions on the ground |

### Reading the game

| Name | File | |
| --- | --- | --- |
| `sim_ticks` `sim_now` | `game_clock.h` | The match clock |
| `local_team` | `match.h` | The local player's team |
| `world_units_per_metre` `world_ground_height` | `world.h` | Distances and the terrain |
| `uo_object` `uo_unit_position` `uo_owner` | `unit_orders.h` | Units in the simulation; guards: `g_unit_orders_guards` |
| `unit_map` `ui_module` `loc_text` | `game_api.h` `game_text.h` | Units and texts on the HUD's side; guards: `g_unit_data_guards` |
| `key_down` | `keys.h` | Keys; guards: `g_keys_guards` |

## Test it

`sh tests/run-all.sh` runs without the game's window, but needs its exe. For a new module, some lists have to be brought up to date:

- `dui.ini` must have every setting with its default.
- The run stops at the patched places, which now include yours. `python3 tests/check-patches.py --update` records them. Look at the difference in `tests/patches.txt`:
  only lines of your own should appear.
- `python3 tests/check-modules.py --update`, only if you meant to use another module's code.
- To have your rows checked for length and steps, add your `config.h` to `tests/module-settings.h` and a `MODULE(..)` to
  `configure` in `tests/settings.c`. A row of numbers also takes its range in `tests/check-settings.py` (`kept`).

`tests/check-standalone.py` compiles your module as the only one in the mod and reports a missing include.

Then start a match. The newest file in `dui_logs`, next to the exe, says whether your module is on, and if not, why.

## Changing the library

`tests/check-library.py` compares the names listed above with `tests/library.txt`. When one is removed or changed it asks for a new major
version, when one is added for a new minor one. Change `src/lib/version.h`, add a line to the table of versions above, and run it with
`--update`.
