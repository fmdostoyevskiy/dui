# Ground line-of-sight overlay — WarGame3.exe build 131544

Hold left Alt with no selection or a stack (2+ units) for a cursor observer, or one ground unit/helicopter for a unit observer
(right Alt is not read). The first press enables only the terrain mesh;
later presses restore the previous session's toggles. The rail's SLT/OPT buttons switch to exposure and back while
Alt is held; release saves the toggles and hides the overlays. MESH replaces the roster/log toggle while Alt
is held and independently controls wash/grid/contour. With neither SLT nor OPT on, its radius uses spotting
settings but no detection rings are sampled. Supply units show only their resupply radius.
The current viewing team must have identified the selection (see Identification below).
While LoS is active, a left press away from units switches to the cursor observer without changing
the selection. A unit click (including the same selected unit) or a changed selection restores unit
tracking. The override ends with the LoS session. Clicks the HUD consumes (rail, panel) change nothing.

Left Alt is read from the game's key table, not from Windows: `TUserInputAdapter_Win` (singleton pointer
`20159A0`, stored by its constructor at `7C543F`; the window procedure `7D1B00` passes it to `7CC270`) has its
keyboard object at `+18` with one byte per key at `+1+key`. Its message pump (vtable slot 0, `7CCE90`; key
handler `7CB140`) maps keys by scan code and, after every key message, brings `A4`/`A5` (left/right Alt) in
step with `GetKeyboardState` (`7CB3C0`); focus loss clears every key (`7CB4E0`). So left Alt is the byte at
`adapter+BD`. LoS makes no USER32 call: `GetAsyncKeyState` was polled from the render and cursor threads
until a tester with Chinese/Japanese IMEs lost the keyboard to the IME a few seconds into each match, only
with LoS enabled. With the key table the tester reported it much rarer but not gone (once, after a whole
match; his log shows the new build and one genuine Alt session). The Windows-side reason is still not
established.

Player capture received 2026-11-18 (`wgmod.log` in the repo root): at +128.063s,
before Windows deactivation, `MESSAGE EDITOR focused=1 shown=0 state=4 placing=0`.
After focus returns, W/D/S reach the game with `held=1 mods=none los=off`; repeated
window switches leave the hidden editor focused until +159.094s. This capture
points to the hidden message field consuming input, rather than a held modifier
or LoS latch. The initial trigger is not established. The rail now releases the
inactive editor through the native focus API, including its pending request;
see [rail notes](rail-notes.md). The temporary keyboard trace and window-message
hook were removed after diagnosis. Local regression passes; player validation is pending.

Alt menu command. Releasing Alt alone makes `DefWindowProc` send `WM_SYSCOMMAND`/`SC_KEYMENU`. The window
procedure swallows it (with `SC_SIZE`/`SC_MOVE`, block `7D1CD6`) only when `dl` is set, i.e. in fullscreen
(`[200A41C]+A8` set and `5BA370()->+C` clear; `WM_NCHITTEST` is forced to client under the same flag). A
windowed game (style `CA0000`: caption and system menu, `66A49B`) passes it on and enters menu mode, where
keys go to the system menu. Vanilla has no use for a bare Alt; LoS does, so with LoS installed byte
`7D1DC8[0]` of the `F100..F170` case table goes 0 -> 2 (return 0, as for `SC_SCREENSAVE`). Alt+Space and F10
no longer open the system menu in a window. Whether this is what the tester hit is not known.
Planes (spatial kind>4) are rejected in both modes. The current runtime has one query/render path;
former probes, test geometry, diagnostic detours and Fire Pos. compatibility modes are removed.
Earlier Fire Pos. shading was confirmed accurate and visible on native Windows. Alt-only activation
and movement are implemented and pass local regression checks. The current clipped white wash/grid and
white contour replace that shading; native Windows validation is pending.

## Battle only

The armory (ShowRoom) reported LoS triggering on Alt: it has its own 3D scene and session, and the cursor and
tactical-proxy hooks are not battle-specific. Its session may also build rules objects (not ruled out: `C15FC0` falls
back to the base tactical rules), so `[201D318]+3C` is no safe test. The UI roots are: `TUIWargame2InGameMainContainer`
(vtable `1A024D8`, ctor `11E8A60` from in-game bootstrap `1204E30` -> `11FF240`, dtor body `11EA500`) and
`TUIWargame2ShowRoomMainContainer` (vtable `1A0CD7C`, ctor `12C9600` from armory bootstrap `12CD690` -> `12C9940`).
Both ctors are thiscall with one stack argument (ret 4). `los_battle.h` opens the tool at the first ctor and closes it at
its dtor or at the armory's ctor. A real log shows the battle root is new in each of four matches (the roster reset).

## Threads and ownership

- `BDE0D0` is cursor feedback (`void thiscall(cursor,event,order,position,flag)`, ret16).
  The hook forwards once. Standalone calls produce a budgeted chunk on the same IA thread;
  calls nested in shared input only forward because that input owns the nonblocking worker guard.
- Cursor+70 is active; selected IA list at+3C has data+2C/count+30. One entry uses the unit;
  multiple entries use the cursor observer, so feedback then samples cursor+0C, not its position argument.
  `BE0787..BE079B` passes world XYZ as feedback's third argument.
  Although `BDE104..BDE12B` handles an empty list, the ordinary empty-selection path never reaches it:
  `BE00B9..BE00D4` calls vtable+38 instead of +34 (`BE0130`/`BE0A20`). Hook shared cursor input
  `BDFEF0` (`u32 thiscall(cursor,position,units,targets,flag,feedback)`, ret20) as well. Forward once,
  then produce one chunk for either observer from cursor+0C, the world XYZ copied/clamped by
  `BDFF42..BDFFAE`. Acquire the worker before forwarding so nested feedback does not spend a second
  budget or sample a unit/order position in mouse mode. No cursor pointer is retained. Input dispatch,
  coordinate storage and the feedback caller are fingerprinted and checked against the executable.
  The cursor observer uses reserved value identity `FFFFFFFE`, never passed to module lookups.
  Its eye is terrain XYZ + (0,0,520), ground category 2, range 260000 engine units, optics 60,
  stealth 1, and no garrison/armor. It draws only the mesh disk over the full default ground range:
  no detection, weapon or armor rings, a fixed spotting mode (OPT/SLT/WPN/FA never restart it), no
  extras authorization, and nothing with MESH off.
  Missing/invalid cursor coordinates or missing terrain revoke both render authorizations.
  Unit+20 is its registered ID; +E4 masked by~3 is its spatial module.
- `los_follow.h` keeps the mouse override in the session-local control bit 128. Root HUD input
  (`rail.h`) publishes left presses after native/custom widgets run, including whether UI consumed them.
  Only that intent crosses threads. Shared cursor input refreshes its under-mouse IA list at +78
  (`BE006A..BE0073`), using data+2C/count+30 (`BE0010..BE001C`). The query worker consumes the click:
  a press with a unit under the mouse reattaches, otherwise it detaches. A consumed UI press is dropped
  before it is published, so it neither detaches nor reuses a stale battlefield hover. So is a press that
  places an armed order: `[20266D4]` is TCubeOrderLocalPlayerState (stored at `A7C3F9`), whose +10 is the
  TCubeOrderAction waiting for a target (`A81E9B`); the target press queues TSynchronisationItemSendLaunchOrder
  (`13017B0`), which executes it and clears +10 (`A7F210`). An order seen at the previous root input event still
  counts, in case the launch ran first. Selection count/registered-ID changes clear the override;
  render-side control synchronization drops it when the session closes. No selection or order is changed.
- Windows traces confirmed query and render threads differ. Only copied coordinates, classifications,
  snapshots and metadata cross chunks or threads. No live IA pointer survives its callback.
- Work/published/render frames use nonblocking CAS guards. Exchange copies are aligned words;
  cache building and batch submission happen after releasing the exchange lock. Results expire after2s.
  When the renderer finds the exchange busy (the producer copying a ~4.7MB 512-cell sweep in, about
  ten times a second while moving), it draws its own previous copy instead of skipping the frame;
  skipping made the OPT/SLT rings blink while the unit moved. Observer, mode and age checks still apply.

## Sight and geometry

The original Fire Pos. query is `B3B860`, void cdecl7(shooter,target,float,outRange,outBlocked,entry,snapshot).
Its target must be a registered unit; a bare vec3 or zero-initialized fake is invalid. The current
implementation ports its ground-target control flow while calling its actual geometry/forest helpers.
It creates no target unit and changes no simulation object. The original LOS function is not detoured.

| Address | Role |
|---|---|
| B97A20 | thiscall(outSnapshot,spatial), builds a full0x34-byte snapshot |
| BAF220 | float cdecl(spatial,snapshot,optics), live ground/heli sight limit |
| BB12B0 | float cdecl(spatial,relativeAltitude), helicopter forest interpolation |
| A72D10 | thiscall(unit), terrain unit category, including naval adjustment |
| BAED80 | u8 thiscall([201D31C],fromXYZ,toXYZ,hitXYZ,0), terrain ray |
| A7F590 | thiscall([20266C0],cellIterator,from,to), obstacle cells |
| AEDCB0 | cdecl(scratch,from,to,runs,relief,1,0,2,0,cells), original ground obstacle runs |
| AB06F0 | thiscall([2026174],terrainType), descriptor |
| AAC940 | bool thiscall(descriptor,shooterKind), cost membership |
| AB01E0 | float thiscall(descriptor,shooterKind,targetKind,forestFactor), sight cost. Kinds as A72D10: a flying helicopter (4) or plane (5) and a ground unit (1 or 3), either way round, +0C + (+10 - +0C) x factor; else +0C |
| B9B27E.. | sets a unit descriptor's kind (+FC) from its flags: 1 or 104 -> 3, 2 -> 5, 98/99 -> 4, 42 -> 1. The ground fake has flag 104: 3 |
| AEAE70 / AEBC20 | aggregate lengths by terrain type / destroy temporary map |

Optics lookup follows BB1CB0: descriptor[201E6A0]+B4 selects manager[2026F10+index*4];
manager vt+3C(&data_count,0) provides the registered shooterID.low16 module. BAF220 uses live optics
and current modifiers. Spatial kinds>4 are unsupported. The ground fake has no optics module/category, so BB1CB0
uses the BAF220 branch. Ground sight is clamped to live float[202625C].

Spatial base XYZ is+30, kind+E4, relative terrain altitude+7C; descriptor+4 gives sight offset+34.
Snapshot first XYZ is the base position, +18 sight offset, +24 gfxID, +28 kind, +2C relative altitude.
Shooter sight point = snapshot base + spatial descriptor offset. Ground target sight offset is
(0,0,520), verified in stock `131544/NDF_Win.dat::pc/ndf/patchable/gfx/everything.ndfbin`:
#114260 FakeTargetInGeoDB, position descriptor #114265 RelativeScanningPosition. This constant is in
`los_overlay.h`; data mods changing it require a code change. No runtime calibration/test hook remains.

BAF300 supplies ground-target flags from bytes[20263CD] (relief) and[20263CE] (perform checks).
Helicopters force relief. The ground-only caller reproduces these branches:

1. Zero-length or checks-disabled returns the optics limit.
2. Terrain ray caps the distance at its 3D hit.
3. Walk exact engine obstacle runs. Ignore hard cover containing either endpoint, using the original
   starts-in-cover flag and AEDB90's reverse scan for the last clear run. Middle cover blocks at entry.
4. Aggregate qualifying lengths by terrain type. Apply AB01E0 cost times total length (BAF2F0 is
   multiplication), clamp at minimum, then cap at the nearest hard blocker.
5. Compare the sampled endpoint's squared3D sight distance to squared returned range. Blocked alone
   is not visibility. Fire Pos.'s final minimum clamp and a2-engine-unit endpoint tolerance also apply.

Terrain BAED80 converts XYZ to XZY internally. Raw mesh heights use a vertical ray from Z+1e6 to-1e6.
No spatial setter or quantized simulation-height query is needed by the ground-only branch.

### Garrison origins

Fire Pos. callers B3A793/B3A8E9 first capture a snapshot, then B3A7AA/B3A900 optionally
call B3A080 to replace it with a district firing position. Merely porting B3B860's
starts-in-cover rule misses this: a squad's centre can be in a courtyard/open run with
its own walls in the middle of the ray.

`los_garrison.h` reads the registered LinkToDistrict module via descriptor[201E6A0]+1A4
and the usual manager vt+3C view (B3A148). Link+10 is the district index; -1 means
outside a district (C85A00; the RTTI-identified LinkToDistrict constructor C80627 sets
vtable19B49F0 and initializes +10 to -1). C824B0 cdecl(district,&points,0,0)
enumerates the available firing positions, applying the game's destroyed-position
filter/fallback. Its vector is capacity+0, data+8, count+C, with 20-byte entries
(XYZ, flags, gfxID); B388F0 destroys it, including allocated storage. The sight
offset comes from the link descriptor+18, exactly B3A2ED..B3A358, rather than the
ordinary spatial descriptor+34.

The overlay copies up to256 firing eyes and combines their visibility for each ground
sample: any visible origin makes the sample visible; hidden requires all origins to
fail. It tries the nearest horizontal eye first and stops once a clear view is found.
Terrain rays, obstacle walks, forest costs and the final squared-distance comparison
use each origin independently. This does not depend on which position the squad
currently occupies. The centre still anchors the detection disk/rings. The union is
ground-only and does not need C830D0's registered target. It never creates a target or
edits simulation objects. Empty, oversized or nonfinite garrison lists reject the
overlay instead of silently reverting to the blocked centre. The engine vector is
released on every path after enumeration.

Each union sample completes before the outer producer checks its callback budget.
Consequently a hidden sample can make up to256 sight queries and overrun the nominal
budget. There is no per-sample ray cap or timeout that could misclassify an untested
origin as hidden. Lattice and contour probes, including stationary obstacle watches,
all use the same union classifier. Clear samples exit as soon as any origin succeeds.

The producer freezes these copied values per sweep, and compares the live list each
callback. Entering/leaving a district or changing its available positions starts a
fast adaptive refresh, even without centre movement. No district pointer crosses
callbacks or reaches rendering. Fingerprints cover B3A080, C824B0, B388F0 and the
LinkToDistrict layout evidence. Mock regression tests pass; native Windows appearance,
ABI and performance validation remain pending.

Temporary engine layouts, matching B3B860 initialization and cleanup:

- Cell iterator0x94: inline+4, allocation flag+84,data+8C,count+90. External storage freed through
  52B2D0()->52B230(data).
- Run vector0x90: inline+0, allocation flag+80,data+88,count+8C.
- Scratch0x300: vectors at0/90/E0/170 with capacity offsets80/40/80/180 respectively.
  These five vectors free external storage with528B40(0,data) only when their allocation flag is set.
- Type totals0x208: count/flags+0,data+4,inline+8; AEBC20 cleans it up.

## Detection modes

`los_detection.h` adds value-only mode/radius metadata to each frame. VK_LMENU(A4)
held opens an Alt session with the saved toggles (spotting initially); the rail's SLT/OPT choose the mode. The renderer also compares the current
mode against the copied frame, suppressing obsolete modes before the producer catches up.

- Scanner configuration+30/+34 contains live OpticalStrength/OpticalStrengthAltitude. CAAAD0
  (observer optics vs one target, called from CA68B7) picks by TARGET: B59990 first returns the
  specialized strength optics[48+key*4] for keys 3..8; ground target kinds 2/3 use +30 (or +38 when
  larger and the target passes CE1E80/CE1EC0); kind5 uses B597A0(4); helicopter targets interpolate
  +30 -> +34 by the target's altitude (B9C4B0(target)+7C through BB12B0). So a helicopter OBSERVER
  spotting ground uses plain +30, with no altitude blend. Earlier builds blended by the observer's
  altitude, which was wrong. The tool tracks ground only and never reads +34.
  Ground OpticalStrength is absent on 21 of 99 stock scanner configs: 19 planes/FOBs/fake targets,
  HEMTT_E3 (#113411), and #43749, shared by all 26 supply helicopters (CH-47 family, Mi-26, Mi-6,
  Mi-8T, CH-53, AS.532 VRACHT = Descriptor_Unit_AS532_Cougar_NL, SA 330L, ...). The descriptor
  constructor B5A0E0 zeroes every field, so absent means 0: they cannot spot ground units.
  The FOB config (#47206) is the same. Suppliers now bypass this gate and show their resupply
  radius alone (see below). Other spatial kinds <= 4 with ground optics <= 0 are rejected before
  the extras producer. Planes (kind > 4) keep weapon rings; los_ground_prepare still rejects them.
  The BAF220 limit still caps spotting.
- BA9DF0 publishes visibility module+24 = descriptor+18(UnitStealthBonus) * module+1C(live cover)
  * float[2026264] / module+20(noise/firing modifier). Unit+140 is that module (BB0DCE).
  Read the published value for exposure; do not mutate/recompute the simulation module or reapply cover.
- float[2026264] is GD's MultiplicateurDistancePourBonusDissimulation (B91654; stock .000385).
  Open-ground detection range is optics / (stealth * this scale), in engine units, clamped to sight
  and the existing minimum. Spotting tests stealth {1,1.5,2,2.5,3}; exposure tests optics
  {40,60,80,120,170,220} against the live effective visibility value.
- Calibration: that formula gives 35 tactical metres per optics point (Bad 40 vs Poor stealth =
  1399 m), but in-game spotting is empirically 37.5 (1500/1000/750 m for Bad vs Poor/Medium/Good,
  2250/1500/1125 for Poor optics). Both modes scale by LOS_DETECTION_CALIBRATION = 15/14. The
  source is not located: CAAAD0 returns raw +30 optics, 103B5xx divides optics by the same scale,
  CA6830/B586A0 only queue 36-byte candidate records (optics at +1C); the final comparator that
  consumes them was not found. The metre scale is correct: weapon PorteeMaximale values convert
  to their unit-card figures (169000 = 2275 m, 182000 = 2450 m), so weapon rings are unscaled.
- Reference observers use stock ground sight260000 engine units (3500 tactical metres with .35).
  Exposure needs the optics module (ground optics > 0) but not a usable live sight range.
  These are hypothetical opponents; the rings do not inspect enemies or their terrain/altitude/modifiers.
- Category colours, ARGB: Bad/Poor FFFF5454, Medium FFFFA845, Good/Very Good FF7FFF75,
  Exceptional FF75FFFF (stock UI text palette). Equal/clamped radii occupy the same circle.

### Supply radius

After single-selection and viewing-team identification checks, `los_update` recognizes suppliers
through the sim module table: A80408 registers `ModernWarfareSupplyControllerName` at
`[201E6A0]+1B0`; BE6496..BE64C8 obtains its value view through vtable+3C. Instances have vtable
19B9F60 (`TModuleModernWarfareSupplyInstance`). CF33C4..CF340B resolves descriptor+24
(`SupplyRange`, registered at CE4F34) to instance+24, falling back to
descriptor+28 (`SupplyDescriptor`)->+2C (`DefaultSupplyRange`) for nonpositive overrides.
The overlay reads the resolved instance+24 directly in world units; it never guesses a fixed radius
or applies the tactical-metres scale to that value again. New executable fingerprints guard these
layouts and the supply instance vtable.

Suppliers use the existing bounded extras producer and mesh renderer for one white circle with
60 terrain-following segments. They skip detection preparation, hidden-ground sampling, weapon
rings and front armor, even with every rail toggle on; holding Alt with every toggle off still
shows the circle. No ground optics are required, covering trucks, helicopters, ships and FOBs.
Nonfinite/nonpositive radii yield no geometry. Empty stock and disabled supply do not change its
geometric reach. Alt release, identification loss, a stack selection and stale-frame timeouts
hide it through the existing authorization/render gates. Regression coverage exercises these
paths and return to ordinary LoS; native Windows appearance/ABI validation remains pending.

The displayed disk ends at the largest active detection radius: Poor stealth for spotting and
Exceptional reference optics for exposure. Ring thickness is clipped at this cap too. Preserve the
separate frozen BAF220/reference sight range for geometric forest-cost queries; replacing that budget
with the smaller detection radius would subtract forest costs from the wrong starting distance.

The hidden-ground wash/grid and white contour remain the geometric terrain/forest overlay from the selected sight point. Rings are
open-path detection limits, not terrain-clipped detection contours. Left-Alt reference targets have no
cover; exposure includes the selected target's actual cover/noise. While stationary, ring changes over
one tactical metre restart sampling without retaining old detail, even when the outer radius is fixed.
While moving, small detection/range changes are adopted on the next sweep to avoid starvation during
climbs. A mode/selection/scale change still invalidates old geometry immediately. Ring and label probes
share the query budget and 512-slot callback cap; refinement offsets include both.

## Identification

`los_selection.h` runs before any snapshot, optics, stealth or terrain query. The current viewing
player is `[201D31C]+64` (70AC20, used by BD5A40); player+5C is the observing team. Never substitute
the selected unit's team. Visibility module is unit+140 masked by~3. BA6C60 resolves shared allied
spotting into byte `visibility+28+16*team`: 0 hidden, 1 visible/unidentified, 2 identified, 3 unresolved.
BA9AE0 copies this state to UI visibility+18+3*team (except unresolved); 11E0339 requires state 2
before showing the actual selected-unit name. Require exactly 2 and team<25. Missing world/player/
visibility data denies activation. Own/allied units receive identified state through the same engine path.
All new reader sites are fingerprinted.

A separate aligned volatile authorized unit ID is invalidated before checking each selection and on
clear. The renderer requires its copied shooter ID to match. This suppresses a previously published
mesh even when an unidentified selection's clear loses the exchange try-lock. No IA pointer or
identification query crosses into the render thread.

## Distance and sampling

26 engine units =1 RTS metre, not1 tactical metre. Cursor BDE937 divides by26; proxy BD7607 also
multiplies by live float[1DA3F48], stock .35. B91FC2 copies this setting from GD descriptor+244;
property name is MultiplicateurMetreRTSVersDistanceFeedbackTactique. Thus tactical metres = native/26
* multiplier. This omission caused the original3000m ring to display1050m. Read the multiplier live.

Stationary sampling uses the configured even16..512-cell world-aligned Cartesian grid over the detection disk,
initially at most32 cells, then progressively halves spacing until every fine endpoint is sampled.
Multiple distances preserve hidden-near/visible-far islands. Stationary detection rings sample360 angles;
moving rings sample60, with two terrain vertices per angle. Both draw360 circular pieces; moving
intermediate XY is normalized back onto the ring, with Z interpolated between sampled heights.
Missing endpoints suppress the whole affected sector. The query worker caches unit directions
once, normalizing them to keep float recurrence drift inside the sight cap. Ring width is4 tactical
metres, clipped at the outer limit. Each label adds four terrain probes. Default512 gives13.67m
spacing at3500m sight. Query chunks target3000us and at most512 slots; a single game call can exceed
the budget.

Lattice points outside the disk are sampled when a patch that touches the disk can use them as
a corner: within radius + level*step*sqrt(2), where level is the largest power-of-two patch with a
corner there (capped at the frame's coarsest stride). They keep their real XY and terrain height;
their visibility (and that of boundary probes past the rim) is taken on the circle in the same
direction, because beyond the sight radius the engine reports all ground hidden. Points farther out
are state 4 and never block merging or force splits. The renderer clips every hidden polygon, grid
line and contour to the circle, following the arc in about one-degree pieces. Before this, only
fine points were projected onto the radius, so coarse moving patches at the rim, whose outer
corners were absent, were dropped and the rim showed as coarse steps.
Coincident/clamped detection-ring edges reuse earlier height results within the same frozen sweep,
including misses. This cache contains values only and is cleared on every new sweep; no assumption
about terrain-service lifetimes across world updates is required.

Accumulated motion>.1 tactical metre marks moving. Moving sweeps use the largest power-of-two grid
no greater than configured, beginning with a16-cell lattice. Sample five midpoints per
patch; patches with both visible and hidden corners get a priority FIFO before uniform/curved
terrain patches. The two FIFO lifetime totals share the original fixed queue, growing from opposite
ends. Subdivide when the nine probes disagree on visibility/surface state or hidden terrain differs
from the parent triangles by>13 engine units. Uniform regions stop early. Narrow features between
probes may be missed. A packed producer-only queue holds at most512*512/3+1 non-leaf patches.
Every midpoint job, including deduplication, counts against the512-slot callback limit.

`los_contour.h` tracks differing visible/hidden endpoints on horizontal, vertical and
mesh-diagonal edges at every rendered power-of-two lattice level as those samples arrive.
A fixed16,384-record cache plus a half-full open-addressed
hash deduplicates shared edges. Each record stores canonical endpoint indices and a queried crossing
fraction/height. Bisection brackets and probe counters stay producer-only. After the initial lattice,
half of available sampling slots refine these transitions; after grid sampling, remaining slots finish them. Each job
makes at most one height and one visibility query. Stop at a one-tactical-metre bracket or eight
probes. The crossing is the last actually queried point, with actual terrain height. Missing terrain
invalidates the edge and suppresses affected triangles. Cache saturation is recorded and leaves
untracked crossings at grid midpoints. Pending coarse edges use midpoint crossings until queried. Bisection
finds one transition per bracket; narrow alternating features between probes remain unresolved.

The completed stationary mesh still samples every lattice endpoint; it does not collapse each
direction to a nearest blocker. Moving time limits also apply to transition jobs and may leave
partly refined contours. All copied records/hashes are frame-owned values. Starting a sweep clears
the cache, so boundaries from another position, selection or mode cannot be reused accidentally.

While moving, keep the last finished sweep published until the next completes; only a first sweep
(nothing finished to keep) publishes its preview immediately, bypassing the normal100ms throttle.
The lattice centre is snapped to world multiples of the fine step (`step = 2*radius/(cells-2)`, extent
radius+step) so sweeps sample identical ground points. Once a preview exists, end refinement at snapshot age>=100ms;
start the next sweep at the latest position on the next callback. Expensive preview sampling can
exceed100ms. Keep the previous mesh while those initial probes run; the next finished snapshot
replaces it. After400ms without motion sample every fine endpoint. When grid size, snapshot, eye,
garrison, forest interpolation and detection/geometric ranges still match, continue the moving frame
instead of restarting: retain lattice classifications and boundary jobs, expand ring samples backwards
in place from60 to360 angles, and fill only missing points. This incremental dense frame can display
ready children individually, preserving the moving frame's detail while full levels fill. Other changes
start a fresh sweep. Freeze snapshot, eye, forest interpolation and geometric sight range per sweep;
reacquire engine pointers every callback. Mode/selection/scale changes, callback gaps>2s and eye/
range changes>radius/4 restart moving work. Stationary range/position tolerance stays1m.

Keep nearby finished stationary detail during its refresh2s after completion. Renew the timestamp
without rebuilding geometry. Large published-to-live eye shifts>radius/16 or range changes>25m allow
coarse stationary previews. Never translate terrain vertices.

`los_labels_draw.h` uses the panel's14px Noto Sans coverage data with the same untextured mesh path.
A dark ground-aligned patch just inside each ring carries the corresponding category name in the ring
colour. Six distinct angular anchors keep equal-radius captions separate. Four sampled corners define
an interpolated terrain patch; glyphs sit26 engine units above its background. All corners stay inside
their detection radius; absent terrain suppresses that caption. Labels share the existing mesh
allocation bounds and16/32-bit index handling. They scale with world distance and rotate with the map;
in-game readability across zoom and camera angles still needs native validation.

## Mesh and task lifecycle

`los_mesh.h` supplies40-byte vertices: XYZ,ARGB,U,V,extrudeXY,width,dash. Use U13000,V.5 and zero
extrusion/style. U0 or V0 suppresses filled geometry in the game shader. Vertex offset is rawZ+26
engine units (about.35 tactical metres). `los_contour_draw.h` clips each triangle against binary
visible/hidden classifications, producing a three/four-vertex hidden polygon. Its wash uses
ARGB 30FFFFFF and its grid strips (two tactical metres wide, world multiples of `grid_m`, 6 engine
units above the wash, split along the mesh diagonal) A0FFFFFF; both alphas scale by `opacity`.
Clear areas emit no fill. A separate white contour
(FFFFFFFF, four tactical metres wide) runs along the two crossing points,13 engine units above
the fill. Stroke vertices are clipped to the detection disk; their heights interpolate the queried
crossings. Uniform hidden patches still use conservative mesh reduction. Both saddle orientations
use the terrain mesh's existing diagonal, preserving every sampled island in a completed grid.
Fill draws before strokes, then labels. Rings use the stock UI red/orange/green/blue palette;
adaptive ring colour lookup uses its actual60-segment stride.
Mesh allocation is batch vt0(out,verts,indices,0,0), commit vt2(handle); output20 bytes:
vertices,indices,shortIndices,baseVertex,handle. Quad winding0,3,1/0,2,3. Submit64 quads per allocation;
handle both16/32-bit indices and validate the16-bit base. Commit failed allocations without writes.
Corners may be shared: the vertex and index counts are independent (73E3F0 only checks that both fit its page), so a layer
chunk of64 quads sends one to two corners per quad instead of four. The batch is a TMeshBucket (vtable195FBBC) or its
TExtrudedLineMeshBucketProxy (19D9BE4), not settled which; the latter's commit (F3BD40) calls a function and rewrites the
position for every vertex, so cost would follow the number of corners.

Fresh dense sweeps switch detail levels only when each full level is sampled. Adaptive moving sweeps
and their incremental stationary continuation switch individual patches after all five shared
midpoints are ready. Uniform patch reduction requires every
fine sample to agree, and hidden patch heights to fit parent triangles within13 engine units. Preserve
interior islands, ridges and missing surfaces. Coarse interpolation can still cross steep terrain.
The reported seam/sag is not proven fixed.

The tactical proxy vtable is1A106B0. Hook update130AA30 (6-byte83EC08568BF1) and deleting destructor
1305750 (5-byte558BEC6AFF). Original update runs once first. Proxy+98 ->+10 is the LOS resource;
resource+2C is the mesh batch. Register once per proxy in four bounded ownership slots:

- Allocate48 bytes with1304F50; construct588D00(this).
- Custom vtable {1305390,51BC20,ourRender}; task+40=owning UI proxy.
- Register58D630(task,[2044658],1), matching original task creation at1308302.
- At the start of EVERY render callback call58E490(task,1), matching1308B2E..1308B37.
  Registration schedules one execution;58E490 moves the task into the next frame's queue. This must
  precede the Alt/enable checks or an initial callback with Alt released permanently stops rendering.
- Render borrows the owner's resource/batch only during the callback and consumes copied geometry.
- Before original proxy deletion, clear ownership slot and call1305390(task,1). Its589F90 cleanup
  unregisters and1304F80 frees48 bytes; then original proxy destructor runs with unchanged flags.

No original Fire Pos. renderer hook is needed. Every required query/task entry is fingerprinted before
installation; the guard table is in `src/modules/los/los.h`. The renderer and IA lifetimes follow the game's pattern,
but native Windows Alt-only, movement, and match exit/restart validation is still pending.

## Colours

Taken over from DUI-karolcha-edition (0cb5ebe) on 2026-12-31: the readings, the model and the screenshots are that fork's, not checked
again here. Our two render tasks still draw everything twice a frame, which is the "two layers" below.

Read from the game's shader caches (`pc\shader\v34\*.shc` in `ZZ_Win.dat`; `opengl.shc` unpacks to GLSL source; read 2027-01-01).
The DirectX caches were not disassembled; the same `.cg` files are taken to be behind them.

- `ShaderDescriptorLoS` (`LoS.cg`): blend One/InvSrcAlpha, no depth test. With c, a the vertex colour and style = the vertex's `width`:
  solid (0) gives rgb `c*a*0.5*sat(U/13000)`, alpha `a*a*0.5*sat(U/13000)`; dashed (1) gives rgb `c*dash`, alpha `a*dash`, where
  the dash is full while `fract(2*U/13000-0.5)` is between 0.10 and 0.25. Both are times the stripe across V.
- The colour is not raised to 2.2 first, as other vertex shaders there do.
- Post processing: exposure K = MiddleGray/adapted luminance, Reinhard by luminance with WhiteLuminance, Desaturation, OverlayColor,
  DominantColor by DominantColorProp, Gamma on luminance, Brightness, then 1/2.2. Values by time of day: `TPostProcess` in
  `nonpatchable\system3d\graphics.ndfbin` (`RD_morning_PostProcess`...). K is only on the GPU.
- Check, two layers as drawn then: red at alpha C0 comes out (255,146,116) with `RD_morning`, K 5.7; the screenshot has (252,148,116).
  Violet with `RD_morning_cloud`, K 2.1: (251,204,233) against (252,205,236). K and the time of day were fitted.
- The game's own overlays undo the post processing in `MaterialInterface2D_BlendOverlay_CompensatePostprocess`, with K taken as 1.
- `LOS_LIGHT` 0.3 had the least mean error over the seven RD presets and K 2 to 8 in that model.

## Front armor cone

Static checks of the supplied build131544 installation confirm a90-degree total
front sector, centred on hull facing (45 degrees to either side). Hull rather
than turret facing was also confirmed by the user. The rear sector is90 degrees
as well. These are armor-direction sectors, not weapon traverse limits.

- `131544/NDF_Win.dat::pc/ndf/patchable/gfx/gdconstanteoriginal.ndfbin`,
  instance#1 `TModernWarfareTunableConstante`: `FrontSideAngleInDeg=90`,
  `RearSideAngleInDeg=90`.
- Registration at `CC1807..CC181E` maps the front property to descriptor+B0;
  the rear property maps to+B4 at `CC1823..CC183A`.
- `CBA3C3..CBA429` multiplies each value by0.5 and by radians-per-degree
  (`float[193BFB8]=0.5`, `float[1956EB4]=0.01745329238474369`), calls the
  trigonometric helper531870 and stores its second component into live front
  threshold `float[1DA7C50]` and rear threshold `float[1DA7C54]`. The setting
  therefore describes the full opening, not a90-degree angle on each side.
- `C83FD0..C842B8` transforms the query into the target's local frame, flattens
  and normalizes its direction, then compares the transverse component against
  the positive/negative thresholds at `C84260..C842AC`. The simpler local-vector
  classifier `C84320..C8437C` uses the same thresholds. For the configured90-degree
  opening the boundary is at45 degrees; front/rear boundary comparisons include
  equality. Separate branches handle special/top-hit cases.

`los_extras.h` now implements the terrain-following outline with the live front
threshold. `B51F70..B5201F` converts the hull quaternion at spatial+60 (WXYZ)
through `540AE0..540BDE` into the world-to-hull rotation at+A0/+B0/+C0. Its
shuffle sequence leaves the conversion helper's three rows in the same order.
`B54BE3..B54C03` copies those rows to the armor query's+30/+40/+50. The first
row is the longitudinal world axis: spatial+A0/+A4/+A8, normalized in XY from
+A0 and+A4. Reading+A0 and+B0 instead mixes rows, mirroring heading on level
ground and distorting it on slopes. Host regressions use complete rotation
matrices through a full turn and a pitched hull to catch this. The incoming negative local-X half-space
is front, so the outgoing display points along positive hull X. No turret
module is read. Ground/ship spatial kinds<4 support the cone; higher kinds omit it.

The cone also needs displayed front armor >= 2. Displayed armor is BaseBlindage - 4: M1A2 26 -> 22,
T-80U 24 -> 20, T-55A 11 -> 7, M113A1 5 -> 1, trucks/Humvees 4 -> 0, infantry 2-3. Sim path:
damage module key [201E6A0]+38 (A7F9F6, DamageControllerName), module from the 2026F10 table view
like optics/weapons, TModernWarfareDamageModule vtable 19B5B08. CA0990 walks
[[[[module+4]+18]+6C]+C]+18: descriptor -> CommonDamageDescriptor (+18, C9D857) ->
BlindageProperties (+6C, C9D7D8) -> ArmorDescriptorFront (+C, C9D5D7) -> BaseBlindage (+18, A752A6).
Sides/rear/top follow at blindage +10/+14/+18. All six sites are fingerprinted in install_los.
The outline extends 337.5 tactical metres as a display choice, not a damage rule.
Arc endpoints use sin(half-angle)=live threshold and cos=sqrt(1-sin²).

## Rail controls and weapon envelopes

`los_controls.h` owns one atomic bitset. The rail's SLT/OPT/WPN/FA/MESH buttons call
`los_control_toggle`; `los_controls_state` returns the live session bits.
Stealth selects exposure; optics selects spotting. Enabling either clears the
other atomically; weapons/armor/mesh remain independent. `los_controls_sync` in
`los.h` restores the saved toggles on left-Alt press and saves them on release.
Only MESH is saved before the first session. Supply units bypass these choices
and show only their resupply radius.

Weapon source: `A80670..A80687` registers WeaponManagerControllerName at module
descriptor+208 (`[201E6A0]`); `DA0225..DA025A` resolves that key through2026F10.
Use the table's+3C value view, as for existing optics, indexed by unitID.low16.
Require manager vtable19BF3A8. `DAF925..DAF93C` and the existing panel research
establish manager+20/+24 as turret pointer array/count, turret+20/+24 as weapons
array/count and each weapon as70 bytes. Weapon+14 is the mounted descriptor;
mounted+C is TAmmunition. `C2F81D..C2F895` registers ground max/min+6C/+70,
TBA max/min+74/+78, HA max/min+7C/+80. These are engine-unit ammunition limits.
Weapons the player switched off are skipped: the panel toggle reaches turret `D8FB90` ->
`CE1360`, which sets weapon+0 to 1 (2 while still guiding) and back to 0, and `CE1753` publishes the
panel's enabled byte as weapon+5C = (weapon+0 == 0). Switched-on weapons are still drawn when
crit-disabled (+69), empty or reloading. Only the weapon panel's columns draw: each sim weapon keeps
its panel entry at +34 (`D8A5FA` copies it to the UI turret in weapon order), so +50 is the entry's
+1C interface group, copied at `CE179E` from mounted `SalvoStockIndex_ForInterface` (+18, `CE4FA2`).
As in the panel (`11E1110`), groups below 0 are hidden and the lowest three groups are the columns,
chosen regardless of on/off. One envelope per weapon, in column order: ground
max and min, or for a weapon without a ground range its longer TBA/HA range. Weapons with the
same name and maximum merge, bounded at 8 weapons with an overflow flag. Each weapon
gets a palette gray (Line[1], Text[4], Text[21], Text[8]); minima are dashed. The name is the
weapon's panel entry (+34, `6368C0`) string handle at entry+4 = weapon+38, the handle `D86840`
copies into the UI turret; every ring has a caption with it, sampled after the strips.
They are geometric envelopes, independent of detection caps and shot eligibility.

`los_extras.h` samples a separate, value-only frame (armor first, then weapon
rings). It shares the callback's existing budget, taking at most one third when
a detection mode is active, with128 extra terrain probes maximum per callback.
Those probes also consume slots from the existing512-slot total callback cap.
No forest/visibility queries or snapshot allocation are needed for extras alone.
Moving captures freeze up to100ms after their first points to make progress;
stationary terrain refreshes every2s. `los_extras_draw.h` submits copied strips
through the same owned task/batch/render lock as LOS, suppressing missing
surfaces, stale frames (>250ms without producer publication), control mismatches
and unauthorized selections. Supply units need no ground optics; other ground/helicopter
units without ground optics are rejected before extras. Planes retain weapon rings.
Code fingerprints cover the new decoded fields/helpers. Host regressions cover
controls, hull rotation/live angle, categories/minima, deduplication/bounds,
missing terrain, independent rendering, authorization and query budgets. Native
Windows appearance and ABI validation remain outstanding.

## Cached world

Everything one ground sight line reads, as copied by `los_world_load.h` and repeated by `los_tracer.h` (build 131544).
The mesh on screen comes from it (`[los] sweep=1`, `los_mesh_job.h`); `[los] check=1` compares it with the engine.

**Zone triangles** (forest, towns, hedges, water...). `[2026E74]` is the TTriangleTerrainZoneQueryEngine (vtable 19DEC00):
entries at +1C, their number at +20, 0x6C each: a type mask, then the engine object at +4. F6C020 picks the first entry
whose mask holds every bit asked for, else the last. The walk asks for `[[2026174]+C4+4*2]` (its eighth argument is 2).
The object: box min xy +0 and max xy +8; corner indices (3 u32 per triangle) +18, count +1C; one-bit types +28; corners
(2 floats) +38; a lookup grid of columns +40, rows +44, cell size +48, cells per unit +50, cell pointers +60 (null when
empty), each with its triangle list at +18 and count at +1C. Built once while the map loads (F6ABFE, 256x256 cells);
no later writer was found.

**Terrain.** `[[201D318]+1C]+2C` is the terrain; heights beyond its box (+20, +30) are the edge's (6B2930). Many heights
in one call: 692B50 makes a batch over an array of XYZ, the terrain's virtual +58 writes the Zs, never below the water. A
point without ground or water keeps its 0, as in the walk itself. Terrain does not change in a match. The copy holds all of its triangles (see
"Terrain mesh") with a lookup grid of 4096 units (55 displayed metres): 36 bytes per triangle, about 11 MB on a 2x3 map and
22 MB on the largest. Rays and heights both come from them.

**Smoke.** `[20266C0]`: list at +14, count +18, 0x10 per entry (used, x, y, radius), types at `[+128]`. Not masked. The
game does not look at smoke on a map without zones.

**The walk** (AEDCB0), in its own order:

1. A7F590 -> DEBCD0 (circle crossings 537C50) and F6E810 -> F693D0 (grid columns left to right) -> F6D060 (triangle
   crossings AEF4B0, inside test F6DAF0): the ray's part inside each triangle and circle, seen from above. A ray through a
   corner that meets two edges at one distance drops the triangle.
2. F6F630: where zones overlap the higher rank (F6CA10) counts. Sorted by start with std::sort (F66CD0), so zones that
   begin at one point keep an order of their own past 32 entries; the tracer repeats the same sort.
3. F6B2F0: runs over the whole ray. Gaps above 10 units are open ground (type 1), smaller ones close; a weak sliver
   between two parts of a stronger zone joins it.
4. AF0680, only when the ray is longer than 52000 units (700 displayed metres): runs of a zone are cut into steps of
   52000, and of 5200 in the first and last run.
5. Each run of a zone counts where the ray is below its canopy: a level line at the type's height (+48) over the higher
   ground of the run's two ends. The last run always counts at its far end. AEFFB0 joins equal neighbours.

`tests/check-tracer.py` runs steps 1-5 of the real code in an emulator beside the tracer over made-up maps and compares
the result bit for bit. The terrain ray before them (BAED80) crosses the game's triangles; the tracer crosses its copy of the
same ones. `check=1` measures in game what is left: `from_terrain` against `from_zones` in its log line, and `within_1m` for
points that a target 1 m higher or lower would settle.

**Terrain parts.** `[201D318]+1C` is a TWorld3D and its +2C whichever TWorldFloor was registered with it (6B2490, 6B2550).
In all 46 maps (`mapconstante.ndfbin`) that is a TWorldFloorAlias (vtable 19E1CF4, +90 what it stands for) of a
TWorldFloorUnion (1956AAC: +98 parts, +9C how many, +A8 a byte for each, set when its box is empty; +B4 the part its box
comes from, the ground). The parts are the ground and the objects, a TWorldFloorStreamedMeshKdTree each, and the water, a
TWorldFloorFlat (19E1D70, height at +98). The union's ray (6B4660) takes the nearest hit of its parts and its heights
(6B6700) the highest, so heights stop at the water. The first loader took the pointer for a mesh itself and refused every
map ("unexpected terrain class", log of 2026-12-31).

**The map's border.** The ground ends at the box's sides, often high above the water (Gangjin 2x3: up to 934 displayed
metres), and beyond them a ray down meets only the flat water, which has no end. The overlay used such rays for its heights
and dipped under the edge. `los_ground_height` now moves a point beyond the border to just inside it, which gives the
edge's height as 6B2930 does; the sweep and the cached world do the same. That made the ground beyond the border a flat
hidden plain, so the drawn mesh is now cut at the box's sides (`los_contour_draw.h`).

**In game** (second log of 2026-12-31, Gangjin 2x3, 512 cells, one moving eye, no smoke): 1864966 rays, 99.988% as the
game's; of the 226 others 225 are settled by a target 1 m higher or lower. Heights were off only beyond the border. 314 sweeps:
99.26% of 1.86 million points as the game's, 70 of the 13685 others away from a boundary (the points compared crowd along
boundaries, since a moving mesh is refined there). A sweep took 26 to 88 ms, 49 on average, on the query thread; a ray 1.92 us against the
game's 3.10.

**The mesh from the worker threads, in game** (2026-12-31, same map, six threads, 512 cells): 45 logged meshes took 13 to 42 ms
from start to finish, 21 on average; 99.93% of 1.09 million points of the mesh on screen as the game answers, 12 of the
others away from a boundary. Drawing it took 0.54 s per second: 0.13 building the shapes on the render thread, about 13 ms
at a time, and 0.40 sending them, 1.5 ms per frame. Both were addressed afterwards (layers built by the workers,
shared corners: half as many sent on that map's terrain).

**With the layers from the workers, in game** (2026-12-31, later log, same map, 512 cells, six threads, check=1 and profile=1): 141
logged meshes took 16 to 81 ms, 34 on average, now including the shapes; up to 18087 edges, none overflowed. Over 57675 frames
sending took 0.82 ms per frame (88000 corners in 690 batches on average) and the rest of the draw 0.33 ms. The longest draw of each
logged second was 1.7 ms at the median; 2 of 155 seconds had one of about 11 ms, cause not known (a mode or setting change builds on
the render thread; the log does not tell). 99.917% of 4.24 million points of the mesh as the game answers, 116 of the 3539 others away
from a boundary; while smoke stood, 99.87% of 616000, 32 of 808 away from one. The camera differed from the earlier log's, so the two
are not an exact comparison. Garrisons and other maps are still unmeasured.

**Movement looked janky all the same** (user, after that log): a complete picture replaced the last 7 to 10 times a second, and
another mod's LoS disc (wgrd-provider, read 2026-12-31) looked smoother. That one is far coarser (288 rays by 64 rings) but
worked out every frame around a position that eases after the unit, with soft visibility blended over some 45 ms; its author
notes that a unit's position changes five times a second. So our view glides between positions (`los_glide.h`) and meshes start
every 50 to 100 ms. `LOS motion` (profile=1) in that evening's log: a unit's position changed every 66 ms, 15 times a second, not five.

First try, in game 2026-12-31: each mesh faded into the next. The user saw a strong flicker, still some jaggedness and no gliding. Two
causes, found by drawing simulated drives over Gangjin's real terrain (made-up woods, 64-bit host) and counting brightness reversals:
1. A crossfade moves nothing: the white line stood still, then showed twice, 11 times a second.
2. Answers flipped. A point's spoke passes up to a quarter of a cell beside it, and by another amount after each step of the eye.
   On hilly ground about 390 of 204300 points per mesh were wrong, next to the boundary, a different set each time. Tracing every
   point that has a differing neighbour by itself (`los_mesh_settle`) leaves 6, for about 9 ms more per mesh with six threads (16 to 25).
Then the picture eased per point, a darkness averaged from seen and hidden, with the line traced from it. In game (2026-12-31, 19:18): no
flicker, smoother than ever, but some points visibly flipped, faint patches had no line, and the line was not very smooth. All three come
from averaging yes and no: a lone point makes a faint patch too weak for a line, and the line follows the lattice in steps.
Render cost in that log: 2.55 ms work and 1.13 ms sending per moving frame, 162000 corners (174 frames/s).

Now each point holds its distance to the boundary instead (`los_soft.h`). Crossings between neighbours are traced against only the ridge that
hides the hidden one (`los_mesh_sees_past`; 0.1% of 7249 crossings on hilly ground differ from full rays, 1% on flat), a third of the time. With that and
one spoke per cell instead of two a mesh costs what it did: 81 ms of thread time against 76, 64-bit host. In five simulated drives pixels that turned round
four times or more went from 18, 30, 66, 26, 8 to 2, 8, 6, 8, 0. Drawing takes 6 to 38% longer than before on the host, the most in the widest
view, for 2 to 14% fewer corners. Entering or leaving a wood that stops sight really changes the whole view at once: a line that starts in it
is not blocked by it.

In game (2026-12-31, 20:00): "perfect, this is what I wanted", but for two things, both reproduced in the simulator only
once its camera followed the unit and the unit flew at 200 km/h:
- The grid flickered. Its lines are 2 m wide, mostly less than a pixel, and with hard edges show only where they meet a pixel's middle: with the
  camera on the move lines across the screen were missing 13-65% of the time. Now their edges are as wide as a pixel
  there (`los_line_pixel`) and thinner lines are fainter: none missing, brightness within 2% from frame to frame (was 12-32%).
  Grid and boundary are also drawn 0.1 and 0.2% nearer to the camera (`los_pull`), in case the overlay writes depth, which is not known: 32-bit
  positions are off by more than the 6 units between fill and grid.
- A helicopter's near edge over a forest went in surges. The picture was pulled towards each new mesh, fast at first and then slower, at 61-153% of the unit's speed. Now it
  follows a clock (`los_soft_take`, `los_soft_step`): 95-105%, with uneven mesh times 91-111%.
Drawing takes up to 0.2 ms a frame more on the host, for 15-41% more corners.

In game (2026-12-31, 20:40) a helicopter still hopped over forests, jumped about when it stopped, and did not agree with Fire Pos. The grid was not
mentioned again. Found with the real zones of Gangjin in the simulator (`surfaces\zones.mesh`: SEC2 a box and corners, SEC3 16 bytes per triangle:
corners and SDBMask; A72AF0 makes the type bit of it) and the real numbers of TGameplayTerrain (dense forest: +0C 10, +10 12, height 20 x 215 = 4300):
- **Fire Pos.**: the tool asked AB01E0 for target kind 0, so forest cost a flying helicopter 10 instead of up to 12. The fake's kind is 3 (`LOS_TARGET_KIND`).
  `check=1` could not show it: it compares with the same call.
- **The hops**: a helicopter's range (BAF220) goes from +14 to +18 of its optics, mostly 260000 to 364000, with its height over the ground, 0 to
  LowAltitudeFlyingAltitude (7800) above NearGroundFlyingAltitude. It changes with every step over uneven ground and while it settles after stopping. The lattice's width was
  made from it, and a picture on a lattice of another width was thrown away for the new mesh: nothing glided any more. Now range, radius and forest factor
  travel with the position (`los_glide`), the lattice keeps its width through small changes (`los_mesh_reach`), and when it does change the
  picture is carried over (`los_soft_resample`).
Simulated, over three forests at 200 km/h: edges nearer than 40 cells stood still in over 90% of the frames and then hopped; now they move in every frame.
Stopping with a height that swings out: 6 and 25 frames in which a tenth of them hopped, now none. Drawing takes as long as before.

In game (2026-12-31, evening): "perfect", but the white boundary flickered slightly, as the grid had. Same cause: further off it was a plain ribbon of 4 m with hard
edges, and the finished mesh's was one everywhere. Now both have soft edges a pixel wide, 1.4 m at least (`los_soft_line_end`, `los_line_replay`, shared
with the grid). Simulated, camera along with the unit: the light along the line changed by 4-9% from frame to frame, now 2-4%; up to 9% of it was missing, now none; as bright
on the whole. 0.1-0.2 ms more a frame. Not yet seen in game.

The rings had hard edges still and jumped with each new frame. Since 2026-12-31 they have soft ones too, and lie around the moving picture's centre, or
without MESH around the unit's own way (`los_way_centre`, `glide.h`); new heights and radii come in over some 80 ms. The cursor's dot goes along with the
picture as well. Weapon rings in `tests/los.c`: 90-110% of an even pace. Not yet seen in game.

User, 2026-12-31 (22:25): the LoS "horizon" is jagged, "a bunch of squares". Reproduced in the simulator with a unit that has stopped: the finished mesh still
went by yes and no per lattice point (crossings traced to a metre). A gap narrower than a cell then is a row of little squares, and a boundary that
jumps to and fro from column to column has right-angled steps; the moving picture, from distances, had neither. Now the finished mesh is cut from the
same distances, without its small shallow areas. The points' own answers stay as they were, for `check=1`; tracing the finished mesh's edges
is gone. Given up: lines of sight or shadows narrower than about a cell (some 14 m at 3.5 km range) no longer show at rest. Not yet seen in game.

User, 2026-12-31 (23:00): the horizon is still jagged, less so, and wants a clear white line where the radius ends; and a fast mouse makes tall columns rise
out of and into the ground. So "horizon" was the disk's rim, not the boundary. Both are of the moving picture only, which the free tool shows nearly all the
time; reproduced in the simulator (`mouse.sh`, `rim.sh`):
- **Columns**: the disk on screen is behind the newest mesh's. Ground between the two has no point in the newest mesh, and was drawn at its block's lowest height,
  or at 1e9 where a whole block had none (819000 corners more than 20 m off in 320 frames, from -57400 to 1e9 units). Now the picture has a lattice
  of its own, 64 cells wider on each side at 512, and keeps heights and distances of what was left behind (`los_soft_move`). Between two disks d apart the one on its way sticks out
  by up to d*d/2R, 8 cells at 64, so a mesh has heights in a band of 9 (`los_soft_band`) and the mouse's lattice 4% of spare reach. Further apart it starts anew.
- **False boundary** along the trailing rim: what the newest mesh does not reach counted as open. It stays as it was now, and the band is as the rim next to it.
- **Rim**: it faded over one cell, by lattice point, so in steps of a cell. Now it is cut at the circle (`los_soft_fill_rim`), with a line along it.
- The cursor's dot had the height of the newest mesh's centre, not of where it was shown, and sank into slopes.
Drawing takes 0.1 to 0.2 ms more a frame, under a fast mouse as long as before. Not yet seen in game.

**Terrain mesh.** A TWorldFloorStreamedMeshKdTree (vtable 19E1DE8) has room for two triangle trees, +A8 and +AC, but the
maps' two meshes use only +A8. A ray (F98380) takes the nearer hit of the two; a height batch (F99FD0) takes
the highest triangle of either that faces up. So under a bridge the height is the deck's, while rays pass below it.
The files are `output\occlusioninfo_terrainonly.kdt` and `..._objectsonly.kdt` in the map's package. Pages are loaded and
unpacked on demand (68FB10 vertices and indices, 690E50 planes, 64 bytes per triangle at page+20), always with the
same content. A page: vertices as 15-bit steps of the file's box, each the sum of a delta and an earlier vertex;
indices as nibbles over the last eight used. `terrain_mesh.py` reads them; `terrain_rays.c` traces rays through them.

A tree in memory: +18 the packed data, +2C/+38 its box, +80 and +A0 base and scale (vec4) of the 16-bit corners
(the box's minimum, its size over 32767: 694CB0), +145 IsCompressed, set when the data is in pages. Offsets into the data, by the names the file gives its fields: +D8 triangle index lists, +E4
index buffer, +E8 nodes, and the tables with one offset per page: +EC nodes, +F0 vertices, +F4 indices, +F8 index lists. The
index buffer starts right after the vertex table and the index lists right after the index table, so the number of pages is
`(+E4 - +F0)/4` and `(+D8 - +F4)/4`. A page's indices begin with their number. +158 is the page cache: `690560(page, handle,
0)` loads and pins a page, `68FB10(handle)` unpacks its corners and indices, `68F510` on handle+4 lets it go. The handle is
0x24 bytes, zero but for -1 at +8 (the page): +C the page, +10 corners (5 u16 each, x, y and height the last three), +14
indices, +18 whether they are 16 bits each. The page: +4 number and address of corners, +8 bytes and address of indices,
+28 times pinned. Unpinned pages go when the cache passes 20 MB. The loader takes a few pages per cursor update this way and
then drops them. `tests/check-pages.py` runs these three functions on a real map in an emulator and compares.

Checked on _2x3_Gangjin with a log of 2026-12-30: the tracer finds terrain where the game did on all 24 logged points,
within 0.4 units of its distance. On four maps 1500 random rays each agree with trying every triangle.

The first version kept a height grid of 512 units instead. It differed from the triangles in 0.17-0.53% of the rays (100000
random ones up to 3500 m on each of five maps), 3.5% on Hwaseong, mostly by hiding what lies under objects, at any spacing;
without objects it missed 0.01-0.11% of the hidden ones, at sharp crests. From an eye just behind such a crest it was worse:
4.7% of the points in that log differed, 2.1% being seen only by the game, all in one stretch of 8 seconds and probably
under an object, but none of those was logged in full.
There are 174000-187000 ground triangles on a 2x3 map and 0-634 of objects; a 3500 m line crosses about 90 (at most 640).

**Radial sweep** (`los_sweep.h`). The mesh's points share almost all of a ray's work with their neighbours, so the sweep
walks once along each of 8 x cells directions from the eye. The vertical plane of a direction cuts every triangle under it
into a straight piece. Ground is solid: a point is hidden when an end of a nearer piece is steeper than its own line (along
a piece the slope from the eye only rises or only falls, so its ends suffice). Of objects, only a piece the line passes
through hides, so what is seen below a bridge stays visible. The runs of zones on the direction are looked up once. Each
lattice point
belongs to exactly one direction, at most a quarter of a cell away at the rim, and is settled with its own distance and
height: steps 4 and 5 above, the hard-cover rule and the range cost. In the first 700 m runs stay whole, beyond that the first and
the current one are cut finely, which is why the scratch keeps two lists. Directions write different points and need only
their own scratch. `density` makes them closer; at 512 per cell the host test finds the tracer's answers. On real terrain
without zones a mesh of 512 cells takes 30-45 ms on one thread of the development machine (one ray per point: 150-330 ms),
and 0.02-0.07% of its points differ from one ray each, nearly all next to a boundary.

## Verification

`[los] profile=1` enables rate-limited in-game measurements in `los_profile.h`. Query and render
threads own separate counters and each emit at most one line per second. Query fields accumulate
within a sweep: vertical terrain-ray time/calls, visibility-query time/calls (including relief and
forest work), publication copies, first-preview age, maximum sampling chunk time and edge-cache
size/saturation. Render fields accumulate between reports: frame copies, geometry preparation
(including clipping/captions/cache building) and batch allocation/buffer copy/commit time, the number
of frames drawn (chunks), the longest of them (max_chunk_us), and the batches and corners sent. These
are CPU durations, not GPU completion timings. Profiling is off by default and adds timer overhead.

`sh tools/wgmod/build.sh` builds the PE32 DLL without CRT. `sh tools/wgmod/tests/run-los.sh` runs the
current ground-query/producer/mesh/task and detection-mode checks against mocked engine calls. The Linux harness runs on a
MAP_32BIT ucontext stack so engine u32 pointer fields round-trip real stack addresses. ASan warns that
ucontext switching is not fully supported; sanitizer results are limited. Mocks and ABI inspection do
not establish game runtime safety, numerical equivalence or native performance.
