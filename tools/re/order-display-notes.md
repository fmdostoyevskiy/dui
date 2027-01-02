# Visible unit orders: WARNO port feasibility

Static inspection on 2026-12-12 of the supplied WARNO installation and WarGame3.exe build 131544.
No game was launched or installation files changed. Wargame addresses are build 131544 VAs; WARNO
names come from RTTI/NDF only.

## Conclusion

The feature is portable as a **reimplementation**, not as a transplant. WARNO's order display is
compiled x64 code across four engine layers that Wargame does not have (sim module, IA→3D bridge,
drawer, input layer), configured by NDF classes Wargame cannot instantiate. Data mods cannot add it.

What Wargame does have is enough to build it in wgmod:

- every unit's **current** order type and parameters (destination XYZ or target unit id) are readable on
  the sim thread from `TStateEngineModule`;
- wgmod already draws terrain-following, dashed, coloured strips through the game's own line batch
  (LoS extras), and has sim-thread capture, seqlock exchange and ground-height queries.

Both former open points are now resolved statically (second pass, same day): **shift-queued orders**
are a sim-side per-unit queue of group ids (*Queued orders*), and the **road-following route** of the
active move is a 2D waypoint list in the land movement handler (*Active route*). Queued orders after
the current one have no route yet (the pathfinder runs only when an order starts), so they can only
be drawn as straight legs.

## WARNO's design (what "like WARNO" means)

`GameData/UserInterface/Use/InGame/OrderDisplay.ndf` and `OrderDisplayResources.ndf` in `Mods/ModData/base.zip`:

- `TOrderDisplayModuleDescriptor` is attached to every tactical unit (`ModulesStandard.ndf`, 3341 uses in
  `TacticalUnits.ndf`). RTTI: `TOrderDisplayModule`, `TOrderDisplayUpdater`, `TUnitLogicDataOrderDisplayModule`
  (its IA→3D bridge), `TOrderDisplayDrawer`, `TUICommonInGameOrderDisplayManager`.
- `TTacticOrderDisplayResources`: `StartFadeAlphaAfterTimeInSeconds = 1.0`, `AlphaFadeDurationInSeconds = 2.0`,
  `SubSelectionAlphaFadeMultiplier = 0.2`, camera-height fade `FadeHeightTransitionStart/End = 64000/48000`,
  a dedicated input layer (`InputLayer_OrderDisplay`, the hold-to-show-all key) and
  `AlwaysShowOrderButtonAlsoShowsSmartOrders`.
- `TOrderDisplayDrawer`: one `TOrderDisplayDrawInfo` per `EOrderType` (49 types), fallback
  `OrderDisplayNotFound`, `AltitudeMinToDrawDashLine = 100`.
- `TOrderDisplayDrawInfo` fields: `ColorLineStart`/`ColorLineEnd` (alpha 50 → 160 over
  `MaxDistanceBetweenColorsGRU = 500`), `LineThickness = 2000`, `MustDrawArrow`, `ReverseArrow`,
  `MustDrawCircle` + `ColorCircleDestination`/`CircleDestinationRadius`/`Thickness`, `MustDrawCircleStart`
  (load), `Hatched` + `DashLengthInMeters` (hunt), `DisplayWaypoints`, `HideNextOrders` (AI orders),
  and an aerial drop line (`AerialDashLine*`, circle at its base) for aircraft destinations.
- Colours: move/follow/supply light blue, quick move dark blue, reverse very light blue, hunt orange
  (hatched), quick hunt dark orange, attack/shoot red (circle at target, no arrow), smoke white,
  unload/load green, land/altitude light blue with circle.

WARNO also has `TStateEngineModule`, `TStateEngineUnitModule`, `TStateEngineSubUnitModule` and
`TUnitLogicStateEngineModuleData`: its display reads the same kind of state engine Wargame has.

## What stock Wargame draws

Only the transient validation arrow. `TPathDrawingManager` (#115032 in `gfx\everything.ndfbin`) has a single
bank entry, `direct_path_order` → `TDynamicPathDrawerDescriptor` #115039 (grow 0.1 s, wait 0.5 s, fade 0.1 s,
opacity 0.5) → `TGfxDescriptorPath` #115046 `GfxCheminDirectValidationOrdre_PathDescriptor` (width 1250,
arrow 2200×3200, render layer `Calque_Chemins`).

It is created from the embedded Python UI (Python 2 + sip, 119 wrapped classes): binding
`CreateDirectPathOrderPathEffectWithCustomParameters` at `0xA55B20`, sip format `B44P0fff` (bound
`TPathDrawingManager`, from vec3, to vec3, colour, three floats), packs a 0x30-byte block and calls native
`0xB44C40(manager, &"direct_path_order", &params)`. That native call is a possible alternative renderer
(native-looking ribbon + arrow), but its handle lifetime is owned by a Python object; not recommended
over wgmod's own line batch.

`TTunableConstante.AlphaFlecheOrdreAllie = 50` (`gdconstanteoriginal.ndfbin`, property +0x54, registered at
`0xB93657`) and the script bindings `Get_Force_Showing_Orders` / `Can_Affiche_Order` hint at legacy
order-arrow display; no stock persistent display was found.

## Wargame order data

### Order parameters (`IA::Order`)

Slot 0 of each vtable is `Clone`, slot 8 the deleting destructor. Default factories `0xCFA740..0xCFA9F0`,
token dispatch `0xCFADF0` (via `0xB3C420`).

| Class | Vtable | Size | Fields |
|---|---|---|---|
| `TOrderParameters` | `0x19A0570` | 0x4 | base |
| `TOrderWithDestinationParameters` | `0x19A05A0` | 0x10 | +4/+8/+C destination XYZ (∞ = unset) |
| `TOrderWithTargetParameters` | `0x19A05D0` | 0xC | +4 target unit id (-1 unset), +8 = 4 |
| `TOrderWithDestinationOrTargetParameters` | `0x19BAC34` | 0x14 | +4 target id, +8/+C/+10 XYZ |
| `TMoveOrderParameters` | `0x19BAC64` | 0x18 | +4/+8/+C XYZ, +10 byte, +14 int (default 2) |
| `TAttackOrderParameters` | `0x19BABA4` | 0x10 | target params + byte +C |
| `TShootOrderParameters` | `0x19BABD4` | 0x14 | target params + byte +C, word +10 |
| `TOrderLoadParameters` | `0x19BAC04` | 0x1C | +4 XYZ, +10 target id, +14 byte, +18 float (20000) |

### Order tokens

Order types are tokens, fields of the singleton `[0x203AF20]`, read by one-line getters
(`0xB6AE00` → +0x28, `0xB716E0` → +0x30, ...). Factory `0xCFADF0` pairs each getter with its parameter
class (e.g. `0xB6AE00` Attack2, `0xB716E0`/`0xB6A740` shoot, `0xB70040`/`0xB6DCD0`/`0xB6DCB0`/`0xB6F150`
destination, `0xB6F1A0`/`0xB6ADF0`/`0xB72060` destination-or-target, `0xB6F160`/`0xB6F170` load,
`0xB6A700`/`0xB6DCC0` target, `0xB6A710` no parameters). The token names are decoded in *Order token names*.

### Per-unit current order: `TStateEngineModule`

Vtable `0x19A26B4`, 0x50 bytes, constructed at `0xB6C460`. Module key: `[0x201E6A0]+0xC8`
(`0xB6D96A`; kind 5 uses +0x1D8), so `pm_sim_module(unit, 0xC8)` in `panel_status.h` reaches it.

- `+0x0C` IA→3D bridge; `+0x10` current order token; `+0x14` order revision (incremented on every set);
  `+0x18` current `TOrderParameters*` (owned; old one deleted via vtable +0x20); `+0x44` extra value from
  the second setter; `+0x48` from the descriptor.
- `+0x1C..+0x2C` u16 state-id vector (data +0x28, count +0x2C) and `+0x30..+0x40` custom-data pointer vector
  (data +0x3C, count +0x40): the executing state stack, processed at `0xB6A840` (modes 0/1/2), states from the
  descriptor table `[0x203AF28]+0x1C` (0x28-byte entries; +0x18 create custom data, +0x1C enter, +0x24 transition).
- Setters: `0xB71550` thiscall(token*, params) and `0xB71590` thiscall(token*, extra, params). 20 and 17
  call sites. Both also write the token into the bridge's 3D data at +0x18.

The 3D side therefore already knows each unit's current order **type** (`TUnitLogicStateEngineModuleData`,
vtable `0x1A12268`, token at +0x18), but not its destination or target.

`TModernWarfareOrderableModule` (vtable `0x19B6AC8`) is a bare 0x10-byte module. Its IA→3D message
(`TOrderableLogicIATo3DMessage`, built at `0x1359AD0` from `0xCB04E2`) carries only `[[0x201D31C]+0x2A8]`.

### Groups: `TGroupModule`

Vtable `0x199B3F8`, 0xF4 bytes (`0xABC380`); (de)serialized at `0xAB7E20`/`0xAB7F80`. Holds the group's
current order: +0x88 token, +0x8C int, +0x90 `TOrderParameters*`; +0xD0 is a flags block (`0xB3F470`).
Units receive orders via `TIACheckGroupUnitForSetCurrentOrderMessage` and `0xB61310(unitIds, token, params)`,
which clones the parameters into each unit's state engine.

## Queued orders (Shift): `TGroupableUnitModule` queue of groups

Every order the player gives creates a **group** (`TGroupModule`, sim key `[0x201E6A0]+0x88`) that holds
that order (+0x88 token, +0x8C int, +0x90 params). A unit's pending orders are a queue of group ids in
its groupable-unit module.

**Flag path (input → sim).**
- `TUIWargame2GiveDirectOrderMousePolicy` slot 3 (`0x12078C0`) passes `[policy+0x44] & 1`, the queue
  modifier bit, to `0x1209430`.
- That function stores it at +0x30 of a deferred UI→IA item whose callback is `0x1209230`. The minimap
  variant (`0x12066B0`) uses `0x1209260`.
- Both callbacks go to `0xBD77A0`, which calls `0xCFA310(&opts, flag, orderKind)`, which sets byte `opts+4`.
- `0xB361B0` builds the give-order network action (vtable `0x19A01B8`) and copies `opts` to +0xD0
  (`0xABA270`).
- In the sim executor `0xB31830` this becomes `[ebp-0x3E0] = [opts+4]` (`0xB3189D`).

**Branch at `0xB32F48`.**
- Flag clear (replace): `0xABB3B0` and `0xA69C90`, then each unit joins the new group (`0xABACE0`).
- Flag set (queue): `0xB36D10(unitIds, &groupId, 0)`.

**`0xB36D10` per unit.**
- Resolve `TGroupableUnitModule`: key getter `0xABDD80` (`[0x201E6A0]+0x80`), manager
  `[0x2026F10 + bank*0x404 + key*4]`, then vt+0x40 spans indexed by `unitId & 0xFFFF`.
- If the queue is empty: clear it (`0xA8AD70`), push the group id and join it now (`0xABACE0`).
- Otherwise: `push_back` (`0xAC0D70`).

**Queue layout (`TGroupableUnitModule`, ctor `0xABC520`).**
- u32 group-id vector at +0x10: capacity +0x14, data +0x1C, count +0x20.
- byte +0x24 is a flag checked when advancing.
- **queue[0] is the group being executed; queue[1..] are the pending Shift orders, in order.**

**Advance (`0xABE500`).** On completion it erases index 0 (`0xAC2220`) and joins the new front group
(`0xABACE0`).

Reading it is therefore: unit → groupable module +0x1C/+0x20 → for each id, `TGroupModule` (manager
table `0x2027314`, i.e. bank 1 of `0x2026F10`, key `[0x201E6A0]+0x88`) → +0x88 token / +0x90 params
(destination XYZ or target id, as in *Order parameters*). This is all lockstep sim state, so it is the
same on every client. Show only the local player's units.

The banks are settled statically: `0xB36D10` passes bank 0 for the groupable lookup and reads the group
collection from the fixed bank-1 table `0x2027314`, indexed by the queued id's low word (*Further layouts*). Still
to confirm in game: that a group module's +8 is the queued id (wgmod requires it).

## Active route: `TMouvementHandlerLandVehicle` waypoint list

Movement handlers are unit modules (base ctor `0xB02190`: +0x4 descriptor, +0x8 owner unit id,
unconfirmed). They are also listed flat in `TMouvementHandlerManager` `[0x2039B80]`: data +0x1C,
count +0x20; handler +0x14 is the type index into manager +0x24 (0x2C stride).

`TMouvementHandlerLandVehicle` (vtable `0x199F658`, 0x2D0 bytes, ctor `0xB0DC80`) keeps the route as
an evector of 0x34-byte waypoints at +0x254:

| Offset | Field |
|---|---|
| +0x254 | capacity |
| +0x25C | data |
| +0x260 | count |
| +0x264 | current index (−1 = none) |

**Waypoint record (0x34 bytes; ctor `0xB0D370`, pathfinder fill `0xB15490`).**

| Offset | Field |
|---|---|
| +0x00 | node/edge id |
| +0x04/+0x08 | waypoint XY (2D; height from terrain) |
| +0x0C | 1.0 |
| +0x14..+0x20 | XY copies (corridor bounds) |
| +0x24 | −2.0 |
| +0x28 | −1.0 |
| +0x2C.. | flags |
| +0x30 | terrain bit 3 from `[0x2026E74]` vt+0x10 (likely road) |

**How the route is filled.**
- `0xB15490` calls the global path query `0xAE5C40` → `0xB1B8E0` (`[0x2037B70]+0x1C`), reads the
  result points (`0xAE5C70` → +0xEC, 8-byte XY, data +8, count +0xC) and appends **all** of them.
- Status 2/4 marks a failed or partial path.
- The straight-line fallback `0xB130B0` writes two waypoints: current position +0x278, goal +0x1F4.

The remaining route is `waypoints[current .. count-1]`, starting from the unit's position. The list
only exists for the order being executed. Queued orders get a route when they start.

To confirm in game:
- whether infantry squads use this handler: `TMouvementHandlerSoldiers`, vtable `0x199F8CC`, is a
  separate 0x160-byte class, probably cosmetic per-soldier;
- that +0x8 is the owner unit id;
- that long orders are not split into partial chunks (status 4).

## Order token names

The singleton `[0x203AF20]` (constructor `0xB66DA0`, which stores it at `0xB66DE9`) holds one u32 token per
order, each built from its name (`0x4E81C0`). The state engine and the groups store the token value itself
(`0xB71550`: `mov eax,[arg]; mov [esi+10],eax`), so a token is identified by comparing it with these fields:

| Offset | Name | Offset | Name | Offset | Name |
|---|---|---|---|---|---|
| +0x10 | None | +0x40 | Land | +0x70 | AirplaneAttack |
| +0x18 | Move | +0x44 | GoUp | +0x74 | LoadIntoTransport |
| +0x1C | Stop | +0x48 | GoDown | +0x78 | LoadUnit |
| +0x20 | StandBy | +0x4C | MoveAndAttack (hunt) | +0x7C | GenericLoadUnit |
| +0x24 | Attack | +0x50 | SplitCompany | +0x80 | AirplaneTakeOff |
| +0x28 | Attack2 | +0x54 | Spread | +0x84 | AirplaneEvacuate |
| +0x2C | FollowFormation | +0x58 | Reverse | +0x88 | AirplaneShoot |
| +0x30 | Shoot | +0x5C | SupplyUnit | +0x8C..+0xC8 | BattleGroup*/StrategicPawn* (campaign) |
| +0x34 | Merge | +0x60 | AskForSupply | | |
| +0x38 | Regroup | +0x64 | GoGetSupply | | |
| +0x3C | UnloadFromTransport | +0x68 | EnterDistrict | | |
| | | +0x6C | AirplanePatrol | | |

+0x14 is `DoNothing` (the campaign and AI state code at `0xD04E6A`.. sets it through `0xB6D010`).

There is no separate fast-move token: the Python order enum (`0x1D85588`.., Move 4, Attack 6, ...) has none either.
Fast move is `Move` with a different `TMoveOrderParameters` road policy at +0x14, enum at `0x1D85038`:
`MayUseRoad` 2, `CannotUseRoad` 1, `MustUseRoad` 0 (the default factory `0xCFA775` writes 2). The only other writer
of the vtable is the copy constructor `0xCFA4C0`. The road policy does not mark a fast move: the 2026-12-13 log had a
stack member's FollowFormation at 2 under a Move group and at 1 under a Reverse group, and no other value.

**Fast move is in the order's options**, the block built by `0xB38390` (+0 dword 0, +4 0x01000000, +8 byte 1,
+0xC 0, +0x10 Python order id, +0x14 token), which a group keeps at +0xD0 (`0xAB7A10`; serialised byte by byte
by `0xB3F470`). The click feedback `0xD01130` (switch on the Python order id, table `0xD01364`/`0xD01334`) takes
Move (4) to `0xD011E8`: with options and byte +1 == 0 it plays the descriptor's +0x28, `FXFeedbackFastMove`
(registered at `0xCFF862`, instance `[0x203E7B0]`), otherwise +0x24 `FXFeedbackMove`. The AI's options factory
`0xCFA310` writes +1 = 0 for its Move case; `0xBD7FED` copies it from its caller's +0x94. wgmod draws a Move as quick
move when its group's +0xD1 is 0. Not traced: the player UI's write of +1 (inferred from the feedback branch only).

**Which orders carry parameters.** The default factory `0xCFADF0` builds parameters only for Attack2, Shoot,
Regroup, Move/FollowFormation, MoveAndAttack/AskForSupply/SupplyUnit, AirplanePatrol, AirplaneTakeOff,
LoadIntoTransport/LoadUnit, AirplaneAttack, AirplaneEvacuate (base class, no destination), AirplaneShoot,
GoUp/GoDown/Land and GoGetSupply. It returns null for the rest, UnloadFromTransport and Reverse included. An unload
with no destination is therefore an unload in place: the stock display drew nothing for it, and wgmod now draws
WARNO's unload circle where the transport stands. The state engine's token is the order as given: the setter's
player path (`0xB61310` -> `0xB613EB`) passes the group's token through.

The parameter classes are in namespace `IA::Order` (RTTI `.?AVTMoveOrderParameters@Order@IA@Eugen@@` ...).

## Further layouts (second implementation pass)

- **Module keys** registered at `0xA80408..0xA80670` (`[0x201E6A0]+k`): +0x80 GroupableUnit, +0x88 Group,
  +0x98 LinkTeam, +0xA8 MouvementHandler (the panel's `pm_moving` reads this one), +0xAC Position,
  +0xBC Selection, +0xC8 StateEngine, +0x1EC Transportable, +0x1F4 Transporter.
- **Lookup.** `0xB36D10` indexes both collections by `id & 0xFFFF` (`movzx`), using the first span's entry and
  the second span when it is null. The group collection is fixed at `0x2027314` (bank 1); it is not chosen from
  the id. A module's +8 is set by its owner's attach (the base ctor `0xB02190` writes −1).
- **Groupable unit module** vtable `0x199B350`, queue vector +0x14 capacity, +0x1C data, +0x20 count.
- **Ownership.** `TLinkTeamModule` (vtable `0x199CB64`, ctor `0xAE0C70`) keeps the owner's object id at +0x10;
  `0xAEA1A0` resolves it with `0xB006D0` and publishes the team's +0x1C to the 3D side. The object is the
  player's `TTeam`, the same object as the IA world's viewing player `[0x201D31C]+0x64`.
- **Object ids** resolve through `0x2037D30 + bank*0x50` (+4 data, +8 count), bank = `id >> 16`, index =
  `id & 0xFFFF` (`0xB006D0`); the bank count is `[0x20381F8]` (`0xAF868D`), at most 15 by the table's size.
- **Route index.** `0xB129C0` reads `waypoints[+0x264]` (`imul edx,[edi+264],34; mov ecx,[edi+25C]`).
- **Other movement handlers** at key +0xA8: `TMouvementHandlerSoldiers` (`0x199F8CC`), `...Helicopter`
  (`0x19BA3FC`), `...Airplane` (`0x19BA120`), `...WithTarget`, `..._GuidedMissile`. Only the land handler's route
  is read; the others get straight lines.

## Implementation (wgmod, `src/modules/orders/orders.h`)

- **Producer** (`od_update`): runs in the LoS cursor hooks on the IA thread, at most every 33 ms, with or
  without Alt. It tracks own units from the cursor's selection (`cursor+0x3C`, data +0x2C, count +0x30),
  keeps deselected ones for 1 s plus a 2 s fade, and builds per unit:
  - the current order from the state engine; for non-attack orders, the land handler's remaining route
    `[unit, waypoints[current..]]` when its last waypoint is within 600 m of the order's goal (a multi-unit
    move ends at the unit's own formation slot, not the click point); otherwise a straight line;
  - queue[1..8] from the groupable module, each a straight leg from where the previous one ends (an attack
    leaves that point at the unit);
  - targets only while the local team sees them (visibility state 1 or 2).
- **Geometry**: 5 m wide ribbons sampled every 15 m, anchored at each segment's far end so a driving unit
  leaves its samples in place; heights from a 2 m cell cache (16384 entries), at most 256 new terrain queries
  per refresh. Water (no terrain) takes the ribbon's nearest terrain height, or the unit's height.
- **Looks** (`g_od_looks`, from WARNO's `TOrderDisplayDrawInfo` per order): line or none, arrowhead (forward,
  two wider reversed heads for Reverse, in WARNO's very light blue, none for attacks/unload/load/landing), hatching (hunt: 45 m dashes and 30 m gaps counted
  back from the end, so they stay put while the unit drives), a circle at the destination (attack 180, unload 160
  or 225 with a destination, load 225 plus one at the start, land/altitude 220 at 1.5x radius, evacuate 2x), all
  alphas scaled from WARNO's 160 line end to wgmod's line alpha. Every line fades in from WARNO's start alpha 50
  over 177 m (its 500 GRU) through per-vertex alpha (point state bits 8-15). The colours are
  WARNO's own RGB since 2026-12-31 (user's request; `colors.h`), before that the nearest palette entries. Queued end markers (user's design, 2026-12-12):
  an unload in place or an evacuate (no destination in either) queued after a line with an arrowhead replaces that
  arrowhead with its own circle, the ribbon stopping at it; otherwise an unload keeps its circle at the unit's spot
  and an evacuate shows nothing. Supply orders (SupplyUnit,
  AskForSupply, GoGetSupply) keep WARNO's move look but take the game's supply yellow `GP_BLOCK_30`, as the LoS
  supply ring and the refilling icons (user's choice, 2026-12-12). Circles are 14 m
  (WARNO 2000) with a stroke half the line's width, as WARNO's 1000 against 2000. Seen from afar an unload's circle grows
  a third less than the others (`OD_UNLOAD_GROWTH`, user, 2026-12-31).
- **WARNO's own sizes** (static reading of WARNO.exe and its SPIR-V shader cache, 2026-12-31; not ported, the user wanted only
  the colours): drawn after post-processing, so the NDF's RGB is what shows; every size is fixed in world units (215 per
  metre: a line 9.3 m wide, an arrowhead 22 m long) and nothing keeps a width on screen. Only the alpha follows the camera: full
  above 64000 units (298 m) over the ground, none below 48000 (223 m). Hunt's hatching has a 100 m period, half of it
  dash, and runs along the line at 30 m/s.
- **Render** (`od_render`): the LoS render task submits the published quads through the same line batch and
  render lock before its Alt check; queued legs first, current orders on top; frames older than 1 s are dropped.
- **Guards**: ten fingerprints in `install_orders`; `tests/check-orders.py` also checks the class vtables by
  RTTI and the token names in the singleton constructor. `tests/orders.c` covers the producer and renderer
  against mocks.

### To confirm in game

- that orders appear for selected own units, and that `wgmod.log` shows `ground marks: first refresh`,
  `own unit selected`, `order line drawn`, `following a unit's planned route` and, with Shift orders,
  `drawing queued (Shift) orders` (a `queued order's group was not found` line means the group lookup is wrong);
- **queued orders were not drawn in the 2026-12-12 test**, and the log had neither queued-order line. The static path
  was re-checked the same day and holds: the Shift branch `0xB32F48` is the only caller of `0xB36D10`, which
  `push_back`s (`0xAC0D70`) onto groupable +0x10 (data +0x1C, count +0x20); a plain order clears the queue and
  pushes its group (`0xABB3B0`); airplane orders alone can merge into the current group (params virtual +0x28,
  `0xB3A050` returns false for the rest); a group's finished members (group vector +0x38: data +0x44, count +0x48)
  are popped at the front by `0xB5F1B0` → `0xC2D4A0` → `0xABE500`, i.e. on completion. Join (`0xABACE0`) adds a
  member (+0xA0/+0xA4) to the group's +0x24 vector (data +0x30) unless it is in +0x1C, +0x30 or +0x44 already.
  wgmod now logs `no queue module for unit ...` (key, span sizes, module, vtable, owner) once when the groupable
  lookup fails, and `unit ... state <token>, queue <count>: <group>=<token> ...` on each change of a unit's queue
  (40 lines at most), to settle it in one test;
- result of that test (2026-12-12, 22:14 log): `no queue module for unit 0x2: key 0x1A, spans 8/8, module 0`: the
  groupable collection exists but has no module for the selected unit. A unit runs FollowFormation while its stack
  holds the order, so wgmod now also looks for the queue on the unit's stack (TCompanyUnitModule, key +0x148, vtable
  `0x19B2350`, company id +0x10, as artillery.h) and logs which one held it (`the order queue is the unit's own` /
  `... the unit's stack's`), or `no queue module for its stack ...`. Inferred, not traced: that `0xB2CC30` turns the
  selected units into stack ids before `0xB36D10`;
- result of the next test (2026-12-12, 23:11 log): the stack holds the queue (`the order queue is the unit's
  stack's`, `drawing queued (Shift) orders`), but a queued Move's group has no parameters (+0x90 null, logged as
  `parameters 0x00000000`), so it had no destination and was not drawn. A group is created from a property list
  (`0xABC5B0`, 0xB4-byte entries {id, type, value}) and its init (`0xAC1A70`, group vtable +0x2C) copies them:
  0x47 → +0x88 token, 0x48 → +0x8C (then +0x88 is rebuilt from it by `0xB3C190`), 0x49 → +0x94, `0xAB7700` → +0xA8,
  `0xAB7800` (property 0x4B, XYZ) → +0xBC, `0xAB7910` → +0xC8, `0xAB7A10` → +0xD0 (options), `0xAB7B20` → +0x90
  parameters, `0xAB7C20` → +0x78. The executor puts the order's click position (its `[ebp-0x1C]`) in 0x4B, so a
  queued movement without parameters is drawn to group +0xBC (`a queued order goes to its group's click point`).
  A queued fast move is told from a plain one by its group's options (+0xD1, see *Order token names*), which a
  queued group has before it starts;
- result of the 2026-12-13 01:14 log: reverse and fast move looked like plain moves. A stack member's state engine
  runs FollowFormation (token 8) with its own slot as destination, while the stack's queue[0] group holds the order
  (Move 3, Reverse 0x13, tokens are 1 + field index). wgmod now takes the look of queue[0] for a FollowFormation unit
  when that order is a movement (move, reverse, hunt, supply, unload; attacks and loads keep the plain move look), and
  a fast move from that group's options (above). The log logs `... following its stack's <order>, ..., options +1 =
  N` and each queue's `group=token/options+1`;
- queued unloads drew no circle in that test, and no UnloadFromTransport order reached the drawing code at all (the
  per-order log line never appeared, unmapped tokens included). The queue log had hit its 40-line cap earlier in that
  run, so the queue it was in is not known; the cap is now 160 lines over 48 units;
- queued unloads still drew no circle (user, 2026-12-24). The log has ground stacks with `Move` then a group whose token
  is 1 (`None`): the group's init rebuilds +0x88 from the order id at +0x8C (`0xB3C190` -> `0xD2DB70`), and that switch
  has no case for UnloadFromTransport (id 0xE, enum `0x1D85538`), so it falls to the default, `None`. wgmod
  (`uo_group_token`) now takes the unload token for a `None` group whose +0x8C is 0xE. The queue log prints each
  group's id last, to confirm (that those logged `None` groups were unloads is inferred). Ids left without a token too:
  2, 3, 5, 7, 8, 0xB, MergeCompany 0xF, SplitCompany 0x14, StandBy 0x18, 0x1A, LeaveDistrict 0x1E, AssaultDistrict 0x1F,
  AirplaneAttack 0x22;
- whether `waypoints[+0x264]` is the waypoint being driven to (the line would briefly point back otherwise);
- infantry: whether their +0xA8 module is the land handler (route) or the soldiers handler (straight line);
- the `orders: <type> order (token ..., parameters ..., road policy N, drawn as ...)` lines: which road policy a
  fast move sends and whether its options byte +1 is 0 (drawn as fast move when it is), and which parameter class Reverse and UnloadFromTransport arrive with;
- what the state engine holds once a move is finished (expected StandBy/None: no line);
- whether the cursor hooks keep running while the mouse is over the HUD (lines vanish after 1 s otherwise);
- frame cost with large selections (512 tracked units at most), and with `[orders] always=1` in a big match;
- `[orders] always=1` (2026-12-29): every own unit, found through the TCompanyUnitModules as the artillery scan does
  (`showing every own unit's orders (always=1)` in `dui.log`). Units never selected before now reach the drawing code:
  whether passengers in a transport or planes in the airport keep an order that draws a stray line or circle.
- **solid lines broke into dashes when zoomed out** (user, 2026-12-12). Cause taken to be depth, not hatching: the
  ribbons sit only 26 engine units (about 0.35 m) above the ground sampled every 15 m, and the farther camera's
  coarser terrain (and coarser depth precision) rises above that in stretches. Fix: the renderer pulls every vertex
  1% of its camera distance toward the eye (`OD_PULL`), which keeps it on the same pixel. The eye is solved from the
  camera's world-to-clip matrix (camera +0x10, the events.h chain: clip x, y and w are 0 at the eye), read on the
  UI thread from the rail, panel and minimap Draw hooks and stored as values (view.h). Confirm that lines stay whole
  at full zoom-out, and `ground marks: lines pulled toward the camera eye` in `wgmod.log`; `no camera eye yet` means none
  of those hooks ran or the chain failed. If gaps remain, raise `OD_PULL`; if lines draw over hills in front, lower it.

Ported from DUI-karolcha-edition (1edc8c9, eab9495, 6f86e28). The problems below were reported by that fork's author
from their games; the fixes have not been tried in ours.

- **lines broke up from afar** (fork, 2026-12-31). The log had no `frame full` and no failed mesh allocation. Causes found
  by reading: 5 m is under a pixel from a high camera, and quads whose height was still waiting for `OD_QUERIES` were
  skipped. Now `od_half`/`od_zoom` keep a width on screen and unknown heights are interpolated. The pull doubles between
  1.5 and 3 km.
- **a route turned into a straight line far away** (fork, 2026-12-31). `od_route` kept 129 points and then the last one. It
  now reads the whole list and thins it (`od_thin`). `dui.log` has `a long route, points N`, and says once when a planned
  route ends more than 600 m from its order's goal, which still gives a straight line.
- **a landing helicopter's line ran to the edge of the map** (fork, 2026-12-31). `Land` has `TOrderWithDestinationParameters`;
  the state code `0xD172F0` takes an unset (+inf) one as well, and a queued one has none, only its group's `+0xBC`, for which
  a button gives no click. Land, GoUp and GoDown are now drawn in place. `dui.log` has `land/climb order of ...` with how
  far away the stored points are.

- **a queued unload's arrow off the map** (user, 2027-01-01; seen now and then since orders were first drawn). The cause is not
  established; the fix is a guard, not yet seen in game. Static reading:
  - a queued unload carries nothing to draw: the order splitter `0xC96440` lists order 0xE only for stacks with passengers, and the
    executor makes its group with null parameters. The user's log of 2026-12-31 shows one drawn correctly that way;
  - while it runs, the stack goes through `CompanyUnloadFromTransport` Init, Land, Stop, Move, Stand, Exec (registered from
    `0xD47270`). Land (`0xD43E50`) gives the units `Land` with +inf; Move (`0xD43F60`) gives them `FollowFormation` to a place worked
    out from the group's table at +0x4C. The Move stage is the suspect, for it only runs when a unit is not at its place yet;
  - the executor clamps every click to the map's box (`0xBB0B50`: `[world+0x30]`, least XY +0x10, greatest +0x18), so a place
    well outside it is nobody's order.
  wgmod now takes no destination or slot more than 200 m outside that box (`od_on_map`): an unload is then a circle in place, a queued
  movement goes to its click point, anything else is not drawn. `dui.log` says `a destination off the map left out` with the
  order, the place and the box, and `an unload with a destination` for those on the map. If an arrow still runs off the map without
  the first line, the place was inside the box, or the line is not one of `od_leg`'s.

- **helicopters' lines: jagged, not starting at the helicopter, jumping forward** (user, 2026-12-31). Read from the code, not yet
  seen fixed in game. Lines were hard-edged ribbons on the ground, so they started under a helicopter that can be 84 m up, and
  they were redrawn from the unit's raw position, which changes about every 66 ms. Now:
  - ribbons have edges a pixel wide (`world_draw.h`); so have the circles, artillery rings, OPT/SLT/WPN rings and the FA cone;
  - the renderer moves a line's first leg in every frame (`glide.h`, `od_relay`): at most about one step behind the unit, 91-107%
    of an even pace in `tests/orders.c`. Circles, attack lines and artillery rings on a moving target go with the target;
  - a flying unit's line (spatial kind >= 4) starts at its height and is on the ground 6 times that height ahead (`od_fly`),
    past that over small dips. The factor is a display choice;
  - a unit's step brings the next refresh forward (`od_due`), 10 ms after the last one at the earliest.
  Host, 64-bit: 100 lines of 2 km take 0.64 ms a frame, 0.15-0.2 before; the batches rise from 210 to 715.
  To check in game: whether the line meets the helicopter while it flies (the model may be drawn elsewhere than spatial +30),
  faint seams between an artillery ring's bands, and the frame rate with `[orders] always=1`.

Not portable: anything relying on WARNO's NDF-driven configuration. The routes of queued (not yet
started) orders do not exist until each order starts, so those legs are straight.

## Right-click drag (line formation), 2026-12-24, static reading only

Press, drag, release is a stock order: the default mouse policy (`0x1207250`) sends both points, `0xBD77A0(0x20,
&release, &press, ...)`, and the group keeps them as +0xBC (release, XYZ) and +0xC8 (press, XY; +inf when unset).

- `0xABE030(release, press)` is true (plain click) when press is unset or nearer than the threshold `[0x2037480]`.
  Otherwise `0xABB6D0` builds the line press → release, and `0xC7F420` / `0xC8B5E0` put the first row's units along it
  from the **press** end, one spacing apart. The first unit's offset is 0, so a lone unit goes exactly to the press point.
- `0xABC100` stores the result when the group is created (from `0xB32F39`, order ids 4, 0x10, 0x15..0x17, 0x1B..0x1F),
  queued groups included: map at group +0x58, records at `[+0x70]`, count +0x74, 0x1C bytes each: unit id +0,
  XYZ +4. State handlers `0xD189C0` / `0xD18C50` hand those slots to the units.
- What is shown at the release point instead: the stock click effect (`0xBDAF60` → `0xD01130` gets &release), and
  wgmod's queued movement legs until they took the unit's slot
  (`od_group_slot`; +0xBC is now only the fallback). wgmod's current-order line uses the unit's own
  parameters, i.e. its slot, so it should end at the press point.

## Bought units, 2026-12-30, static reading only

`TProductionRenfort` (vtable `0x19AD28C`, 0xB4 bytes, created by `0xBD6480`, called from `0xC0AF27`) is a purchase whose units
are not on the map yet. Planes have a class of their own (`TProductionAvionWargame`), and so has deployment
(`TProductionDeploiement`).

| Field | Meaning |
|---|---|
| +0x38 | the order: +8 the buyer's TTeam, +0xC the unit's descriptor |
| +0x3C / +0x40 / +0x44 | the stacks that will come, transport and passengers (which is which not established) |
| +0x48 | destination, XYZ and a kind at +0x54; `0xBD5300` changes it when the ghost is moved |
| +0x8C | its ghosts' ids: data +0x98, count +0x9C |
| +0xA4 | where it enters the map, XYZ; +0xB0 the kind of entry. +inf until worked out |

- `0xBD6480` ends in the virtual at +0x24 (`0xBD7EB0`), which asks the game phase for the entry (`0xAA2380`) and hands the
  stacks their Move at once. So +0xA4 is there from the start; `0xBD7770` copies it out for the arrival.
- `0xBD6E30` makes the ghosts, only for the local player's side (`0xB7FF70`, alliance table).
- A ghost is a unit with a `TGhostManager` module (key +0x7C, vtable `0x19B3F18`): +0x30 its unit, +0x3C the production.
  `0xC6F8F0` sets it, and the delivery (`0xBDF070`) clears it before the production is freed.
- wgmod walks the ghost modules (`incoming.h`) and reads the production; it calls none of this.

### The route: the path finder

Ported from DUI-karolcha-edition; the audit and the network test are that fork's. `incoming.h` asks `0xB48700` for the
route of units that are bought but not there yet. That is the call every move makes (`0xB81260`), on the thread the moves
are made on.

- the finder object (`[world+0x2C]`, `TNavGraphPathFinder`) has no fields but its vtable;
- what it has visited, its queue and the nodes' costs are in a 0x1CC-byte context on its stack (`0xB26990`, `0xB257E0`,
  `0xB21B00`, `0xB23A10`), the route in the caller's result (`0xB42950` makes it, `0xB42C90` frees it);
- the terrain and road graphs are only read. `tests/check-route.py` runs the game's code in an emulator over a made-up map
  and records every store: stack, heap and result only, and the same answer when asked again. The allocators are stubbed
  there. Passed here 2026-12-30.

The fork reports one network match (2026-12-30, the other player without the mod) that stayed in sync, and a solo match
with a planned route whose replay gave the same hashes. Neither has been repeated with this mod.
