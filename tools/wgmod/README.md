# Dostoyevsky UI

HUD tweaks for Wargame: Red Dragon. The mod is `dui.dll`, with its settings in `dui.ini`. The game loads it through
a small `version.dll` proxy (`src/loader/loader.c`). The source directory keeps its earlier name, `wgmod`.
Only works with `WarGame3.exe` build 131544. On any other build it checks the code it patches, finds a mismatch, and does nothing.

## Features

- **Airport countdown**: planes being refuelled / rearmed / repaired in the airport panel show the seconds until they're
  ready (white digits on a dark box, top-right of the plane icon) instead of the sliding progress bar.
  The refuel / rearm / repair icons stay. `[airport] countdown=0` in `dui.ini` brings the bar back.
- **Instant weapon icons**: the weapons-off order now flips the selected unit's weapon buttons straight away, as
  clicking a single weapon does, instead of about a second later. Only the icons change: the weapons themselves
  switch off at the same moment as before (one network turn later, for either method). Disabled in the
  shipped INI; `[weapons] instant_icons=1` enables it.
- **Minimap compass**: subtle N/E/S/W labels just inside the minimap edges, aligned with the existing north arrow.
  The letters remain upright while their positions follow map and camera rotation, including snap transitions.
  Enabled by default; `[minimap] compass=0` restores the stock minimap after restarting. Works with either HUD.
  Native Windows appearance/alignment validation is pending.
- **Decimal points and income**: the purchase button shows one decimal place on available points and income per tick,
  for example `79.0  +3.5`. Shared command-zone income is the team's zone income divided by its player count;
  the game truncates that share, and the mod shows it exactly, rounded to a tenth (7 split between two players
  shows `+3.5`, not `+3`). Points and per-player income are whole numbers, so their digit stays zero.
  If the sim-side capture's dependencies do not match, the income shows the game's whole share with `.0`.
  Enabled by default; `[income] decimals=0` restores integer counters after restarting.
  Native Windows appearance validation is pending.
- **Objective names**: the game names command zones by your side, ALPHA, BRAVO... for NATO and ANNA, BORIS... for
  PACT. `[objectives] names=blue` always uses the NATO list and `names=red` the PACT list, on either side. Only your
  own screen changes. `[objective:NAME]` event overrides match the name shown. Off by default (`names=0`).
  Native Windows validation is pending.

Each feature checks its own patch sites, so a mismatch disables only that feature.
Before those checks, the mod validates the executable's PE layout, load address, and
readable image ranges. An unsupported image gets no hooks; the `version.dll`
proxy still forwards to the system library. Feature patches are installed as groups: allocation or page-protection
failure leaves that group's original game code and vtables untouched. Rail and
event-log patches share a group because their input and notification paths depend
on each other. Failed instruction-cache flushing rolls the group back.

The redesigned panel fingerprints its suppression capture routines, maximum-suppression
helper and snapshot bridge before staging its capture hooks. Panel pointer cleanup hooks the shared destructor body, covering the
primary and both secondary-interface deletion paths before native cleanup frees
the panel's children. `sh tests/run-startup.sh` checks dependency rejection,
patch failures and all three destructor paths against the supplied executable;
native cleanup and deallocation are mocked in that test.

**Colours.** Everything the mod draws uses the game's own olive HUD palette (`src/lib/game_palette.h`), copied with its
alpha values from the in-game cockpit style guide (`TUIWargame2CockpitStyleGuide` #76 in `ui\components.ndfbin`).
New UI picks the palette entry with the matching role (text, line, block, warning, morale state...) rather than a
colour of its own. The morale colours are the ones the game's panel gives each state's word: calm cyan, worried
green, shaken orange, panicked red. The redrawn selected-unit panel uses normal HUD text green for calm
morale instead of cyan, so the calm label and bar blend into the rest of the panel.

**Colours on the ground** (`src/lib/colors.h`, `[colors]`, the options page's COLORS tab). Each kind of order, bought units, the salvo
rings, hidden ground, the edge of sight, the armor cone and the resupply radius have a colour of the player's choice; the
defaults are WARNO's own colours for orders (supply keeps the game's supply yellow) and palette entries for the rest. A change shows at once. Detection and weapon rings keep theirs, which carry a meaning.
With `[los] true_colours=1` (the default) what is drawn on the ground shows in about the colour it was given: the game's line shader takes a
colour for light, which made all of them much paler, so they are turned into light first (`gd_mesh_light`;
[notes](../re/los-notes.md), Colours). White is left as it was, except in captions. Ported from DUI-karolcha-edition; not yet seen in
game here.

The **selected-unit panel redesign** is in progress. `[panel] redraw=1` replaces the panel with the new layout
(see *Panel redraw* below); set it to 0 to keep the game's panel. For the game's own HUD font, put `BOMBARD_.ttf`
next to `dui.dll` (see *Panel font*); without it the panel uses its built-in font.

The **ground line-of-sight overlay** is available with `[los] enabled=1`. Hold left Alt: with no units
selected it follows the ground under the mouse; selecting one ground unit or helicopter anchors it to
that unit. With left Alt held, left-click the ground (not a unit or the HUD) to switch to mouse tracking while keeping the unit selected
(a click that places an order picked from the order panel or by hotkey does not switch);
click a unit to follow it again. Changing the selected unit also restores unit tracking. With a stack (more
than one unit) selected it follows the mouse, as with no selection. The viewing team must have identified a selected unit; merely spotted,
unidentified enemies cannot activate either tool. Hidden ground carries a world-aligned white grid
(`grid_m`, default 100 tactical metres) over a faint white wash; visible ground stays clear, with an
explicit white contour between them. Fire Pos. is not required.
For infantry occupying a building, visibility combines every available firing position in
that building block, using the game's Fire Pos. position list and sight offset. A sampled
point is visible if any position can see it, regardless of the squad's current position.
Intervening buildings, hills and forest still count along each ray. Both OPT and SLT use this
rule. Clear samples stop at the first visible origin; hidden samples check all origins, so
building overlays can take longer to update. Native Windows validation of garrison sight
and performance is pending.
Supply units with ground optics (trucks) get the normal tool: mesh, SLT/OPT rings and the FA cone.
With **WPN** on, every supply unit (trucks, helicopters, ships and FOBs) also shows a yellow,
terrain-following resupply-radius circle, uncaptioned, before the rings of any weapons it carries.
The radius comes from the game's resolved supply range for that unit, including its default-range
fallback. It shows geometric reach even when supply is empty or switched off, rather than promising
an active transfer. Suppliers without ground optics (FOBs, supply helicopters) show only that WPN
circle: no mesh, detection rings or FA cone. The same single-unit selection and viewing-team
identification checks apply. Planes do not activate either detection mode but keep their weapon rings.

Right Alt does nothing, and neither key does anything in the armory or menus. The tool exists only while left Alt is held: the rail buttons
(`SLT` / `OPT` / `WPN` / `FA`, below) change what it shows, and releasing Alt hides it. The next press
reopens it with the same buttons on; the first press of a game session enables only **MESH**.
**Double-tapping** left Alt (each press under 250 ms, the second starting within 350 ms of the first
release) latches the tool open: it stays up after Alt is released and the rail buttons work without
holding Alt. Another double tap closes it (on that release); a single tap while latched does nothing,
and a new match starts unlatched. `[los] alt_double_tap=0` turns this off.
While Alt is held, **MESH** replaces the players/event-log collapse button. It independently toggles
the hidden-ground wash, grid, and visibility contour. OPT/SLT rings and labels can be shown with the
mesh off. With only MESH enabled, the radius is the same as OPT would use, without displaying its rings.
A white line, as wide as the visibility contour and in its colour, runs around the mesh where the radius ends. With OPT or SLT
on, the widest ring runs there instead.

In mouse mode, the observer uses a ground-level sight point (terrain height plus the stock
520-engine-unit sight offset) and the stock ground sight limit (3500 tactical metres at the stock
distance multiplier). It draws only the mesh, the line around it and its centre dot: SLT, OPT, WPN and FA add no rings
or labels (and do not restart the sweep), and with MESH off nothing is drawn.
Cursor mode does not infer garrison firing positions or a real unit's cover/firing modifiers.

- **OPT — spotting** (the default): the selected unit's live optics against open-ground enemy stealth
  1 (Poor), 1.5 (Medium), 2 (Good), 2.5 (Very Good), and 3 (Exceptional), with one ring per tier.
  Helicopters use their ground `OpticalStrength`, as the game does against ground targets. The tool
  tracks ground only; air optics (`OpticalStrengthAltitude`) are never used.
- **SLT — exposure:** enemy optics 40 (Bad), 60 (Poor), 80 (Medium), 120 (Good), 170 (Very Good),
  and 220 (Exceptional) against the selected unit's live stealth, including current cover and firing
  modifiers, with one ring per tier. These reference enemies have stock ground sight (3500 tactical
  metres at the stock distance multiplier); the selected unit's own optics do not limit this tool.

Rings use the stock UI palette: Bad/Poor red, Medium orange, Good/Very Good green, Exceptional blue.
Each has a small ground-aligned category label on a dark background; labels occupy different angles
so coincident rings remain distinguishable. They mark detection limits before intervening terrain/forests;
use the hidden-ground grid alongside those rings. Equal distances share a ring location and reuse
terrain heights within a sweep. Spotting
stops at the maximum detection distance against Poor (1) stealth, capped by the live ground/helicopter
sight limit. Exposure stops at its outermost reference detection distance, capped by stock ground sight.
The shading, ring widths and labels all stay inside the resulting disk.
A mode, optics, or cover change refreshes the corresponding rings.

The rail buttons call `los_control_toggle()` in `src/modules/los/los_controls.h` with these bits during an Alt session.

| Control bit | Behavior |
| --- | --- |
| `LOS_CONTROL_STEALTH` | Exposure mode, using the selected unit's live stealth. Turns optics and weapon rings off. |
| `LOS_CONTROL_OPTICS` | Spotting mode, using the selected unit's live optics. Turns stealth and weapon rings off. |
| `LOS_CONTROL_WEAPONS` | Mounted weapon range envelopes. Turns stealth and optics modes off. |
| `LOS_CONTROL_ARMOR` | Independently toggles the hull's front armor sector (selected units only). |
| `LOS_CONTROL_MESH` | Independently toggles the terrain visibility mesh. Uses spotting range when neither OPT nor SLT is on. |

Calling an active toggle again switches it off. `los_controls_sync()` (in `src/modules/los/los.h`) starts a session
(`LOS_CONTROL_HELD` plus the saved toggles) when Alt goes down. On release it moves the toggles into
the `LOS_CONTROL_SAVED` bits of the same word and drops any toggle made without Alt. Before the first
session the saved toggles are `LOS_CONTROL_MESH`. `LOS_CONTROL_LATCHED`, flipped by a double tap
(`los_tap_track()`), keeps the session open while Alt is up; the session ends on the first sync that
sees neither Alt nor the latch.
Only one ring set (SLT, OPT or WPN) shows at a time; the cone and the mesh coexist with any of them or work alone.

Weapon rings show one envelope per switched-on weapon of the weapon panel's columns: its ground maximum
range, plus a dashed ring at its minimum range when it has one. A weapon with no ground range (anti-air)
shows its longer air range instead. Each weapon has its own gray from the palette (white, Text[4], Text[21],
Text[8], in panel column order) and every ring carries a ground caption with the weapon's panel name, like
the SLT/OPT captions. Weapons with the same name and range merge. These are
mounted ammunition limits, including disabled, empty, and reloading weapons; they do not promise a
valid shot or account for target armor, obstruction or turret traverse. Ranges remain independent of the
optics disk. The bounded renderer supports 8 distinct weapons (excess weapons
are omitted), using 60 segments per ring. Terrain heights are sampled progressively.

The white armor outline extends 337.5 tactical metres as a visual cue. Its opening reads the live armor
threshold: stock data gives 90° total, ±45° about **hull facing**. Its extent does not represent an armor
range. It follows hull rotation through a separate producer, without waiting for the LOS sweep. The cone
applies to ground/ship spatial kinds with at least 2 front armor (as the game shows it); infantry,
unarmored and armor-1 units, helicopters and aircraft never get it, even with FA on. Weapon rings also work for aircraft.
These new overlays share identification/selection gating, terrain sampling and the existing query time
budget. Their static terrain is refreshed every two seconds; moving snapshots freeze for at most 100ms
after initial geometry is available. Native Windows validation of the new layouts and appearance is pending.

The default stationary grid has 512 cells across the diameter, about 14m spacing for 3500m sight.
A coarse preview refines progressively. Moving sweeps start with a 16-cell lattice and 60-angle
ring terrain samples, then refine visibility boundaries and curved hidden terrain toward the configured spacing.
Known visible/hidden patches get priority over uniform and curved terrain. Once the initial lattice
is ready, boundary searches share the remaining query slots equally with patch sampling.
Moving grids use the largest power of two no greater than `cells`. Refinement stops when the snapshot
is at least 100ms old, then the next callback starts from the latest position. The last finished sweep
stays on screen until the next one finishes; only the very first sweep publishes its coarse preview, so
a moving unit no longer alternates between two resolutions. The displayed result is therefore up to two
sweeps old. The sample lattice is snapped to world coordinates (one extra cell of extent keeps the disk
covered), so successive sweeps sample the same ground points instead of shimmering as the unit moves.
Preview sampling itself can take longer on expensive terrain. Small optics/altitude changes
are adopted on the next sweep instead of continually restarting an unfinished helicopter preview.
Features falling between the initial probes can still be missed while moving. After 400ms without
movement, every endpoint of the configured grid is sampled and rings receive 360-angle terrain samples.
When the last moving sight snapshot still matches exactly and uses the configured grid size, its
samples and boundary searches carry forward into stationary refinement. Ready patches keep their
detail as new samples arrive. Changes to the sight context or grid size start a fresh sweep.
Both modes draw 360-piece circular ring outlines; moving rings interpolate terrain heights between
their 60 sampled angles, so circle tessellation no longer jumps when a unit stops. Finished
stationary detail stays visible during the two-second refresh cycle. Because a full stationary re-sweep
takes many seconds, the producer also rechecks the published 65x65 lattice level (for 512 cells) a few
points per callback, within a quarter of the query budget. Two changed points (smoke landing or
clearing in the sight lines) trigger a moving-style sweep, which shows the change within about 100ms
and then refines back to the full grid. Each sweep freezes its sight point
for consistent queries. Terrain vertices stay at their actual world coordinates. Heights and visibility
between probes are approximate, including the four interpolated terrain corners of each label; coarse triangles
can cross steep relief before refinement arrives. A guard band past the detection radius is
sampled at real terrain, wide enough for every patch size that touches the disk, and the renderer
clips hidden faces, grid lines and contours to the circle, so the rim stays round even while a
moving sweep is still coarse.

The contour renderer replaces the previous interpolated white shading. Each terrain triangle is
clipped into a uniformly coloured hidden polygon; clear vertices no longer produce a wide alpha
gradient. Hidden polygons get a faint white wash and two-metre white grid lines at fixed world
multiples of `grid_m`, following the mesh's own triangle planes. White contour strokes are four
tactical metres wide and draw above both. Shared transitions at every rendered lattice level
receive terrain and visibility queries, targeting a one-metre bracket with at most eight
probes per edge. These jobs share the callback budget and 512-slot cap with grid sampling; moving
snapshots still stop refinement at 100ms. Pending transitions use midpoint
crossings until queried. A bounded 32,768-edge cache also falls back to midpoint crossings when full. Fill opacity
and border colour are independent. All sampled interior islands survive the completed mesh; features
between probes can still be missed. This is a Wargame implementation informed by the WARNO notes,
with Wargame terrain/forest rules; it does not establish WARNO-equivalent calculations or speed.

The hidden-ground fill, grid and contour are built once per published sweep or settings change
(`los_build.h`) into layers of finished shapes whose neighbours share corners (`los_record.h`), and replayed each
frame, leaving out batches outside the camera. With `sweep=1` the worker threads build them, and publishing a mesh
only swaps two sets of layers; the render thread builds the rings, and everything when the game's answers are used or a
setting changes. The mesh is cut at the map's border. Grid-line pieces that follow each other are joined. Terrain heights of the lattice are kept from one sweep to
the next, and a visibility query stops as soon as relief alone settles it.

`[los]` exposes `enabled`, `cells` (even 16..512), `opacity` (1..100), `grid_m` (0, or 50..1000),
`budget_us` (1000..10000), `sweep` (0/1), and optional `profile` and `check` (0/1). Opacity scales the white wash's
alpha 48 and grid lines' alpha 160; strokes and detection rings retain their own strength. `true_colours` (0/1): see *Colours on the ground*.
`grid_m=0` hides the grid lines while keeping the wash.
The default 3000us query budget and 512-slot cap apply per cursor update; one engine call can exceed
the budget. A garrison sample finishes its origin checks before yielding, so a hidden sample
can also exceed that budget. `cells=256` trades stationary detail for faster refinement. Detection determines the
displayed radius; engine sight still supplies the forest-cost budget. `profile=1` logs measured
terrain/visibility call time, frame-copy time, mesh preparation, submission, first-preview latency
and transition-cache saturation. Query lines report the current sweep; render lines accumulate
since the previous report: `chunks` is the number of frames drawn, `max_chunk_us` the longest of them,
`batches` and `corners` what the layers sent to the game, `soft` the frames drawn with the moving picture (`los_soft_draw.h`). Each thread logs at most once per second. Measurements include timer
overhead. Use these in game to assess latency; local mock timings cannot establish game performance.

`sweep=1` (the default) works the mesh out without the game: the mod keeps a copy of the map's terrain triangles,
zones and smoke (`los_world.h`, `los_world_load.h`; the terrain is copied over the first second or two that LoS is open
on a map), and a radial sweep over that copy (`los_sweep.h`) answers every lattice point at once. The work
(`los_mesh_job.h`) runs on up to six threads of the mod's own (`los_workers.h`: half the processors less one, below the
game's in priority), which read and write only the mod's memory: the query thread hands them the unit, its sight and the
copy, and shows the finished mesh in a later cursor update. While a unit moves, a new mesh starts every 50 to
100 ms (half as long again as the last one took), always with all `cells`. The unit's position only changes when the
simulation steps, so the view glides from one position to the next in the time its last steps took (`los_glide.h`): it
trails the moving unit by about a step and ends exactly on it. A helicopter sees further, and forest costs it more, the
higher it is above the ground, so its range and forest cost travel along; the lattice keeps its width through small
changes of range, and the picture is carried over when it does change. The mouse observer and garrisons do not glide. The sweep looks a little beside each point,
so every point next to the boundary then gets a ray of its own (`los_tracer.h`); otherwise such points flip to and fro under way.

While the view moves, and for 0.4 s after, the picture is not a finished mesh but a distance per lattice point: how far it is from the
boundary, in cells, up to four (`los_soft.h` on the threads, `los_soft_draw.h` when drawing). Where the boundary crosses between two neighbours is
traced to a sixteenth of a cell, and the distances are averaged over the nearest points, which rounds corners and leaves straight lines alone.
Every mesh knows the moment it belongs to, and the picture is played by an even clock a little behind (`wanted`, from the
meshes' own pace): each frame the distances go their share of the way to the newest mesh's, and fill, grid and white line are cut where they
pass 0. The white line and the grid get soft edges a screen pixel wide, so that they do not break up while the camera moves, in the
finished mesh too. So the line slides instead of jumping from mesh to mesh, and nothing is shaded without a line round it. Patches smaller than a cell are left out
meanwhile, and areas that are just coming or going are fainter. Once the view rests, one finished mesh is worked out from exactly
there and takes the picture's place within 0.2 s.
The mouse can throw the free view hundreds of metres from one mesh to the next. The picture is therefore an eighth of the lattice wider than
a mesh on every side and keeps ground and distances of what the newest mesh no longer reaches, until the disk on screen has left it
too; each mesh has the heights of a narrow band around its disk as well. A view that is further ahead than that margin is taken over at once.
Fill, grid and lines are cut exactly at the disk's rim (`los_soft_fill_rim`), and the line around it (`los_overlay_draw_edge`) follows the same ground. Its line runs where the distances pass 0 too (`los_overlay_drawn`), so it is as smooth as on the move;
areas of fewer than eight points that are nowhere deep are left out of it (`los_soft_specks`): they are gaps narrower than a cell, and would show as rows of little squares. The game's own answers, as
described above, still make the mesh while the copy is loading, on a map the copy or a job fails on, for the rings with
MESH off, and with `sweep=0`. With `profile=1` every shown mesh, at most once per second, is logged as `LOS mesh`: its age when shown, the
time from start to finish (`wall_ms`) and the time all threads spent on it (`work_ms`). `LOS motion` tells how often the unit's position changed
(`steps`, and the mean and longest time between two) and how many meshes were started and shown.

`check=1` compares the mod's own sight tracer with the game. It repeats points the game has just answered on that
copy, and once per second logs how often both agree, the time one point takes each, and what the copy costs (`los_check.h`).
Up to 60 differences on a map are logged with their inputs, at most one of each kind per second. It has a budget of 1500us per cursor update of its own.
When the game has finished a mesh, the same one is also worked out by the radial sweep (`los_sweep.h`), compared at every
point the game answered and logged as `LOS sweep` with its time (`los_sweep_check.h`). With `sweep=1` the game no longer makes
meshes; instead it is asked about random points of the mesh on screen, logged as `LOS shown` (`los_mesh_check.h`).

The game helpers supply terrain, obstacle, forest and optics calculations. Query work runs after IA
cursor input, after its under-mouse unit list and mouse position are refreshed. Nested selected-unit
feedback forwards normally, sharing one query budget per input update. The root HUD input hook reports
left clicks even when the panel and rail redraws are disabled; LoS never edits the selection. An independently owned render task consumes
copied geometry, with no simulation queries or pointers on the render thread. The tactical UI proxy removes its task before
freeing resources. Code fingerprints disable the feature if the expected game code does not match.

**Visible orders** (WARNO-style, `[orders] enabled=1`, the default). Your own selected units show what they have been told to do, drawn on the ground without holding any key:
the current order follows the unit's planned route (road and detour included) to an arrowhead, and each
Shift-queued order follows as a fainter straight leg from where the previous one ends. Queued legs are straight because the game plans a route
only when an order starts; each becomes the real route once the unit begins it. Each order type has WARNO's look
(its `OrderDisplay.ndf`), in WARNO's own colours, except supply, which keeps the game's supply yellow.
A unit moving in its stack's formation shows its stack's order (move, fast move, reverse, hunt, supply, unload):

| Order | Line | End |
|---|---|---|
| move, follow | light blue | arrowhead |
| supply (resupply a unit, ask for or fetch supply) | supply yellow, as the LoS supply ring | arrowhead |
| fast move | strong blue | arrowhead |
| reverse | very light blue, solid | two wide arrowheads (`<<`) pointing back towards the unit |
| hunt (attack-move) | orange, hatched (45 m dashes, 30 m gaps) | arrowhead |
| attack, fire position | red, straight | circle on the target, no arrowhead |
| unload | none in place; green if it has somewhere to go | green circle |
| evacuate (aircraft) | none | gold circle, only when queued |
| load | light green | circles at both ends |
| land, climb, descend | none: they happen in place | larger circle |
| other orders | purple | arrowhead |

An unload in place or an evacuate queued after a movement line puts its circle (green, or a larger gold one) at
that line's end in place of its arrowhead; an unload with no line before it keeps its circle where the unit stands,
and an evacuate with none shows nothing (the game gives it no destination). Each line fades in from the unit (WARNO's start alpha 50 of 160) over its first 177 m, or its first half if it is shorter. The line goes along with the unit in every frame. A helicopter's or plane's starts at
the aircraft and comes down to the ground ahead of it. Seen from afar a line stays about three pixels wide, and its
arrowhead, circle and dashes grow with it, an unload's circle a third less. A route of more points than a line can have is thinned, not cut short. A target is followed only
while your team sees it. A deselected unit keeps its lines for one second, then they fade over two (WARNO's
timings). With `[orders] always=1` (off by default; "Always show orders" on the options page, live) all your units show
their orders all the time, selected or not; when lines run out of room, the selected units' are kept. `always_opacity` (10..100 percent, default 100)
makes those of units that are not selected fainter. Enemy and allied units never show orders: every client holds them (lockstep), so drawing them would leak
them. Fast move is a move whose group has a zero in byte +1 of its order options, the test the game's own click effect
uses; the road policy does not tell the two apart. `dui.log` records each distinct order the game sends (type, parameter class, road policy, how it is drawn).
Native Windows validation is pending.

**Bought units on their way** (`[orders] incoming=1`, the default). From the purchase until the units appear, a dashed
arrow runs from where they will enter the map to where you sent them: the player label's blue on the left team of the
score, red on the right one (blue while `[rail] redraw=0` leaves the side unknown). It follows the way the game's path
finder gives for the unit that will drive, straight when there is none. Your own purchases only, not planes. This is the
one place the mod asks the simulation for a route; the call writes only to its caller's memory.

**Artillery salvo marker** (`[artillery] enabled=1`, the default). When your stack, or
an ally's, gets an indirect-fire order, a ring lies on the ground around the aim point. Its size is the scatter
radius, the widest of the stack's guns. The ring is split into one arc per gun (up to four):

- the ring rests in a dark shade of its colour (`[colors] salvo_own`, blue; an ally's `salvo_ally`, green; with `true_colours=0` and the default, the label colours' shades);
- while a gun aims, its arc fills smoothly (not a second at a time) in the colour itself;
- once it fires, its arc has one unit per round: that colour aimed and not fired, the lighter shade in the air
  (draining over that round's flight time), the dark base landed, opaque black cancelled;
- a stack firing more than 20 rounds shows progress bands instead of per-round units.

The band is as thick for every stack as it once was for 10 km guns; a stack with a gun of 10 000 m range or more gets a band 1.5 times thicker still. Below the ring (captions 1.5 times the earlier size): rounds remaining/total, the HE value, or the AP value for rounds with no HE of their own such as MLRS bomblets (the weapon card's number, decoded from the ammo's damage family, Arme +0xE8), or SMOKE and "AIM Ns" while a gun aims, then "DISP Nm" (the ring's radius in displayed metres) until a smoke countdown starts. Captions are drawn at the font size they show at on screen (8 to 62 px, from the camera and the rail's screen
size), not as the 14 px font magnified, so they stay sharp when zoomed in; with `[rail] redraw=0` they keep the
14 px font. Seen from afar they grow: `text_size` (50..300 percent, default 120) is their size, `text_scaling` (0..100, default 50) how
much of the growth they get that would keep them 18 px high times the size; 0 leaves them a fixed size on the ground. They are drawn
taller where the ground tilts away, and sized again in every frame, so zooming changes them smoothly. The ring's band and outline keep a
least width on screen as well; its radius stays the real one. An ally's
marker carries their 4-character name. An attack on a unit goes on until the target is gone: each of its salvos gets a marker of its own.
The marker goes when the last round lands, except for a smoke salvo:
its ring stays and counts down the first cloud's 70 s (the game's smoke TimeToLive), from that round's impact. The
ring turns black, with one light band that drains clockwise, notched every 10 s, and the caption reads "SMOKE Ns". Orders are told apart per gun: the game
recycles ground targets' ids, so a new order that gets the last one's id (often, while the last rounds are still
in the air) is still a new marker.

The band is drawn outside the scatter radius, so nothing covers where rounds can land. Enemy fire is never shown (lockstep), and a unit target is followed only while
your team sees it. Rounds come from the game's projectile queue, matched to their gun. The radius is the game's
scatter formula for the shot as fired now: corrected while your side sees the target (or the target is not an
enemy's), uncorrected (x 2) otherwise. That is times 0.8, the hit-roll factor measured in game for default
experience. A round landing wider widens the ring. `dui.log` logs each change between corrected and
uncorrected, and each finished salvo's widest impact against the formula, to check that factor.

The earlier Fire Pos. overlay was tested successfully on native Windows. Alt-only activation and
moving-unit updates, ring labels, identification gating and the new contour renderer have local
regression coverage; native Windows performance and visual validation are still pending.
The ground target's sight offset uses the stock game data (0,0,520 engine units); data mods changing
that offset require a corresponding code change. The old probes, test shapes, tracing and compatibility
modes have been removed.

## Log

Each start of the game writes its own file, `dui_logs/dui_2027-01-31_20-15-09.log` beside the exe (local time, as the game
names its replays), so a crash's lines outlive the next start (`src/core/log_file.h`). Old files are never deleted. A `dui.log`
left by an earlier version is moved into the folder; when the folder cannot be used, `dui.log` beside the exe is written
instead. `dui.log` in the rest of this file and in the notes means the newest of these files. The first lines give the
mod's version, its library's, Windows' version (and Wine's), and the processor; the picture size, the monitor's and what Windows tells
the game about it follow in the first battle (`src/core/system_log.h`).

If `dui.dll` cannot be loaded, `version.dll` writes the log and shows a message with Windows' reason; the game runs
without the mod.

## Faults

The mod reads game objects that other threads own, so a read can now and then land on memory the game just freed.
Each place where a hook runs our code over such objects is guarded (`src/lib/fault_guard.h`), except the income
counter, which only repeats what the game's own code around it reads. If the code faults, the
frame is cut short instead of the game crashing: a label tile, a panel frame or an order line is missing for a
moment. The log starts with the mod's version and build stamp, and gets a `dui: FAULT ...` line either way, naming the feature (labels, los, orders, artillery,
panel, rail, events, minimap, camera, airport, weapon icons, selection, settings) and whether it was recovered; map its address against `dui.map` of the same
build (attached to each release).

Three faults of one feature within five seconds switch that feature off for the rest of the session (the game's own
panel, right HUD, labels, alert sounds and Space come back where they were replaced) and add a line to `dui.fault` beside the exe. The
next launch of the same build then starts with that feature off and says so in `dui.log`. Delete `dui.fault`
to turn it back on; a new build ignores and removes a stale file. A fault the guards cannot resume (inside the
game's own code, or with no guard around it) is still fatal, but a fault under a guard is recorded the same way.

Pointers into sim objects are tested with `mapped_ptr` and `readable`, which touch the memory under a quiet guard
(`guard_probe`) instead of calling `IsBadReadPtr`; a fault there just answers "not readable", with no log line and no
strike. Chains the sim can free between hops are copied out with `probe_copy` and read from the copy
(`ar_corrected`, the collection vtable in `sim_modules.h`). A call through a corrupt function pointer lands outside both
images; it is contained too when our code made the call (the log line says "calling a bad address").

`sh tests/run-fuzz-orders.sh [iterations [first seed]]` overwrites random words of the order display's mock sim
world with junk (null, all ones, wild addresses, pointers to the wrong object, huge counts) and runs the producer,
the render and the artillery correction chain over it. It fails on an unchecked read, a hang, or a write into sim
memory; `fuzz-orders 1 SEED` replays one run.

`sh tests/run-lint-sim-reads.sh` is a static check for the same rule in new code: a pointer loaded out of sim memory
(a pointer-typed read, `ProxyModule`/`UnitMapFind`/`sim_module`/`module_view`/`uo_object` results) must go through `mapped_ptr`,
`readable` or `probe_copy` before it is dereferenced, and the probed size must cover the offset read. `heap_ptr`
alone does not clear it. A pointer into memory we own, or one the game hands a hook on its own thread, takes a
`/* lint: ok reason */` comment on the line that loads it; `labels.h`, `rail.h`, `panel.h`, `airport.h`, `income.h`,
`weapon_icons.h`, `selection.h` and `settings.h` hold only such UI objects and are out of scope (`UI_OWNED` in the script).

## Build

```sh
./build.sh        # needs clang and lld (LLVM 20 by default; set LLVM=/path/to/llvm/bin to change)
```

Produces `build/dui.dll` (the mod) and `build/version.dll` (the loader), both 32-bit with no CRT.

`sh tests/run-startup.sh` tests image rejection, allocation/protection failures,
cache-flush rollback, complete hook groups, and label-cache collisions and reuse.
It also checks all three points/income formatting calls, signed number boundaries,
the exact shared income (captured through the native division routine, rounding, carry, buffer
matching and stale-copy rejection),
allocation-failure fallback, dependency rejection and patch rollback. The text-ownership
check executes the native copy, reference-count and deleting-destructor paths with mocked
allocation/string storage, retaining the result beyond the caller's lifetime.
It also installs every feature against a mapped copy of the supplied executable
without executing game callbacks. Like the native-boundary regressions, it needs
32-bit libc and an environment that permits 32-bit executables. These checks do
not replace native Windows gameplay and teardown validation.

`sh package.sh` builds `build/dui.zip`, containing `version.dll`, `dui.dll`, the source `dui.ini`,
`INSTALL.txt` and the licences, the text files with Windows line ends. `VERSION=tag` sets the version named in `dui.log`.
The source INI enables the overlay by default; set `[los] enabled=0` to disable it.

`sh tests/run-orders.sh` checks the order display's fingerprints, class vtables (RTTI) and decoded order token
names against the executable, then runs its producer and renderer against mocked sim modules: the planned route
(from the unit, past driven waypoints, to its end rather than the order's click point), the Shift queue, ownership,
target sight, a route that belongs to another order, each order type's look (colours, gradient, hatching, reversed
arrowhead, circles), stop orders, fading and render expiry, bounded
terrain queries with a cached steady state, and water without terrain. Engine design and addresses are in
[the order display notes](../re/order-display-notes.md).

`sh tests/run-artillery.sh` checks the salvo marker's fingerprints, class vtables, module keys, the ammunition
fields it reads (decoded from the property registration) and its globals against the executable. It then tests
the ring layout: aiming, rounds in the air, progress bands, cancelling and removal. Addresses are in
[the shell flight notes](../re/shell-flight-notes.md).

`sh tests/run-los.sh` runs the current query, producer, mesh and task-lifecycle regression checks.
They cover visibility from all garrison origins (including a blocked nearest origin), per-origin
range/forest costs, intervening buildings, leaving a garrison,
invalid/missing firing positions and their allocation cleanup, hills and cover/forest costs, ground/helicopter optics, minimum range, engine allocation
cleanup, slow movement and stopping, refreshes longer than the render timeout, sparse boundary
refinement and worst-case queue bounds, priority for known visibility boundaries, coarse horizontal/diagonal
transition refinement in both sampling orders, moving-to-stationary sample/edge retention, smooth circular
ring outlines without render-side queries, Alt sessions and rail toggles, obstacles (smoke) appearing and clearing
beside a stationary unit, helicopter ground optics, rejection of non-supply ground units without ground optics,
the supply radius as a WPN ring (LoS for sighted trucks, radius alone for FOBs and supply helicopters, ahead of an armed supplier's weapon rings), plane weapon rings,
selection/plane clears, all detection tiers, live cover/noise,
clipped white wash/grid, independent white contours, every cell classification including saddle cases,
queried transition heights and edge deduplication/saturation, missing transition terrain,
coincident-circle terrain reuse, profiling counters, guard-band sampling and disk clipping,
category captions/colours, 432km/h climbing flight at 16/50ms callback intervals,
per-viewer identification and denial during exchange contention, query budgets, missing terrain, live sight
radius and tactical conversion, progressive enumeration for every supported grid size, full-density
visibility against a separate oracle, conservative mesh reduction, both index formats and allocation
bounds, contention/staleness, and render-task ownership. It writes `build/los-contours.ppm`, an
orthographic rasterization of submitted mesh buffers for visible/hidden/visible terrain islands.
This image checks geometry, not the game's shader, camera or depth behavior.
The Linux harness uses a below-4GB stack for
the game's 32-bit pointer fields. Mocks do not establish native Windows ABI or game safety.

## Install (Windows)

1. Close the game. If an earlier version of the mod (`wgmod`) is installed, delete `wgmod.ini` from the game folder,
   copying any settings you changed into `dui.ini`. `wgmod.log` and `wgmod.fault` can be deleted too.
2. Copy `build/version.dll`, `build/dui.dll` and `dui.ini` next to `WarGame3.exe` in the Windows game folder. To update,
   replace only the two DLLs; `dui.ini` holds the player's settings.
3. Launch normally. A log appears in `dui_logs` next to the exe. No launch options are required.

Alternatively, extract `dui.zip` (from a release, or `build/`) and copy the two DLLs and `dui.ini` beside `WarGame3.exe`; its INI enables
the overlay. Select one ground unit/helicopter and hold left Alt. No Fire Pos. command or special launch option is needed.
To uninstall, remove `version.dll`, `dui.dll` and `dui.ini`.

While `wgmod.ini` is still in the game folder, the new `version.dll` shows an error at startup and closes the game,
so settings left from the earlier version are not silently ignored.

## Install (Steam + Proton)

1. Remove any earlier version as in step 1 above. Copy `build/version.dll`, `build/dui.dll` and `dui.ini` next to
   `WarGame3.exe` in the Steam install.
2. Steam → Wargame: Red Dragon → Properties → Launch Options: `WINEDLLOVERRIDES="version=n,b" %command%`
3. Start the game. A log appears in `dui_logs` next to the exe and records what was hooked.

To uninstall, delete `version.dll` and `dui.dll` (and remove the launch option).

## How it works

### Source map

`dui.dll` is one freestanding translation unit. `src/core/wgmod.c` includes private implementation headers
in dependency order; it reads the configuration, then installs the modules of `src/modules/list.h` one by one, each
in a patch transaction of its own. `src/loader` is the separate `version.dll`, `src/core` what starts the mod, `src/lib`
what modules share, and `src/modules/<name>` one feature each. A service is a module that only hooks the game for others:
it is installed when a module that is switched on needs or uses it.

A module is described in its `module.h` (`wg_module` in `src/lib/module.h`): its settings and their rows on the options page,
its switch, the tables of game code it was written against, its installer, and the services it needs (without one it stays
off) or uses (it does less without). The core does the rest: it leaves out what is switched off, checks the tables, undoes a
transaction that fails and logs the outcome, so an installer only places hooks and registers handlers. A module includes all
it uses, first `lib/base.h` and its own `config.h`; `tests/check-standalone.py` compiles each as the only one in the mod.

Includes name the path from `src`, or just the file within one folder:

| File | Responsibility |
| --- | --- |
| `runtime.h` | Windows imports, minimal CRT functions and logging |
| `module.h` | What a module is (settings, options rows, installer, switch, needs, uses) and the row macros |
| `version.h` | The library's version, and whether a module made for some version works with it |
| `modules/list.h` / `modules/modules.h` | Every module in install order; their code and the table the core walks |
| `modules/<name>/config.h` / `module.h` | One module's variables, INI defaults and options rows; its description |
| `config.h` | Finds the DLL's folder and `dui.ini`, reads `[colors]` and hands the file to each module |
| `loader.c` | The `version.dll` loader: old-install check, loads `dui.dll` (a separate translation unit) |
| `version_proxy.h` | Forwarded system `version.dll` exports, used by the loader |
| `patch.h` | Image validation, shared fingerprint checks, atomic patch transactions and the hook registry: several features may hook one function or vtable slot |
| `game_api.h` | Shared game calling conventions, UI lookup and drawing primitives |
| `util.h` / `text.h` | Small helpers with no game or Windows calls; the bounded text builder for log lines and captions |
| `record_table.h` | Values the sim thread copies out for the UI, found by object or by bridge buffer |
| `pointer_map.h` | Pointer-to-pointer map for one thread |
| `keys.h` | Which keys are down, from the game's own key table |
| `sim_modules.h` | Checked lookup of a unit's sim modules by unit id |
| `handlers.h` | Lists of the modules' handlers for a shared hook, each behind its module's guard |
| `hud_root.h` | Service: draw and input of the in-game HUD's root widget, for the panel, the rail and LoS |
| `battlefield.h` | Service: a turn on the simulation's thread and one on the render thread, for LoS, the ground marks and the selection |
| `camera_follow.h` | Service: the camera and the minimap's rotation for `view.h`, each frame |
| `draw.h` / `panel_font.h` / `panel_gdifont.h` / `panel_textures.h` | Rectangles, text and textures on the HUD, sent to the game as one batch |
| `widgets.h` | The mod's own buttons, bars, hover and click tests, in the game's palette (`game_palette.h`) |
| `world.h` | Reading the battlefield: terrain height, map edges, units per metre |
| `world_draw.h` / `ground_font.h` | Lines, ribbons, meshes and captions on the ground |
| `ground_marks.h` | Service: the frame of strips and captions on the ground that modules fill in turn, as orders and artillery do: room, ground heights, what moves with a unit, drawing |
| `glide.h` / `timing.h` / `game_clock.h` | Even movement between the simulation's steps; the performance counter; the match clock |
| `pointers.h` / `ui_input.h` / `hud_config.h` | Probed reads; the mouse over the HUD; settings that several modules share |
| `fault_guard.h` | Runs a step so that a fault in it switches off its module, not the game |
| `native_widgets.h` | The game's own functions to draw, lay out and place its widgets |
| `unit_tiles.h` | The status tiles and the lock-on tile of labels and the selection panel: pure drawing |
| `players.h` | What the roster knows of the players, for captions on the ground |
| `unit_orders.h` | Reading a unit's order, its queue and its target from the simulation |
| `unit_labels.h` | Service: the engaged turret behind each unit label, for the lock-on tile and the selection panel |
| `unit_panel.h` | Service: the end of the game's selected-unit panel, for click bindings and weapon prediction |
| `damage_tick.h` | Service: the sim-side damage tick, for the panel's suppression and the labels' stun stripes |
| `match.h`, `score.h` | The local player's team; who is winning, by the game's own rule |
| `services.h` | The services' entries in the list of modules |
| `game_text.h` | UI-side unit data by key, localised names, and the check of both |
| `view.h` / `camera.h` | Map rotation, eye and clip matrix as copied values; reading them from the game's camera |
| `panel_damage.h` | Copied suppression values for the redesigned panel and their guarded sim hooks |
| `income.h` | One-decimal purchase-button points/income formatting and native text ownership |
| `airport.h` | Refit countdown state, rendering and installation |
| `weapon_icons.h` | Weapons-off icon prediction and installation |
| `los*.h` | LOS input, native queries and progressive geometry |
| `orders.h` | Visible orders: sim-side order/route/queue capture and the lines they make |
| `incoming.h` | Arrows for bought units that have not arrived: the purchase and its route |
| `artillery.h` / `artillery_ring.h` | Artillery salvo marker: stack orders, guns and rounds; the ring's layout |
| `los_record.h` / `los_build.h` | The LoS mesh kept as layers of finished shapes, joined grid lines; building them from a sweep |
| `los_workers.h` / `los_mesh_job.h` | The mod's worker threads; the LoS mesh they work out and build |
| `los_glide.h` | Even movement of the view between two positions of a moving unit |
| `los_soft.h` / `los_soft_draw.h` | The moving picture: distance to the boundary per lattice point, and drawing it easing from mesh to mesh |
| `panel*.h` | Selected-unit model, simulation snapshots, input, layout and rendering |
| `events.h` / `event_queue.h` / `event_policy.h` | Native event collection, admission filters and bounded copied-data history |
| `panel_glyphs.h` | Characters the panel font lacks (Chinese, Japanese, Korean, Cyrillic...), rendered through GDI from the installed fonts |
| `event_sound.h` / `event_objective.h` | Event cues and per-objective text/sound configuration |
| `rail.h` / `rail_layout.h` | Native rail integration, drawing and hit geometry |
| `selection.h` / `selection_layout.h` | Selection panel: native integration, clicks and Tab; its drawing and hit geometry |
| `selection_track.h` / `selection_sim.h` | The whole selection against the picked part (pure); unit orders and helicopter heights and turrets, published by the sim |
| `minimap.h` / `minimap_layout.h` | Native minimap compass hook, rotation and inset letter geometry |
| `labels.h` | Unit-label hooks and status rendering |
| `colors.h` | `[colors]`: what is drawn on the ground in which colour, and the cells the COLORS tab offers |
| `zone_names.h` | Objective names from a chosen camp's list |
| `settings.h` / `settings_layout.h` | The mod's page in the options menu: native integration and saving; collecting the modules' rows, drawing and hit geometry |

[ADDONS.md](ADDONS.md) shows how to make a module, and lists what of the library a module may rely on. Those names carry the
library's version: `tests/check-library.py` fails when one changes without a new version.

`tests/modules.txt` lists every name one module uses of another, and `tests/check-modules.py` fails when the code and the list
differ, or when the library uses a module. Shared code belongs in `src/lib`; a module that wants to hear of a hook registers for it.

Names tell where library code lives: `gd_` draws on the ground (`world_draw.h`), `world_` reads the battlefield (`world.h`),
`uo_` unit orders, `ul_` unit labels, `ut_` unit tiles, `pd_` / `pb_` HUD drawing and its batch (`draw.h`), `wd_` our own
widgets, `nw_` the game's.

Run every host suite with `sh tests/run-all.sh`, or use the individual `run-*.sh` scripts below.
The combined runner stops on a failure, including environments that cannot run 32-bit tests.

The minimap compass shares `[panel] font` / `font_face` and rectangle batching, but uses the native HUD scale
independently of `[panel] scale`, panel redraw and rail redraw. `tests/run-rail.sh` also verifies its executable
fingerprints and rotated label geometry and writes `build/minimap-compass.ppm`. Startup tests cover its
independent installation and patch rollback. See [`minimap-notes.md`](../re/minimap-notes.md) for native layouts.

### Airport countdown

The airport module counts each plane's remaining refuel / rearm / repair steps (one per 0.2 s logic tick) and
publishes `floor(max(steps) × 0.2)`, the whole seconds until the plane is ready. The airport panel turns that into
`done = 1 − remaining / first_remaining` and animates a bar with it. The DLL hooks, all on the UI side:

| Address | Function | Change |
|---|---|---|
| `0x120AFC0` | plane icon: start refit bar `(T0, done)` | remember `T0 × (1 − done)` = seconds left for that icon |
| `0x120CF90` | plane icon: draw | while refitting, skip the bar for this call, then draw the number with the game's rectangle drawer (5×7 pixel font) |
| `0x1203B20` | plane icon: deleting destructor (primary vtable `0x1A028C0[0]` and all three this-adjusting thunks) | free that icon's slot, so a new icon at the same address starts without a number |

The number is the game's value as published (3, 2, 1, ready). The panel's own update (`0x11D0288`) marks the plane
ready as soon as the published value reaches 0, so the icon never draws a refitting 0 and the last number is 1;
showing the value + 1 instead (for a rounded-up timer) ended the count on 2.

### Label redesign (test build)

`[labels] redesign=1` (enabled in the shipped INI) draws the user's label design (`tools/re/label-notes.md`, "Redesign") over
the vanilla plate. Everything comes from the label's own data except the stun timer and the crit names, which come
from two read-only simulation hooks.

Each part has its own switch, read only while `redesign=1`; all are on by default. A part that is off installs none of
its patches or hooks, so vanilla's own element draws:

| Key | Part | Patches and hooks it owns |
|---|---|---|
| `tiles` | status tiles | `TFeedbackIcons` draw |
| `lock_tile` | lock-on tile | `TUnitIcon` and `TAimingIcon` draws, `0xBFDF20`, `0xC017C0` |
| `crit_line` | crit line (with the evacuation reason, and ROUT / STUNROUT when `stun_stripes=0`) | `TMinorCritsList` and `TTextElement` draws, `0xC59AB0` |
| `morale_ring` | morale ring | none (drawn in the shared plate wrapper); when off, the tiles leave the panic square (index 2) to vanilla |
| `stun_stripes` | stun stripes (white), rout stripes (red); STUNNED / ROUT / STUNROUT texts and the merged labels' stun / rout icon hidden | `TCriticalIcon` draw, `0xCA0620`, `0xBFE080`, `0xC01980`; forced off unless `crit_line=1` |

The plate wrapper, label update and destructor are always installed with `redesign=1`.

| Address | Function | Change |
|---|---|---|
| call sites `0x11BE4C8`, `0x11BE7C6` | plate draw `0x11B7170` | after the plate: stripes (white while stunned, width = stun time left; red at full width while routed, ROUT or STUNROUT), the morale ring (state `L+0x9C`: worried green, shaken orange, panicked red; 1 / 2 / 3 px), then the crit line while the full label `[K+0xB8]` is visible: red ROUT / STUNROUT (`L+0xA9` / `L+0xA8`, only without stun stripes) and crit words from `L+0x1A4`, each with its seconds left, orange for SLOW / -STAB / -ID / -FUEL / LEAK / -AMMO / -HANDL and red for the rest; an evacuating plane (`L+0x1B4` 1–4) shows only BINGO / WINCHESTER / CRIT / EVAC in white. Text size as vanilla's: style size 0 (17) × the LabelsSize factor (`0x204DBE0`) × HUD scale |
| vtable `0x19FF4DC[2]` | `TUnitIcon` draw | after the icon: the lock-on tile 4 design px left of the plate (larger and closer on plates below the default size, `ut_tile_slot`) (merged labels, drawn with the compact icon `[K+0xE8]`: centred 4 design px above the plate, where vanilla's merged aiming icon `[K+0xF0]` sits), shown while the aiming icon (`K+0xD4`, textures `+0x74`/`+0x78`) is. Dark tile with a ring filling clockwise while aiming, smoothly over the turret's real aim time (a shot the sim fires up to 0.18 s before it waits for the ring); white with a dark ring and dot when locked. The first shot flashes it (full opacity, halo) for 0.4 s; continued fire blinks 0.4 s flash / 0.4 s dim; between shots, salvo reloads included, 45 % opacity (the reload isn't shown). Only a new target (the turret's target handle) starts over, not the re-aim after each salvo |
| vtable `0x19FF6F4[2]` | `TAimingIcon` draw | nothing (the tile replaces it) |
| vtable `0x19FF5BC[2]` | `TFeedbackIcons` draw | packed tiles right of the plate from its list (`+0xB0`, live count `+0xF0`, refill byte at entry `+5`): shells, missiles, bullets on top; repair, fuel, supply below; black/white = low, yellow = refilling. The loaded-passenger square (index 7), and the panic square (index 2) with `morale_ring=0`, are still drawn by vanilla (list cut to those entries for the call), tiles to their right |
| vtable `0x19FF654[2]` | `TMinorCritsList` draw | nothing (the plate wrapper draws the line, so a routed unit without crits still gets one) |
| vtable `0x19FF6AC[2]` | `TCriticalIcon` draw | with stun stripes: nothing for kind `0xC` (`+0x74`), the merged labels' stun / rout icon above the plate (`[K+0xF4]`, shown by event `0xD`); the minor-crit icon below (kind `0xD`, `[K+0xF8]`) stays vanilla's |
| vtable `0x19FF608[2]` | `TTextElement` draw | the status slot `[K+0xDC]` (kind `0xC` STUNNED / ROUT / STUNROUT, kind `0xE` evacuation): hidden, except STUNNED while stunned, not routed and `stun_stripes=0`. Other kind-`0xC` texts: hidden while stun stripes are on |
| vtable `0x1987B48[5]` / `[0]` | label update / destructor | remember / forget K -> L, and every element mapped to K |
| `0xBFDF20` / `0xC017C0` | one unit's weapons into the label's ammo / aim record / the record into L (sim) | for the turret the label shows (first engaged, `[T+0x1B4]`): its target handle `T+0x120`, state `T+0x84` and aim clock `T+0x2C`/`T+0x28` and the rounds in its weapons' stocks (a drop = a shot), stored under L for the lock-on tile |
| `0xCA0620` | damage module regen + unstun check (sim) | track the sim clock and its rate |
| `0xBFE080` / `0xC01980` | one unit's damage into the label's record / the record into L (sim) | keep the longest stun left among the label's units (start `+0x1CC`, duration as `0xCA070F` works it out) and store it under L |
| `0xC59AB0` | crit module: active crits (sim) | record crit key (`effect+0x20`) -> effect class, which picks the word; Optical failure and Track / transaxial hit are recognised by their Token (`effect+0x18`) and read BLIND / TURRET |

### Instant weapon icons

Clicking a weapon and the weapons-off order both send the same network action (`0xCFFA10`), so the weapons switch
at the same time either way: one lockstep turn later. The click just doesn't wait: the button flips its own state
at once and bumps a pending counter, so the panel's next refresh doesn't overwrite it with the old state. The
order does neither, so its icons wait for the simulation to report back.

| Address | Function | Change |
|---|---|---|
| `0x11CEB15` | weapons-off order: send for one unit (call to `0xCFFA10`) | call a wrapper that sends, then updates that unit's weapon buttons the way a click does |
| `0x11E0040` | selected-unit panel: update | remember the panel (its weapon components are at `+0x124`) |
| vtable `0x1A01210[0]` | selected-unit panel: destructor | forget it (also the panel redraw's click bindings; installed for either feature, and both stay off without it) |

### Panel redraw (in progress)

The new panel follows the "hierarchy revision" mockup (`Unit overview panel – hierarchy revision.html`, drawn at
1.52× the game's size): 750 px wide by default (`[panel] scale=125`, 25% larger than the original redesign),
multiplied by the game's HUD scale. `scale=100` restores the original 600 px width; the setting accepts 75–200 percent
and takes effect after restarting the game. The panel is centred on the game window at the bottom of the game's panel (whose own
rectangle is off centre), flat opaque olive blocks with 3 px gaps and no outer frame. Bottom up: a 150 px identity
block (type name, ×N) and one chip per unit (index in a stack, veterancy tag filled by the XP progress, exact
health, muted green at 95 % and up; health segments coloured by health; a morale bar split into four quarters at the 25%, 50%
and 75% thresholds, coloured by the morale state, with the suppression number, blank at 0; under it, built the same
way, a fuel level bar with the remaining movement time in seconds, over that of a full tank where there is room, amber at 40 % or less (the game's own rule) and a red dashed track
once the tank is empty). A unit below 40 % health is critical: red top edge, warm
background and red index, in its chip and its fire-detail rows. Above that, three weapon blocks: the native weapon
icon to the left of the name, and **real**
rounds left / full load summed over the stack, the count muted at ≥ 90 %, normal at ≥ 40 %, amber at ≥ 15 %, else
red; *REARM* when all is gone, "N EMPTY" in a stack, one unit's salvo reload countdown while its fire detail is down; a
weapon that is off is a grey block with its icon and name dimmed. Icons preserve their proportions and scale
with the HUD; missing textures leave the name's space intact. Native Windows visual validation of the icons
is pending. While a weapon is engaged (`[panel] fire_detail=1`: always) a fire-detail block
sits above it with a row per unit: numerical hit chance, separate aim (cyan, top) and reload (dark green, bottom) bars,
and time to the next shot (the longer of the salvo reload and aim countdowns), else the rounds left in the salvo;
*EMPTY* for a unit out of that ammo. Aim and reload bars and countdowns all use the sim's own start and end
times (turret aim start/end, the weapon's last shot and the stock's next-shot time), so veterancy, morale and other
modifiers are included exactly as in the game's own bars. Between shots within a salvo, shot reload replaces
salvo reload on the same track in the palette's light green. It has no countdown: the number slot keeps showing
the rounds left in the salvo, and the weapon block shows no time for it when fire detail is hidden.
While guiding a non-fire-and-forget missile, the reload track fills white and its number slot reads **GUID**.
While a two-axis turret or hull-mounted weapon is aligning with an otherwise eligible assigned target, it uses
the same white track with **ALGN**. The aim track stays independent. These waits have no countdown; outstanding
guided shots no longer appear to have already reloaded just because the previous stock clock expired.
Pre-aim restrictions show **MOVING** as a small muted label beside the weapon name (only when motion actually
prevents this weapon from firing), keeping the normal card background and ammo count. **DISABLED** and **STUNNED**
tint the weapon card and replace its contents with one prominent word. Each card shows only the
highest-priority reason across its enabled weapons: STUNNED > DISABLED > MOVING. Manual weapon-off keeps its
grey block. These additional statuses use own/allied sim data only, and add no target-specific range warnings.
Alignment is deliberately limited to the turret kinds whose readiness check has been traced; native Windows
validation of these statuses is pending.
The sim clock is run on smoothly between its 0.2 s ticks. Movement autonomy (seconds left / on a full tank)
uses the normal consumption rate, FuelCapacity / FuelMoveDuration, for both numbers. Increased-consumption
and leak crits drain the remaining fuel faster without changing the display's scale or full-tank maximum.
The fuel row turns solid red while either crit is active; raw fuel counts are kept in the debug log.
Supply vehicles
show their supply in the weapons row and, once identified, the game's *AMMO* / *FUEL* / *REPAIR* toggles beside it
(grey when that kind of supply is switched off; clickable on your own only); unarmed units have no weapons row. Every unit shows its veterancy. Health segments are grouped
(2, 5, 10... points each) when one per point wouldn't fit. Command units get a CMD tag before the name; the game's
other name markup (`#reco2` and any other word starting with `#`, wherever it is in the name) is removed. When a unit
of your own stack carries another (UI transport module, key `+0x1A0`: passenger id at `+0x18`), every chip gets a
top line and the passenger's name goes in its carrier's; like the game's panel, enemy cargo isn't
shown. Sections
whose UI module is missing are left out rather than shown as zero (seen for selections with small positive ids, which
look like unit cards rather than units on the map).

The panel shows nothing the game's own panel doesn't (flags from its Update, see `src/modules/panel/panel_model.h`). An
**enemy** (not your own or an ally's, `P+0xE0`) shows each weapon's full load without the rounds left, and in the
fire detail the hit chance with the game's own aim and reload bars (UI turret `+0x8` / `+0xC`), with no salvo and no
countdowns; its morale is the state word alone, without the suppression number, and its bar fills to the state.
Fuel follows the game's fuel text (`0x11DDD40`), which colours an identified unit's fuel at ≤ 40 % and at 0 but gives
the amount only for your own or allied units: an enemy's bar is full, 40 % or empty, amber / red as the game's, and
its autonomy reads `???/max` (the max at the plain burn rate, so a fuel crit doesn't show). Supply reads `???/max` (the game's `T_SLAMMO` gives the max alone), and the veterancy tag has no progress fill (the game
shows only the rank icon, for any unit). An **unidentified** unit (`P+0xDE`) is named with the game's "unknown" text
(`HUD_UNKN`) and shows no weapons, no supply and no fuel (the game gives it no low / empty colour), like vanilla.
Untested in game.

Clicks: weapon and supply cells bind directly to the game's ready weapon components. The in-game root input
hook (`src/lib/hud_root.h`) gives native modal windows first refusal, then handles a press/release on the same cell,
just as the right-side rail does. The cell flips the native button's checked state and invokes the component's
own listener (`0x11DCF00` on `W+0xB0`, with `active = !checked`, as `0x11F5110` does). That listener updates its
pending counter and sends the existing weapon/supply order. Enemy/allied units, blocked orders, stale frames,
selection changes and releases outside the original cell cannot submit an order. Weapon components are matched
by their turret/weapon pairs, so native salvo-stock order can differ from the displayed column order.

Weapon/supply input and hover no longer depend on traversing, showing, moving or hit-testing undrawn native
buttons. Previously a control excluded by that path lost both its click target and its custom hover highlight.
The unit info and passenger buttons still use relocated native input; the rest of the panel consumes clicks so
they do not reach the map. The root hook does not depend on the rail. If it can't be installed (the
game's code doesn't match), the cells are not bound at all and the log says `panel clicks disabled (no HUD root
hook)`: the panel's input then goes to the game's own buttons, as it does without the destructor hook.

Bounded diagnostics are always enabled: `panel clicks v2` identifies this input implementation, `panel controls
bound` reports the number of weapon/supply cells, `receive root input` confirms delivery, and `click dispatched`
confirms invocation of the native listener.
The 32-bit discovery/input regression in `tests/run-panel.sh` exercises the complete binding path, shuffled
columns, hidden/untraversed native parents, both toggle directions, ownership, selection changes, cancelled clicks,
and all three supply controls. It requires host 32-bit libc development libraries (`clang -m32`). Native game
validation of this replacement input path remains pending.

Exact suppression is captured by `src/modules/panel/panel_damage.h` after the damage module recomputes its state
(`0xC95E00`) and publishes its initial data (`0xCA04C0`). A separate table copies suppression points
(rounded up) and effective maximum, keyed by the damage bridge's three snapshot buffers. The UI reads
only these copies, including for unarmed units; enemies retain state-only morale. These hooks install
with the redesigned panel only. The native damage snapshots retain their ordinary 0–3 morale state,
and the stock panel retains its state words. The former `[morale]` section and percentage mode have
been removed; the redesigned HUD displays suppression points.

The data comes from `src/modules/panel/panel_model.h` (addresses and fields in its header comment): the UI modules the game's panel
reads (damage, experience, fuel, supply, weapons), the unit's descriptor modules (name token, health shown at full
health), the game's localisation lookup for the name, and the sim stocks for real ammo, salvo and reload. The sim
values are never read from the UI thread: the weapon publish `0xDAF8F0`, which runs at the end of every weapon manager
Update and at unit init, is hooked to copy each unit's turrets, weapons, stocks and movement/stun state on the sim
thread into a seqlocked table (`src/modules/panel/panel_sim.h`), keyed by the UI bridge's weapon data buffers. The panel finds its
unit's copy by the weapon data it already has. The layout is `src/modules/panel/panel_layout.h`, pure drawing from that model.

The selected-unit panel (`TUIWargame2InGameHUDSelectedCompanyInfoPanel`) is laid out in C++, not NDF, so the redesign
hides it and draws a new one in its place. Its draw, vtable slot 2 at `0x11E3EE0`, runs the panel update `0x11E0040`,
then (if shown, HUD scale > 0 and drawable) fills a background with the game's rectangle drawer and draws every child
widget through `0x10C4B90`. The panel's screen rectangle is at `+0x14`, the HUD scale comes from the style object
(`0x117CDD0` on `+0xC0`, virtual 0), and the rectangle drawer clips to `[ctx+0x34]`.

| Address | Function | Change |
|---|---|---|
| `0x11E3EE0` | selected-unit panel: draw | run the update so the child widgets keep their data, skip the vanilla drawing, draw ours, bind weapon/supply cells, move info/passenger buttons |

Text uses no texture: glyphs are 4-bit coverage bitmaps (8 to 28 px, and 32 to 62 in six steps for 4K screens and large scales), and each horizontal run of equal coverage is
one rectangle. The built-in font is Noto Sans SemiCondensed SemiBold (OFL), baked by `fontgen.py` into
`src/lib/panel_font.h` (and, at 32 to 62 px for the artillery marker's ground captions, `src/lib/ground_font.h`). The hook logs the panel rectangle, scale, clip rectangle and draw time to `dui.log`.

#### Panel font

The game's HUD font is Bombardier (Apostrophic Labs), `assets\fonts\bombard.ttf` in the game's `Data.dat`. Its
licence doesn't allow re-releasing it modified, so the mod doesn't ship it. With `BOMBARD_.ttf` next to `dui.dll`
(`[panel] font`, `font_face`), the first panel draw renders it at every size through GDI (`AddFontResourceExA` with
`FR_PRIVATE`, `GetGlyphOutlineA` with `GGO_GRAY4_BITMAP`; `src/lib/panel_gdifont.h`) and uses it instead; if the file is
missing or GDI picks another face, the built-in font stays and `dui.log` says why. To get the file:

    tools/wgtool/wgtool extract "<game>/Data/WarGame/PC/48574/Data.dat::assets/fonts/bombard.ttf" BOMBARD_.ttf

(or download Bombardier from its author's site).

One FillRect per rectangle measured ~3.4 µs each in game (10.6 ms for a 3159-rectangle test pattern): every call
looks up a layer, a batch manager and a batch, then allocates 4 vertices. The
rectangles are queued and sent as one vertex batch per frame instead, the way FillRect `0x10D7860` builds its own:

| Address | What | Used as |
|---|---|---|
| `[ctx+0x40]->vt[0x28]` | layer for a rectangle | once per frame, for the union of all our rectangles |
| `0x10E2F90` | UI batch manager of `[ctx+0x40]` | once per frame |
| `0x10E3370` | batch for (vertex format `*0x200E298`, material `[drawer+0xC]`) | once per frame |
| batch `vt[0]` / `vt[2]` | allocate vertices + indices / commit | per chunk of up to 1024 quads |
| `0x96DDF0` | context 4×4 transform, when `[ctx+0x30]` is set | applied to every vertex, as FillRect does |

Vertices are 16 bytes (`x, y, z = 1, colour 0xAARRGGBB`); indices are 16- or 32-bit as the batch says. If a lookup
fails, the hook logs it and falls back to one FillRect per rectangle. `tests/run-panel.sh` renders the panel from
sample stacks (one unit, one unit firing, four units firing with two carrying passengers, supply trucks, a
300-point ship, an unarmed command car carrying a squad) at 1× and 1.5× on the host with the built-in font, both ways
(the batched one by rasterising the vertex and index buffers), checks they're identical and writes the images to
`build/panel-*.ppm`.

None of the features change the simulation, so multiplayer sync shouldn't be affected (untested).
Reverse-engineering notes and helper scripts are in `../re/`.

### Line of sight

The implementation and decoded engine addresses are documented in [the LOS notes](../re/los-notes.md).
The entry point is `src/modules/los/los.h`; the cursor hooks and the render task it shares with orders and artillery are in
`src/lib/battlefield.h`. Ground queries, sampling, transition refinement/clipping and mesh submission are kept in separate
headers. The runtime keeps bounded failure logs and setup messages. Optional `profile=1` adds
rate-limited timing summaries, `check=1` a comparison of the mod's own answers with the game's; normal use leaves both off.

The render callback reschedules its task every frame, including while Alt is released. The initial
Alt-only implementation omitted this: its task could run once before Alt was pressed, then stop even
as query frames were published. The lifecycle regression now covers delayed Alt presses, repeated
release/press cycles and cancellation of queued callbacks on proxy destruction.

When the overlay stays invisible, check `dui.log` from the game folder. `los on` confirms only
installation. Runtime diagnostics v1 logs each milestone or waiting reason once per launch: shared cursor
input, feedback callback, Alt detection, cursor observer or single-unit selection, terrain sampling,
frame publication, tactical proxy update, render-task registration/callback and mesh submission. Missing milestones locate the stalled
stage; a waiting line may describe a temporary state, so also check for later successful milestones.

The rail releases the custom-message editor's keyboard focus whenever the field is hidden or
inactive, including while placing a message or using LoS. This addresses a player capture in which
the hidden MSG field retained focus across window switches while ordinary key presses still reached
the game. An open MSG field keeps native typing. The cleanup also clears pending focus requests;
local regression passes, with native Windows/player validation pending.

With LoS enabled the game ignores the menu command Windows sends when Alt (or F10) is released alone,
in a window as it already does in fullscreen; Alt+Space no longer opens the system menu there. Details
are in [the LOS notes](../re/los-notes.md).

### Right-side HUD rail

`[rail] redraw=1` replaces the score/player, flare and speed widgets with the supplied icon-rail
design. It uses the bottom panel's olive palette, rectangle/batch renderer and shared `[panel]`
Bombardier font configuration, falling back to built-in Noto. The rail stays against the right edge
between the minimap and order selector. It follows the same `[panel] scale` as the selected-unit panel (125 by
default: 55 px wide instead of the mockup's 44, times the game's HUD scale) and scales down uniformly if the gap
is smaller than its height (400 HUD pixels at `scale=100`, 500 at the default 125).
The player-count button cycles hidden → roster → event log → hidden; twenty rows fit with either speed-control
visibility. Scores, score targets, gains, names and pings come from the native score widgets after
their regular update. A side's total and bar are in its team colour only while it is winning, by the same
victory margin as the score alerts; otherwise (drawing or losing) they are grey, with no delay. Both are grey until
either side has 25% of the points that end the match, in every mode. The gain numbers keep their colour, and both
sides stay coloured under the campaign's target-score rule. The speed arrows appear only when the base game's skirmish speed capability
and visible native dropdown allow them; the game supplies the available speeds and handles changes.

Markers use arrow, shield, cross and message icons with hover labels. Their actions, including the
custom message editor, use the game's handlers. Every rail button is highlighted under the mouse and names its
action. The editor opens left of MSG while the game is in custom-message mode, is hidden once Enter starts placing
the message, and custom-message mode ends when the message is placed or cancelled. With `[los] enabled=1`, holding
left Alt replaces the marker icons with `SLT`, `OPT`, `WPN` and `FA`. These call the LoS toggles:
stealth/exposure and optics/spotting exclude each other, while weapons and front armor combine.
The first Alt press starts with only `MESH` lit; later presses restore the previous session's toggles.
While Alt is held, `MESH` replaces the roster/log collapse button and independently toggles the
terrain wash, grid and contour.
Releasing Alt hides the overlays and brings the markers back. Entering LoS cancels marker placement
and its editor; the game's marker hotkeys still work while the tool is open (latched). Releasing Alt restores the roster/log button. Match teardown resets the
rail and ends the active LoS session while retaining its saved choices.

Game clock: the top of the rail shows the match clock (`M:SS`, no label). In a timed match it counts down; click it
and it shows the time since the start; click again to go back. Hovering it names the view (TIME REMAINING / TIME ELAPSED). A new match starts on the countdown.
A match without a time limit shows the elapsed time and a click does nothing. If the game exposes no clock the
block is left out and the rail is as before. `[rail] timer=0` turns it off. The reading comes from the match rules
object and is logged once per match (`dui: game clock ...` lines in `dui.log`); details in the rail notes.

Implementation: `src/modules/rail/rail.h` (native integration), `src/modules/rail/rail_layout.h` (drawing and hit geometry).
The native widgets keep updating; only their drawing and old mouse targets are replaced. The main
in-game container draws the rail even when no unit is selected. Executable fingerprints guard all
patches and recovered reader/action layouts; an unsupported executable retains the native HUD.
Details are in [the rail notes](../re/rail-notes.md).

Validation: `sh tests/run-rail.sh` checks the supplied executable, geometry, click cancellation,
collapsed/expanded rosters, LoS combinations, hidden speed controls and constrained heights. It
renders previews to `build/rail-*.ppm` and checks FillRect against both batch index widths with no
dropped rectangles. The bottom-panel and LoS regressions also pass. Native Windows playtesting of
the new rail is still pending, particularly modal input, custom-message focus and live mode changes.

### Selection panel

`[selection] enabled=1` (default) puts three tabs at the bottom left, where the airport panel opens. Not yet tested in
the game.

- **UNITS**: one row per stack of the selection, stacks of a type together: status tile, health segments (of the stack's
  worst unit) and the number of units; left of them the type with its NATO symbol, name and vehicle count. Click a stack
  or a type to give orders to it alone. The rest stays listed, faded; **SELECT ALL** above the panel (or the UNITS tab)
  takes everything back. Shift+click adds or removes a stack or type.
  **Tab** picks the next stack down and wraps at the end, Shift+Tab goes up. Tab keeps the game's meaning with one stack
  or none. Shift-selecting more on the battlefield while a part is picked adds to the list; any other selection there
  replaces it. More than ten stacks make the rows thinner, past twenty the last row says how many are left out.
- **GROUPS**: the control groups 1 to 9 and 0 with their unit types and counts. Click one to select it.
- **AIRPORT**: the game's own airport panel, moved up by the tab bar's height. The game's airport button still works it.
  The game opens it by itself when the airport becomes available; the panel stays on UNITS then.

One status per stack, the first that applies: engaging (the labels' lock-on tile), laying smoke, out of fuel, repairing,
rearming, refuelling, supplying (its load went down in the last three seconds), attack-moving, moving fast, landing,
moving, reversing, hovering, landed; and when idle, low health, fuel or ammunition (below 25 %). Only the player's own units are listed.

The game's own strip of unit labels for a mixed selection, at the bottom centre, is hidden while the panel is up. The
selected-unit panel appears there once a single stack or type is picked. `dui.log` has one `selection panel:` line per
match, with the panel's place or the reason it is off.

The small **3D** button between UNITS and GROUPS shows the game's 3D view of the selected unit: above the tabs, or above
the airport while that is open. It stays on until clicked again, also into the next match, but there is a view only while
the game's selection is exactly one stack (one plane), and never together with the list of units or of groups. It does not
depend on the rail.

Implementation: `src/modules/selection/selection.h`; findings in [the selection notes](../re/selection-notes.md). `sh tests/run-selection.sh`
checks the executable's fingerprints, clicks, Tab order and how the list follows the game's selection, and renders
`build/selection.ppm`.

### Options page

A **DOSTOYEVSKY UI** tab in the top right corner of the game's options pages, inside the laptop's screen, opens the mod's
own page, from the main menu and from the Escape menu in battle. Its sub-tabs stand in a column on the left and hold every
setting except the event sounds, the `[objective:...]` overrides, `[los] sweep`, `profile` and `check`, and `[panel] font_face`, which stay
in `dui.ini`. START has the switches of whole features (`ST_MAIN` rows), and the name of one leads to its sub-tab: PANELS, LABELS,
SIGHT, ORDERS, ARTILLERY or LOG, where that switch stands out. Below them are the sizes and the font. COLORS is about several of them.

A click is written to `dui.ini` right away, whose comments and other settings stay. Sizes, line of sight details, event
thresholds and the like also apply at once. Whole features, the parts of the labels, the font and the objective names are
set up when the game starts: such a row says AFTER RESTART while the file and the running game differ. A greyed row
belongs to a feature that is off; the line at the bottom names it. That line also tells when a feature is on in the file
but was switched off by a failed check or a fault, and when the file can't be written.

The top right corner gives the mod's version and its library's. A module made for another library version stays off: its rows are
greyed, and the line at the bottom says which version it was made for.

The page keeps a readable size (`[panel] menu_scale`, percent of the HUD size) and scrolls by whole rows, with the wheel or
the bar on the right. Numbers have a slider between − and +. A dragged value is applied and saved on release.
A colour has a field of 39 to click and RESET, which is lit while it is not the default; any other goes into `dui.ini` as RRGGBB.

Choosing the built-in font writes an empty `[panel] font`. The way back restores the file name `dui.ini` had when the game
started, or `BOMBARD_.ttf`.

The tab again, or any of the menu's own tabs, goes back to the game's page. The menu's Apply and default buttons do not
affect the mod's settings.

Implementation: `src/modules/settings/settings.h`; findings in [the options menu notes](../re/options-menu-notes.md).
`sh tests/run-settings.sh` checks the executable's fingerprints, the steps and clicks, and that the page stays on screen,
and renders `build/settings.ppm`; the startup test runs the installed hooks over a made-up page.

### Battlefield event log

`[events] enabled=1` (default) adds a chat-like window in the roster's position, opened by pressing
the player-count button twice from its closed state. It requires `[rail] redraw=1`. The window holds
at most **20 rows**, newest first; an incoming distinct row removes the oldest when full. Rows do
not expire and visiting them does not erase them. A `>` marks a row with a saved location: click it
to move the camera there, including after the unit is destroyed. Space visits the most recent
located row in this same queue. Modal windows retain priority over log clicks.

The log covers the 19 baseline categories in the [notification inventory](../re/notification-notes.md):
own-unit surviving physical damage, suppression increases and combat deaths; player beacons;
half-time and quarter-time announcements; secured/lost/enemy-secured objectives; contested objectives and objectives the
enemy lost; captured/lost
FOBs, supply vehicles and supply boats; secured/lost land spawn points (yours and the enemy's) and air and naval corridors, plus two player departures: **Player left** and
**Player surrendered**, taken from the game's own "left the game" and "surrenders" banners (which
still show). They name the player and have no map target; a player who surrenders and then quits gets
both rows. Objective and
corridor locations use the zone's representative XY. Timer rows have no map target. Beacon creation
includes own and unnamed markers when the native placement requests notification; initialization
rebuilds are ignored. Extensions such as ammo/fuel thresholds, enemy contacts and critical effects
are not in this first version.

Objective, spawn-point and corridor rows cover your whole side: a zone an ally captures or loses counts as yours,
and one passing between players of the same side logs nothing.

**Objective contested** is logged when command units of both sides are in a zone, which leaves it
without an owner. It takes the place of **Objective lost** when the zone was yours; its air, naval
and spawn point rows still report their loss. **Objective lost** and **Objective lost by enemy** are
for a zone left without an owner and not contested: its command units left or were destroyed. That
includes a contest that ends with neither side's command unit left in a zone one side held before it.
A contest that ends with one side remaining reports that side's capture as usual. There is no
separate "uncontested" row.

**Match start and end** are off by default; set `[events] match_start=1` and/or `match_end=1`.
**Match started** is the end of deployment, so joining a battle already in progress does not report
it. **Match ended** appears as the game hides the HUD for its end screen, so expect to hear it rather
than read it. **Match won**, **Match lost** and **Match drawn** come with `match_end=1` too, when
the game opens its result screen: your side's result as that screen grades it, so a lead too small to
count is a draw. They are sound keys of their own (`match_won`, `match_lost`, `match_draw`) on top of
`match_ended`; to hear only the result, leave `match_ended=0`.

**Score alerts** (`[events] score_margin=1`, the default) follow the game's own draw rule: a team is
winning once its score is at least 10% above the other's (each counted as at least 1), otherwise the
match would be a draw. The log reports **Your team is winning**, **Your team is no longer winning**,
**Enemy team is winning** and **Enemy team is no longer winning**. A change is reported only after it
has held for two minutes of game time, so a score hovering around the margin stays quiet, and only once
either team has 25% of the points that end the match, in every mode; a lead that has already held for two
minutes by then is reported at that point. A match without a score limit has no such wait. A lead that
flips directly from one team to the other reports only the new winner. Nothing is reported where the
local player's side cannot be identified, or under the campaign's target-score rule.

Damage and suppression use separate **rolling totals per own unit**. Defaults are
`[events] damage_threshold=2` actual physical damage or `suppression_threshold=200` actual suppression
damage within `threshold_window_ms=6000` simulation milliseconds. Only positive applied increases
count; healing/recovery does not add to them, and lethal outcomes produce the death event instead.
At or above a threshold, that category emits once and consumes its accumulated hits. The other
category's total remains independent. Thresholds accept 0–1000000; 0 accepts any positive increase.
The rolling interval accepts 1–60000 ms. Invalid settings fall back to the defaults.

`[events] offscreen_only=1` excludes on-screen units from damage, suppression and destruction alerts
(both log entries and sounds), and from damage/suppression totals.
The filter projects the unit's position through a copied battlefield camera matrix; screen edges
count as on-screen. Hits and deaths with missing positions or unavailable/stale camera snapshots are skipped.
An excluded hit clears the unit's pending totals, so watching a fight cannot bank a later alert.
Set `offscreen_only=0` to admit hits and deaths anywhere. Beacons, objectives and capture/loss events
are unaffected by this filter. The camera snapshot is refreshed on the UI thread; unit event collection
never calls the live camera. Admission storage holds 1024 units and 64 distinct hit timestamps per
unit (same-millisecond hits share a sample); overflow drops the oldest contributions conservatively.

Identical event kind and displayed message within `[events] merge_ms=15000` simulation milliseconds
roll into one `xN` row. It moves to the top, adopts the latest timestamp and keeps only the latest
occurrence's location. Secured/lost/enemy-secured/contested/enemy-lost objective states, captured/lost FOBs and supply
vehicles/boats, and secured/lost spawn points and corridors instead keep only the latest state for the same object
and category within that window. A state change resets `xN` to 1. Copied zone/unit IDs keep different
objects separate even when their names match or a supply unit moves. Objective, spawn-point, air-corridor and
naval-corridor facts remain separate categories. `merge_ms=0` disables both identical merging and
state replacement; accepted range is 0–60000. Each occurrence gets a new revision, so a merged,
replaced or evicted entry invalidates an already-held click. Match teardown, viewer changes and
backwards replay seeks clear the queue and hit totals; time announcements occur once per threshold
between resets.

Departures are silent unless `player_left` or `player_surrendered` is set under `[event_sounds]`.
The shipped INI enables generic alarms for damage, suppression, destruction, FOB loss and corridor
loss, plus original cues for beacons and objective changes (a contest uses the objective lost cue).
Other categories are silent, including an enemy losing an objective, match start/end, spawn points and the score alerts. The spawn point keys are `spawn_point_secured` and
`spawn_point_lost`, plus `spawn_point_secured_by_enemy` and `spawn_point_lost_by_enemy` for the enemy's; their rows follow the objective's row for a zone with a land entry point, under the
same game rule as corridors. The sound keys for the score and match rows
are `match_started`, `match_ended`, `match_won`, `match_lost`, `match_draw`, `team_winning`, `team_winning_lost`,
`enemy_winning` and `enemy_winning_lost`; match start, end and result sounds ignore the cooldown, as beacons do.
Each category in `[event_sounds]` accepts:

| Value | Sound |
|---|---|
| `0` or empty | Silent |
| `1` or `alarm` | Generic `Alerte.wav` alarm (existing `1` settings keep their behavior) |
| `native` | This event's original HUD cue, or the generic alarm if it had none |
| Any event key, such as `objective_secured` | That event's original HUD cue, usable for any category; the same fallback applies |
| A path ending in `.wav` | A custom WAV file |
| Several such paths separated by `\|` | One of those files, picked at random each time the cue plays |

For example:

```ini
[event_sounds]
unit_destroyed=1
objective_secured=native
objective_lost=objective_lost
unit_suppressed=objective_lost
beacon_placed=sounds/beacon.wav
```

To vary a cue, list its recordings on one line with `|` between them:

```ini
[event_sounds]
objective_lost=sounds/lost-a.wav|sounds/lost-b.wav|sounds/lost-c.wav
```

Every entry must be a `.wav` path (`0`, `alarm`, `native` and event keys cannot be part of a list),
and one invalid entry silences the whole setting. The choice is uniform, so the same file can play
twice in a row. Lists work wherever a sound is set, including `_red` and per-objective keys. A
setting can be up to 8191 characters long, and all configured paths together must fit in 256 KiB.

For a red voice line, add `<key>_red` beside a category. PACT players hear it; OTAN players hear
the plain key. Without a `_red` key, the plain key plays for both sides.

```ini
[event_sounds]
unit_destroyed=sounds/unit-destroyed.wav
unit_destroyed_red=sounds/unit-destroyed-red.wav
```

A `_red` value takes the same forms as the plain one; `0` or empty mutes the category for PACT only.
The side is the local player's, read when the cue plays by the lookup that picks ALPHA or ANNA zone
names. A cue that is silent for your side takes no priority or cooldown.

To give individual objectives their own messages and cues, add a section for each zone:

```ini
[objective:ALPHA]
objective_secured_text=Alpha captured
objective_secured_sound=sounds/alpha-captured.wav
objective_lost_text=Alpha uncaptured
objective_lost_sound=sounds/alpha-lost.wav
objective_secured_by_enemy_text=Enemy captured Alpha
objective_secured_by_enemy_sound=sounds/alpha-enemy.wav

[objective:BRAVO]
objective_secured_text=Bravo captured
objective_secured_sound=sounds/bravo-captured.wav
```

Use the zone name shown in the default log message; matching ignores ASCII letter case and
applies to that name on every map. `objective_secured` means your team captured the zone;
`objective_lost` means your team's zone became neutral; `objective_secured_by_enemy` means a
hostile team captured it; `objective_contested` means command units of both sides are in it;
`objective_lost_by_enemy` means a hostile team's zone became neutral. The same section also accepts `air_corridor_secured`, `air_corridor_lost`,
`naval_corridor_secured`, `naval_corridor_lost`, `spawn_point_secured`, `spawn_point_lost`, `spawn_point_secured_by_enemy` and `spawn_point_lost_by_enemy`, each with `_text`, `_sound` and/or `_sound_red`
appended. A zone's `_sound` without `_sound_red` plays for both sides; its `_sound_red` without
`_sound` leaves OTAN on the `[event_sounds]` cue.
Parent-objective, spawn point and corridor entries remain separate, with the existing sound priority.

Text replaces the entire log message, including the zone name; at most 191 bytes (UTF-8).
Missing or empty text keeps the default message. A missing sound inherits `[event_sounds]` for
that category; an explicit empty value or `0` makes that objective/category silent. All other
sound values follow the table above. Custom recordings must be supplied as WAV files; selecting
`native` uses the existing generic cue. Position navigation, zone identity and merging still work
with custom captions, including when two zones have the same caption. Sections load at startup;
restart the game after changing them. Up to 128 event/zone pairs and 127-byte zone names are
supported; a section-name list exceeding 16382 bytes disables objective overrides and logs why.
Overlong captions fall back to default text; invalid sounds are silent and logged.

Built-in choices and `native` use the game's existing audio engine and these original HUD cues:

| Event key | Original cue |
|---|---|
| `unit_damaged`, `unit_destroyed` | `Alerte.wav` |
| `objective_secured` | `Objectif_Securise.wav` |
| `objective_lost`, `objective_secured_by_enemy`, `objective_contested` | `Objectif_NonSecurise.wav` |
| `fob_lost`, `supply_vehicle_lost`, `supply_boat_lost` | `Alerte.wav` |
| `beacon_placed` | `Fumigene.wav` |
| `air_corridor_lost`, `naval_corridor_lost` | `placeholder_perte_aeroport.wav` |

The remaining categories (`unit_suppressed`, both departures, both time announcements, FOB/supply captures,
objectives the enemy lost, secured air/naval corridors and all spawn point events) fall back to `Alerte.wav`. `native` selects a cue only: the event log
continues to own notifications and scheduling, and death/time HQ speech stays suppressed.

Custom files resolve relative to the folder containing `dui.dll`; fully qualified drive paths
and UNC paths also work. Spaces and optional surrounding quotes are supported. Use short PCM WAV
files for compatibility, with each resolved path at most 255 bytes; names in any
language work, whether `dui.ini` is saved as UTF-8 (a letter outside English then takes 2 or 3 bytes) or in the
system's ANSI code page. MP3/OGG files are not supported. Custom files are external assets: copy them beside the DLL or
into a subfolder yourself; the build/package scripts do not collect them. Playback uses Windows
[`PlaySound`](https://learn.microsoft.com/en-us/previous-versions/dd743680(v=vs.85)) asynchronously,
so custom cues use Windows application volume independently of the game's sound-effects setting.
A new custom cue replaces a custom cue still playing. Invalid values or paths that are too long
are silent and reported in `dui.log` at startup. Missing/unplayable files or unavailable stock
descriptors are skipped and reported once per event category, without substituting a system beep;
later occurrences can retry playback. Names and the `.wav` suffix are case-insensitive.

Until deployment ends only beacons sound: other events are still logged, but their cues are dropped, so
the starting objectives are not announced. For the battle's first 10 seconds of game time (or the first 10 after joining
one in progress), objectives secured or lost by either side stay silent too, per-objective overrides included; every
other cue plays, contested objectives among them. A merged row does not replay its cue, except for beacons: every ping sounds, even when it merges
into an earlier row. `[events] sound_cooldown_ms=1500` sets a shared wall-clock interval (0–60000)
for built-in and custom cues other than beacons. Beacon cues ignore the cooldown, do not start it,
and play alongside any other cue in the same frame. They come last: a `.wav` file cuts off the `.wav` before it. Other simultaneous enabled events produce one
cue in this priority order: unit destruction; spawn point lost, spawn point secured by enemy, objective lost, contested, enemy-secured, FOB lost, supply vehicle
lost, supply boat lost, air corridor lost, naval corridor lost; damage then suppression; spawn point
secured, objective secured, FOB captured, supply vehicle captured, supply boat captured, air corridor secured, naval
corridor secured, spawn point lost by enemy, objective lost by enemy; half-time then quarter-time. Silent events do not compete. Unchosen requests and
requests inside the cooldown are discarded without dropping history or leaving a backlog of stale
sounds. If several audible occurrences share a category in one frame, its latest new occurrence
supplies that category's cue, including per-objective overrides. Change INI settings before restarting the game.

When enabled, the log replaces the independent HUD alert sounds, the death/time event-specific HQ
requests, and the separate Space history. Native visual notifications stay: all 17 battlefield text
popup categories, minimap health/suppression warnings, minimap removal trails and the effect at your
own unit's death position. Beacon markers keep their stock look, pulse included. Normal unit
appearance effects, unit icons, objective displays, chat, unit selection/order speech and other state
displays remain. `[events] enabled=0` restores stock notifications and the two-state roster button
after restart; disabling the rail also leaves stock notifications in place.

Implementation: `src/modules/events/event_queue.h` is the allocation-free copied-data queue; `src/modules/events/event_policy.h`
holds the rolling hit totals and screen projection; `src/modules/events/event_sound.h` handles sound configuration,
native cue mappings, priority and Windows WAV playback; `src/modules/events/events.h` collects
native events and replaces legacy outputs; `src/modules/events/event_objective.h` loads immutable per-zone text/sound
overrides; `src/modules/rail/rail_layout.h` draws/hit-tests the window. Engine
pointers never enter queued rows. A short lock serializes producers and UI snapshots, and no camera
or sound engine call runs under that lock. All event-hook sites and recovered layouts are guarded
by executable fingerprints before installation, alongside the rail's existing checks.

Validation: `sh tests/run-events.sh` checks the executable and all INI categories, bounded history,
merging and latest-state replacement, rolling threshold boundaries, copied text/positions, stale
navigation, the 21 producer categories, ownership and on-screen filters, configuration overrides,
objective/corridor relationships, beacon initialization, timer latches, camera/audio calling
conventions against 32-bit stubs, per-event native/named/custom sound configuration, WAV API failures,
per-zone captions/cues and fallback/size limits, sound priority/cooldowns, lifecycle resets and concurrent producers.
The native-boundary test requires 32-bit libc and an environment that permits 32-bit executables.
`sh tests/run-rail.sh` additionally renders empty/full logs at two scales, checks every row's hit
geometry and the three-state button, and compares both batch index formats with FillRect rendering.
These are host regressions: **live Windows validation remains pending**, particularly native event
payloads, camera/audio integration, on-screen exclusion during camera movement/zoom,
replay/observer transitions, minimap suppression, and actual built-in/custom audio playback and volume
on Windows. Event labels
are English. Characters of a player or unit name outside the HUD font (Chinese, Japanese, Korean, Cyrillic...)
are rendered from the installed system fonts (`src/lib/panel_glyphs.h`); `?` stands for one that no font has, and for emoji.
Text you set in the INI is read as UTF-8.
