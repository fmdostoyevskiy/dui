# Pre-release bug sweep

One reviewer per section. To dispatch one: "Do area 6 in `tools/wgmod/review-areas.md`" (or "pass A").
Paths are relative to `tools/wgmod` unless they start with `tools/`.

Baseline on 2026-12-26, at `cfa2087`: `sh tests/run-all.sh` passes.

## Rules for every reviewer

- **Report only.** Do not edit, commit or clean up anything in the repository.
- Each finding gives `file:line`, a concrete failure (what state or input leads to what wrong result), a severity,
  and whether you **reproduced** it or only **read** it.
  - *Severe:* crash, hang, memory corruption, or a write into game state.
  - *Wrong:* wrong information shown, or input that is lost or goes to the wrong place.
  - *Minor:* cosmetic, or only reachable with an unusual setting.
- Also say what you checked and found sound, and what you did not get to.
- Work in the main tree. The startup tests read the gitignored `Wargame Red Dragon/` folder, which a git worktree
  lacks.
- Do not run `tests/run-*.sh` while other reviewers are working: they all write to `build/`. Build repro tests in
  your own scratch directory.
- Read the `README.md` section and the `tools/re/` notes for your area first.
- Follow each pointer and value as far as it goes, even into another area's file. Report it, and name the area.

Settled decisions, not bugs:

- The panel shows real simulation ammo, never the game's display ammo.
- All drawn UI uses the game's olive HUD palette (`src/lib/game_palette.h`).
- The minimap ping keeps the stock pulse and size.
- LoS SLT, OPT and WPN rings are mutually exclusive; FA and MESH are independent.
- Free (cursor) LoS draws only the mesh and the centre dot, never rings.

## Code areas

All files are in `src/`. `panel_font.h` and `ground_font.h` are generated and out of scope.

### 1. Startup and patching (~540 lines)

- Files: `wgmod.c`, `runtime.h`, `config.h`, `module.h`, `modules/`, `patch.h`, `loader.c`, `version_proxy.h`, `version.def`,
  `kernel32.def`, `dui.rc`, `loader.rc`, `../dui.ini`
- Tests: `run-startup.sh`, `run-loader.sh`
- Check: missing, malformed or out-of-range INI values; the hand-written CRT replacements; rollback of a failed
  patch group; dependencies between features in `install_game_features`; an unsupported game build.

### 2. Fault containment (~550 lines)

- Files: `fault_guard.h`, `crash_log.h`, `game_api.h`, `game_palette.h`
- Tests: `run-crash-log.sh`, `run-lint-sim-reads.sh`
- Check: what a cut-short frame leaves behind (locks, draw state, half-written snapshots); strike counting and
  `dui.fault`; what the sim-read lint fails to catch.

### 3. LoS computation (~2090 lines)

- Files: `los.h`, `los_overlay.h`, `los_ground_query.h`, `los_garrison.h`, `los_detection.h`, `los_update.h`,
  `los_extras.h`, `los_adaptive.h`, `los_profile.h`
- Tests: `run-los.sh`
- Check: array and queue bounds; cleanup of engine allocations on every path; stale results after the selection,
  viewer or match changes; budgets that can starve work forever.

### 4. LoS drawing and input (~1240 lines)

- Files: `los_mesh.h`, `los_overlay_draw.h`, `los_contour.h`, `los_contour_draw.h`, `los_extras_draw.h`,
  `los_labels_draw.h`, `los_render_task.h`, `los_controls.h`, `los_selection.h`, `los_follow.h`,
  `los_battle.h`, `view.h`
- Tests: `run-los.sh`
- Check: vertex and index buffer limits; render task ownership; Alt, double tap and click state after Alt+Tab,
  focus loss or leaving a battle.

### 5. Order display (~1000 lines)

- Files: `orders.h`
- Tests: `run-orders.sh`, `run-fuzz-orders.sh`
- Check: simulation pointer chains; route and queue walking; reused unit ids; expiry and fading.

### 6. Artillery marker (~1360 lines)

- Files: `artillery.h`, `artillery_ring.h`
- Tests: `run-artillery.sh`
- Check: recycled target ids; guns or targets destroyed mid-salvo; timers across pause and game speed. This code
  has crashed on an unmapped pointer before.

### 7. Panel data (~1080 lines)

- Files: `panel_model.h`, `panel_sim.h`, `panel_damage.h`, `panel_status.h`, `panel_weapons.h`
- Tests: `run-panel.sh`
- Check: consistency of snapshots taken across threads; large stacks and units with many weapons; capture table
  overflow and reuse.

### 8. Panel UI (~2060 lines)

- Files: `panel.h`, `panel_layout.h`, `panel_buttons.h`, `panel_lifecycle.h`, `panel_textures.h`,
  `panel_gdifont.h`
- Tests: `run-panel.sh`
- Check: click bindings that outlive the panel; texture and GDI leaks; device reset and resolution change; long
  names at every scale.

### 9. Rail and minimap (~1220 lines)

- Files: `rail.h`, `rail_layout.h`, `minimap.h`, `minimap_layout.h`
- Tests: `run-rail.sh`
- Check: hit rectangles against what is drawn; rosters with many, departed or spectating players; clock and score
  in every game mode.

### 10. Event log (~1330 lines)

- Files: `events.h`, `event_queue.h`, `event_policy.h`, `event_sound.h`, `event_objective.h`, `text_ascii.h`
- Tests: `run-events.sh`
- Check: queue overflow; UTF-16 and non-ASCII names; debounce and state left over into the next match; replays and
  spectating.

### 11. Unit labels (~1690 lines)

- Files: `labels.h`, `label_draw.h`
- Tests: `run-label-tile.sh`, `run-startup.sh` (label cache)
- Check: cache collisions and reuse; destroyed labels; merged and snapped plates; zoom extremes.

### 12. Small hooks (~600 lines)

- Files: `airport.h`, `income.h`, `weapon_icons.h`, `zone_names.h`
- Tests: `run-startup.sh`
- Check: reuse of an object's address; ownership of native strings; rounding and number formatting; what each does
  outside a multiplayer battle.

## Cross-cutting passes

These cover the whole of `src/`, for one concern each.

### A. Threads and lifetimes

State shared between the simulation, UI and render threads: missing or wrong ordering, torn reads, locks taken on a
guarded path. Also anything that survives a match ending, a return to the lobby or a second match.

### B. Hook sites and calling conventions

List every patched address and vtable slot. Check register, stack and flag preservation in each trampoline, two
features touching the same site, and which hooks still act after a feature is disabled by config, by a failed patch
group or by the fault guards.

### C. Release packaging

`README.md` and `dui.ini` against actual behaviour, `build.sh`, `package.sh`, `fontgen.py`,
`.github/workflows/release.yml`, licences, and untracked files in the repository root. Known already:

- CI builds with LLVM 18, `build.sh` defaults to LLVM 20, and CI runs no tests.
- The embedded Noto Sans glyphs are under the SIL OFL 1.1, and no licence notice ships with the release.

## Not covered

- `tools/wgtool` is not part of the release.
- In-game testing. A code review cannot replace it.
