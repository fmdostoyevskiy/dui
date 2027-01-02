# WARNO LOS backport feasibility

Initial static inspection of the supplied installation on 2026-11-13, followed
by the Wargame replacement described below. No game was launched or installation
files changed. The initial comparison describes the overlay before replacement.

## Conclusion

WARNO is useful as a reference for a Wargame implementation. Its compiled LOS
tool is not a drop-in component: WARNO.exe is PE32+ x86-64; WarGame3.exe and
wgmod are PE32 x86. The tool also depends on WARNO's UI, world/terrain services,
job scheduling and render resources. Copying its NDF settings cannot add those
compiled implementations to Wargame.

The exposed presentation can be recreated. Porting the calculation algorithm
would require further decoding and replacement of engine dependencies. This
inspection does not establish equal performance, numerical equivalence, or a
complete working port.

## Inputs

- Installation: `/mnt/Program Files (x86)/Steam/steamapps/common/WARNO/`
- Root `WARNO.exe`: 53,375,528 bytes, preferred image base `0x140000000`.
- SHA-256: `9e56d93699ce75d8508709f387a67d9edec0945fe851fc32075c69ab07dc4db8`.
- Configuration: `Mods/ModData/base.zip`, entry
  `GameData/UserInterface/Use/InGame/UIInGameLineOfSightResource.ndf`.

Addresses below are preferred-image virtual addresses for this executable,
not offsets to install in Wargame. Disassembler nearest-export labels are
unrelated; the identities below use RTTI, references and function boundaries.

## Confirmed configuration

The NDF defines `TFeedbackLineOfSightDescriptor`, separate
`TFeedbackLineOfSightCircleDescriptor` objects and a
`TFeedbackLineOfSightResource`. Relevant descriptor properties include:

| Property | Supplied value |
| --- | --- |
| `AnimationDuration` | `0.30` |
| `RenderRangeGRU` / `DefaultVisionRangeGRU` | `4240` / `3534` |
| `BorderColor` | `[255, 255, 255, 255]` |
| `BorderThickness` | `2500` |
| `BorderRadiusStartFadeGRU` / `BorderRadiusEndFadeGRU` | `4240` / `4594` |
| `FillColor` | `[255, 0, 0, 170]` |
| `FillRadiusStartFadeGRU` / `FillRadiusEndFadeGRU` | `4240` / `4594` |

Circles have independent radius, colour, thickness and distance-text settings.
Additional overrides, a centre dot and directional rays are configurable.
These are configuration values; their names do not establish their conversion
to Wargame's engine units or the exact visible output of every runtime mode.

The resource connects:

- `World3D = $/M3D/Scene/DefaultWorld`
- `WorldFloorTerrainHeightProxy = $/M3D/Scene/WorldFloorTerrainHeightProxy`
- `RenderLayerName = "Calque_3DLineOfSight"`
- `MaterialGrid = $/M3D/Shader/Material3DLineOfSightGrid`
- Camera, input layer, LOS keyboard mapping and the show-all-weapon-ranges option.

Only this UI resource in the supplied base ZIP references that grid material
and render layer; their definitions were not recovered in this inspection.

## Confirmed executable entry points

MSVC x64 RTTI gives these primary vtables:

| Type | Vtable | Entries |
| --- | --- | --- |
| `TMobileLineOfSight` | `0x14227F5B8` | `0x1403F7C60`, `0x140004260`, `0x1412129F0` |
| `TFeedbackLineOfSight3D` | `0x142280418` | `0x14121CBB0`, `0x14121B4D0`, `0x14121B590` |
| `TFeedbackLineOfSightManager` | `0x142280DD8` | `0x141222330`, `0x14121FED0` |
| `TLineOfSight3DRenderRequester` | `0x142282DF8` | `0x141231560`, `0x141233F00` |
| `TLineOfSightDisplayCommand` | `0x142283378` | includes `0x1412341F0` |

`0x14121B4D0` allocates a 0x300-byte object through constructor `0x141218D90`
and stores it at feedback object +0xB8. The feedback update at `0x14121B590`
checks the completion state in that object's +0x2E8 field.

`0x141218ED0..0x14121912E` references the string `ComputeVision3D`
(`0x1424CF899`) at `0x14121903C`. It constructs a task-like object and attaches
a deferred member callback `0x141219230`.

That callback (`0x141219230..0x141219895`) contains CPU loops over input points,
terrain-service calls and per-point query calls at `0x1409CB090` and
`0x1409CD580`. It stores float classifications including -1, 0.5 and 1, invokes
`0x141219A10`, then passes output to `0x14120E580` before signalling completion.
The full semantics of those helpers and classification values remain undecoded.
The task name is **not evidence of a GPU compute shader**; the observed callback
does CPU work. Its scheduling and terrain batching merit further investigation.

## Comparison with the earlier Wargame overlay

This section records the pre-replacement implementation.

`los_overlay.h` stores a Cartesian sample lattice up to 513 by 513 endpoints.
`los_update.h` and `los_adaptive.h` progressively query the engine with a callback
budget. Moving sweeps intentionally stop refinement at 100 ms once a preview
exists; an expensive initial preview can take longer. This is a source-level
latency constraint, not a runtime measurement.

`los_overlay_draw.h::los_overlay_add_quad` assigns opaque/transparent white at
hidden/visible vertices. Mixed classifications are interpolated over triangles.
The current draw path has detection rings but no explicit visibility contour
stroke. This explains a mechanism for soft grid-dependent boundaries. It does
not establish the cause of every reported visual defect.

Wargame also contains `TVisionCircle3Renderer` (vtable `0x19E1B9C`) and
`VisionCircle3::TRenderQuerySyncExecutor` (vtable `0x19E1B94`). Their names alone
do not establish an existing equivalent LOS implementation; neither was decoded
far enough here to recommend using it.

## Practical implementation direction

1. Decode WARNO's point topology, task scheduling, terrain batch and output
   processing, especially `0x141219A10` / `0x14120E580`. Establish how its border
   is generated before choosing a matching renderer.
2. Profile Wargame's query cost, first-preview latency, copying and mesh
   submission separately. Local mocks cannot establish these timings.
3. Recreate explicit contours and separate fill/border styling using Wargame's
   own terrain and visibility rules. Refine transitions to improve border
   placement; drawing a sharper line alone cannot improve LOS accuracy.
4. Prototype batched/cached terrain work and query scheduling after confirming
   Wargame's service lifetimes and thread restrictions. Preserve interior
   visible islands; a single nearest-blocker distance per direction is not
   sufficient for terrain that becomes visible again farther away.

Presentation work is plausible without a full algorithm port. WARNO-equivalent
real-time performance remains unproven until the calculation path is decoded
and a Wargame prototype is measured in game.

## Additional static decoding during implementation

The same supplied executable was disassembled with `objdump -d -Mintel` at
`0x141219230`, `0x141219A10` and `0x14120E580` (no executable code was run).

- `0x141219340..0x141219419` builds a contiguous XYZ array from the input
  coordinates, prepares a view through `0x1401FCC50`, calls the terrain-service
  virtual method at +0x70, then copies returned Z values with an offset into the
  query array. This establishes an array-oriented terrain phase; it does not
  establish that Wargame offers a compatible batch service or thread contract.
- `0x14120E6DE..0x14120E7BE` iterates two dimensions held at object +0x70/+0x74,
  indexing XYZ points from +0x40 and a parallel classification array. It writes
  16-byte output vertices with bytes derived from comparisons of classification
  values. The material interpretation of those bytes remains unresolved.
- `0x14120E8DC..0x14120E922` connects each row to its successor, wrapping the
  last row to zero, with a fan to an extra vertex. The subsequent inner loop
  emits two triangles per adjacent column pair. This is consistent with angular
  rows and radial columns, rather than Wargame's Cartesian lattice; the precise
  spacing and full input-point generator have not been decoded.
- `0x14120E9C2..0x14120EACF` builds a four-corner classification mask, branches
  through masks `0x383C` / `0xC583`, and uses height comparisons on the remaining
  path to select triangle indices. It provides evidence of classification-aware
  topology, but does not establish an explicit CPU-generated border stroke.
- `0x141219A10` iterates 28-byte records, looks up a descriptor through
  `0x140794CC0`, and forms additional per-descriptor output. It is not established
  to be a generic visibility-contour extractor. Its complete semantics and the
  task scheduler are still unresolved.

The white contour implemented below is therefore a Wargame design choice based
on the exposed presentation and observed limitations, not a claim to have
recovered WARNO's border algorithm.

## Implemented Wargame replacement

The existing Alt tool now uses a clipped white hidden-ground wash/grid and a separate
white contour. Spotting/exposure modes, detection rings, captions, identification
gating, engine fingerprints and render-task ownership remain integrated in the
same runtime path. The old alpha-interpolated white fill is removed.

- `tools/wgmod/src/modules/los/los_contour.h`: bounded shared-edge cache and budgeted
  bisection queries against Wargame's actual terrain/forest rules. Finest-grid
  transitions target a one-tactical-metre bracket, up to eight probes per edge.
  The 16,384-record cap degrades to grid midpoint crossings when full.
- `tools/wgmod/src/modules/los/los_contour_draw.h`: binary clipping of terrain triangles;
  uniform white wash alpha48 and grid alpha160 scaled by `opacity`, independent
  white four-tactical-metre strokes, and support for interior visible/hidden islands. The existing diagonal
  resolves saddle cells. Unknown/missing surfaces never become hidden fill;
  missing transition terrain suppresses affected triangles.
- `los_overlay.h`: projected disk-edge probes close fine boundary cells inside
  the detection cap. Equal detection-circle edges reuse sampled height values
  within one sweep. No engine object or service pointer is cached across callbacks.
- `los_update.h`: grid and transition jobs share the callback time budget and
  512-slot cap. Moving previews retain the existing100ms refinement limit;
  stationary work completes all grid samples and queued transition probes.
- `los_profile.h`: optional `[los] profile=1` measurements, with separate query
  and render counters and at most one log line per thread per second. Captures
  terrain/visibility time and call counts, publication/render copies, mesh
  preparation, batch submission, preview latency and cache saturation.

The wash/grid alpha and stroke thickness are Wargame presentation choices.
WARNO's animation, radial fades, grid material,
point generator, scheduler and per-descriptor output have not been ported. No
new worker thread or unverified terrain-batch API is used.

Validation: the Linux LOS regression suite and 32-bit Windows DLL build pass.
Additional checks cover every cell visibility pattern, saddle topology, clipped
polygon coverage/winding, shared transition queries and queried heights, cache
saturation/reset, missing terrain, circle-height reuse and profile counters.
An orthographic rasterization of the actual submitted mesh verifies a visible
centre, hidden annulus and visible ground beyond it (`build/los-contours.ppm`).
Panel regression output remains identical. Address/undefined-behavior checks
also pass with alignment checking disabled for the existing 32-bit engine layouts
and leak checking disabled for the harness's `makecontext`/`swapcontext` stack.

Native Windows appearance, ABI safety and performance are still unvalidated.
Mock timings are not game measurements. In game, enable `profile=1`, select an
identified ground unit/helicopter, hold each Alt mode, move and stop the unit,
then inspect the query/render timing lines in `wgmod.log`. Query fields accumulate
per sweep; render fields accumulate between reports. Coarse/moving previews and
untracked transitions retain grid-level placement; sub-grid islands can still
be missed. Shader output, depth on steep relief and contour readability across
zoom require in-game observation.

## Moving-target flicker and presentation (follow-up)

Compared with WARNO's structure above, two differences explained the flicker on moving units:

- **Result swap.** WARNO's feedback update (`0x14121B590`) checks the completion state of its
  `ComputeVision3D` result (+0x2E8) before using it, i.e. it shows completed results. Our moving
  sweeps published the 16-cell coarse preview immediately, then the refined result about 100ms
  later, then restarted: the display alternated between two resolutions. `los_update.h` now keeps
  the last finished sweep while moving; only a first sweep with nothing to keep shows its preview.
- **Sample placement.** Both WARNO's polar rows and our former lattice are centred on the unit. Ours
  is now snapped to world multiples of the fine step (`header.grid/step`, one extra cell of extent),
  so successive sweeps query identical ground points and boundaries only move when visibility does.

Presentation: WARNO's `FillColor` is red, but it is drawn through `Material3DLineOfSightGrid`
(definition not recovered), which shows as a white grid. Wargame has no decoded texture path for this
mesh batch, so the grid is geometry: `los_contour_draw.h::los_contour_grid` intersects every convex
hidden polygon with world-aligned lines (`[los] grid_m`) and emits two-metre white strips, over a
faint white wash. WARNO's 0.30s `AnimationDuration` cross-fade and radial edge fades are not ported.
