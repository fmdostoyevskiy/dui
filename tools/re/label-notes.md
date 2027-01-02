# Battlefield unit labels: pipeline map and redesign

Scope: the floating company labels over units on the battlefield and their
status-element redesign, implemented in `tools/wgmod/src/modules/labels/labels.h` behind
`[labels] redesign=1` (off by default). The draw-context probes were confirmed
in game; validation of the complete redesign remains pending. Findings are static analysis of build 131544 and its shipped
NDF resources unless marked **(seen in game)**, which means the user confirmed
it from screenshots. **(inferred)** marks remaining guesses. The field map below
supersedes the earlier applied-field inventory where they differ.

Related pages (claude.ai, private):

- Unit Label Atlas, a catalogue of vanilla label contents:
  https://claude.ai/artifact/62vbYqrJXz14j3LaBmMbMW
- "Unit label redesign" design canvas. The final spec is pages 1 to 4, and the
  stun indicator is the `Stun` artboard, option B:
  https://claude.ai/artifact/1ede5k7As1o7ssv3QuAYzc

## What vanilla labels show

**(seen in game)** A slate-blue plate tinted by team. Inside it, left to right:
a white unit pictogram on a black tile with a light edge (`#a3b7c0`); stack
blocks, which are team-coloured bars (`#7096a3` for own units) in a two-column
grid, one per unit; then the company name in white. Around the plate:

- Status squares to the right of the plate, one per problem: supply refills,
  out of a resource, panic. The warning square sampled from a screenshot is
  `~#836e43` / `#9a7c45`, with a dark edge and a dark triangle glyph.
- Crits as plain red text above the label, one line per crit.
- Plane evacuation reason as plain white text above the label.
- While aiming, a small white icon centred above the unit icon, with a circular
  ring that fills as aiming progresses. It stays full until a new target.

Labels show no health and no veterancy. Vanilla also separates the ammo types:
small arms, shells and missiles each get their own square.

## Pipeline

1. **Sim side.** The `TWargameLabelModule` writer functions fill the label's
   "pending" fields:
   - `0xBFD740`: descriptor flags, name, icons.
   - `0xC02C20`: per tick. Count, damage summary, crits, repair cost.
   - `0xC02320`: relation (own, ally, enemy or other) and the owner player name.
   - `0xC034B0` / `0xC03820`: flags at `+0xDE..+0xE4`, meaning unclear (inferred:
     hover or target).
   - `0xBFE180` sets the resupply feedback flags, and `0xBFCFA0` resets them.
2. **Label instance L.** `TGfxInstanceCompanyInfoLabel`, vtable `0x1987B48`.
   - vt[6] `0x9B5200` copies pending fields to applied fields and sets the dirty
     bits `L+0xC` / `L+0x10`.
   - vt[5] `0x9B4930` pushes the dirty fields through the setters
     `0x11CB940..0x11CD5F0` into the data model `C = [L+0x1D4]`. C is an event
     queue: 16-byte events at `C+0xC`, with the count at `C+0x10`.
3. **Container X** `= [[L+0x1D8]]`. `TUIWargame2InGameCompanyLabelContainer`,
   vtable `0x19FF3AC`, draw `0x11BE7F0`, constructor `0x11B2710`, element
   builder about `0x11B1880..0x11B23E0`. The merged (aggregate) container has
   vtable `0x19FF444` and draw `0x11BDFE0`.
4. **Elements.** Each is drawn through its vt[2]:
   - `TUnitIcon` (draw `0x11BE8A0`).
   - `TTextElement` (draw `0x11BD870`; constructor `0x11AE700(container, elemType)`).
   - `TGaugeLevel`, `TAimingIcon`, `TCompanyCount`, `TCriticalIcon`,
     `TFeedbackIcons`, `TMinorCritsList`, `TUIAggregatedHorizontalList`,
     `TUIPositionableContainer`.

### Element events

The element event switch is at `0x11BA4E2` (`cmp eax,0x25`, jump table
`0x11BB388`).

| Event | Effect |
|---|---|
| `0xA` / `0xB` / `0xC` | Add or remove a crit line (`TTextElement` type `0xD` in the crit list). |
| `0xD` / `0xE` | Show or hide the STUNNED / ROUT / STUNROUT text in slot `X+0xDC` (type `0xC`). Ignored while the slot holds the evacuation text (`+0x199` set by event `0xF`, cleared by `0x10`); `+0x198` = shown. |
| `0xF` / `0x10` | Show or hide the plane evacuation text in the same slot `X+0xDC` (type `0xE`). The tokens come from `0x11B6650`: `EVAC_BINGO` / `EVAC_WINCH` / `EVAC_CRITI` / `EVAC_ORDER` (`0x19FF7B8..`). |
| `0x13` (indices 0–5) | Feedback-related (inferred: the "out of" squares). |
| `0x14` / `0x15` | Show or hide refill squares by index 0–6. |
| `0x16` / `0x17` | Supply flag and supply gauge. |
| `0x1C` / `0x1D` | Repair cost. |
| `0x1E..0x21` | NATO / RTS / unidentified NATO / unidentified RTS icon textures (`X+0xBC/C0/C4/C8`). |
| `0x22..0x25` | Not named yet. |

### Element colours

The colour function is `0x11B7A60` (15 cases). The name slot (case 2) is white,
or the team colour when hovered or selected. Case `0xC` (stun text) uses style
text[6], case `0xD` (crit) text[3], and case `0xE` (evac) text[4]. In the olive
style #76 these are `#FF5454` / `#FFA845` / `#BABABA`. In game, crits look red
and evac text looks white, so labels use a different style's colour list. The
old wgmod name-tint hook (`[labels] morale_colour`) never showed in game and has been
removed; the redesign keeps names white.

### Draw context (static, 2026-11-14)

The X draw (`0x11BE7F0`, thiscall `(X, ctx)`, ret 4) copies the rectangle of its root element `[X+0x108]` to
`X+0x164..+0x170`, culls it against the screen rectangle (`0x11B7E60`, also hidden while `X+0x17C` is set; the
result goes to `0xACA700(X+0x140, visible)`), then calls `0x10C48D0(X, ctx)`. That function copies the matrix at
`X+0x70..+0xAF`, runs it through `[X+0xB0]->vt[0x28]`, and builds a new context on its stack: `+0x00..+0x2F` a
3x4 matrix (expanded to 4x4 by `0x96DDF0`), `+0x30 = 3` (transformed), `+0x34 = 0` (no clip), `+0x40` the
caller's layer manager. Every child's vt[2] gets that context, so children draw in label-local coordinates.

- **(seen in game, 2026-11-14 probe runs)** The label is the component K (`0x19FF318`, draw `0x11BE510`);
  `K = [X+0x108] = [[L+0x1D8]]` and `K+0xB0` is the descriptor `TGfxDescriptorCompanyInfoLabel` (`0x1987BC0`).
  The icon's context has `+0x30 = 3`, no clip, and an identity matrix: coordinates are screen pixels.
  Plate: `0x11B7170(K, ctx, rect)` (ret 8) fills and edges it; K's children are drawn right after. K's own draw
  (call at `0x11BE7C6`) passes `[K+0xB8]`'s rectangle; the merged-label loop (call at `0x11BE4C8`, K+0x148 set)
  passes a smaller collapsed rectangle while `K+0x14` keeps the full size. Shapes drawn from the icon draw land
  on top of the plate. Probe cost: about 1 us per label.
- Element → container: `elem+0xB0` is the container the element was built for (stored by the base class
  `TUIWargame2InGameCompanyLabelComponent`, vtable `0x19FF318`, constructor near `0x11B15D6`). **(seen in game)**
  It isn't always X: some unit icons' owner is a plain component (vtable `0x19FF318`), whose own `+0xB0` leads up
  to the container. The first probe build crashed on this (an overlong `log_hex` message); fixed 2026-11-14.
- Label resources: `R = [[X+0xB0]+0x30]`. `[R+0x44]` is a style of the type the selected-unit panel keeps at
  `P+0xC0` (scale through `0x117CDD0`); `[[R+0x10]+0x14]` is the drawer the stack blocks use (`0x10DF5B0`).
- Element vtables: TUnitIcon `0x19FF4DC` (draw `0x11BE8A0`), TTextElement `0x19FF608` (`0x11BD870`),
  TCompanyCount `0x19FF528` (`0x11BCD90`; blocks drawn by `0x11B6ED0`), TGaugeLevel `0x19FF574` (`0x11BD670`),
  TFeedbackIcons `0x19FF5BC` (`0x11BD570`), TMinorCritsList `0x19FF654` (`0x10D3A00`), TAimingIcon `0x19FF6F4`
  (`0x11BCC30`), TCriticalIcon `0x19FF6AC` (`0x11BCF30`), TUIAggregatedHorizontalList `0x19FF77C` and
  TUIPositionableContainer `0x19FF73C` (both `0x10C4B90`, plain DrawChildren).
- The crit list `L+0x1A4` is `{count | flags (mask 0x7FFFFFF), data}` with 16-byte entries; the setter is
  `0x11CC250`. The company name `L+0xE8` is an 8-byte token, not a string.

The step 1 test build (`[labels] probe=1`, `dump=1`; removed once the redesign in `tools/wgmod/src/modules/labels/labels.h` replaced
it) drew from inside the TUnitIcon draw with that context, and logged L's fields.

## Field map (static RE + in-game log, 2026-11-14 run 4)

Supersedes the guesses in the next section where they differ. Source: the commit `0x9B5200` (pending → applied,
sets the dirty bits), the update `0x9B4930` (applied → setters), the setters `0x11CB940..0x11CD5F0`, the element
event switch, and `tools/wgmod/build/label-run4.log` (not in git; 344 s, own units only, the user saw fuel,
resupply, a movement crit, shaken/panicked and stun at least once each, no times noted).

Every field exists twice: the applied value, which the update reads, and right after it the pending value, which
the sim writes. Bytes pair as `+N` / `+N+1`, dwords as `+N` / `+N+4`, records as below.

| Applied | Pending | Dirty bit | Meaning |
|---|---|---|---|
| `+0x5C` rec (`+0x60` max fuel, `+0x64` fuel, 5 floats) | `+0x74` | C 4 | Fuel gauge. Setter `0x11CC7E0` → square 0 when fuel/max < 0.25. |
| `+0x8C` byte | `+0x8D` | C 5 | Fuel being refilled → square 0, refill texture. |
| `+0x90` rec, 0x1C bytes | `+0xAC` | C 6 | Damage summary of the label's first/worst unit (setter `0x11CC540`): |
| ` +0x90` int | | | health state: 0, 1 at ≥ 50 % damage, 2 at ≥ 75 % |
| ` +0x94` / `+0x98` float | | | damage taken / max HP (5, 10 seen) → square 1 (Repair) when 1 − dmg/max < 0.25 |
| ` +0x9C` int | | | **morale state 0..3** (calm, worried, shaken, panicked) |
| ` +0xA0` / `+0xA4` float | | | suppression / max (800 seen) → square 2 (Stress) when 1 − supp/max < 0.25 |
| ` +0xA8` byte | | | **stunned** (event 0xD value 0 → STUNNED) |
| ` +0xA9` byte | | | **routed** (value 1 → ROUT; both → STUNROUT) |
| `+0xC8` byte | `+0xC9` | C 7 | Being repaired → square 1, refill texture. |
| `+0xCC` float | `+0xD0` | C 8 | Supply level (supply units; event 0x17). |
| `+0xF8` rec, 0x20 bytes | `+0x118` | C 0x10 | Ammo and aiming (setter `0x11CBF20`): |
| ` +0xF8` / `+0xFC` / `+0x100` float | | | missile / shell / bullet fraction, −1 = no such weapon → squares 4 / 5 / 3 below 0.25 |
| ` +0x108` int | | | aim target, −1 = none (inferred) |
| ` +0x110` int | | | aim progress 0..100 (inferred; steps of 9 and 24/25 seen) |
| `+0x138` byte | `+0x139` | C 0x11 | Setter `0x11CBE60` is an empty stub; flips together with `+0x162`. |
| `+0x13C` dword | `+0x140` | C 0x12 | **Loaded passenger** texture, 0 = none. Setter `0x11CCAF0`: event 0x22 (`F+0x120` = texture), then square 7 shown (0x11 + 0x12, value 0, no blink) or hidden (0x13). See "Loaded transports". |
| `+0x148` dword | `+0x14C` | C 0x15 | Unit count. |
| `+0x15C` byte | `+0x15D` | C 0x18 | Event 8 → `K+0x14D`, which pulses the label in K's draw (`0x11BE531`). **(seen in game)** Set while the unit is undetected. |
| `+0x15E` / `+0x160` / `+0x162` / `+0x164` byte | `+1` | C 0x19..0x1C | Bullets / missiles / shells / supply being refilled → squares 3 / 4 / 5 / 6, refill textures. |
| `+0x1A4` | | D 7 | Crit list: `{count \| 0x08000000 flag, data}`, 16-byte entries `{id, ?, float, ?}`. Seen: id `0x15` (cleared after 20 s) and id `0x0D` (cleared after 10.5 s). |

C = dirty word `L+0xC`, D = `L+0x10`. The labels show squares only while the relation `C+0x9C` is ≤ 1
(own or allied).

**Status squares.** The element `F = [K+0xD0]` (TFeedbackIcons) keeps a list of `{index dword, blink byte, refill byte, padding}` at
`F+0xB0`, with the count at `F+0xF0`. Event 0x11 / 0x12 shows a square in its "low" form, event 0x14 in its
refill form; 0x13 / 0x15 hide it (`0x11B50C0` / `0x11B8ED0`). Low squares come from `0x11CF720(value, index)`:
shown while 0 ≤ value < 0.2501 (`0x1A00414`). Textures are descriptor fields (`[K+0xB0]`, names from the
registration at `0x9B4200`):

| Index | Low texture | Refill texture | Driven by |
|---|---|---|---|
| 0 | JerrycanTexture `+0x50` | FuelRefillTexture `+0x7C` | fuel ratio / `+0x8C` |
| 1 | RepairTexture `+0x60` | LifeRefillTexture `+0x78` | health ratio / `+0xC8` |
| 2 | StressTexture `+0x64` | none | 1 − suppression ratio |
| 3 | BulletTexture `+0x58` | BulletRefillTexture `+0x74` | bullet fraction / `+0x15E` |
| 4 | MissileTexture `+0x5C` | MissileRefillTexture `+0x6C` | missile fraction / `+0x160` |
| 5 | ShellTexture `+0x54` | ShellRefillTexture `+0x70` | shell fraction / `+0x162` |
| 6 | none | SupplyRefillTexture `+0x80` | `+0x164` |
| 7 | passenger's TransportedTexture (`F+0x120`) | | `+0x13C` |

Other descriptor textures: IsAimingTexture `+0x48`, IsAimingBlinkingTexture `+0x4C`, GaugeTexture `+0x68`,
TransportTexture `+0x84`, MinorCritTexture `+0x88`.

**Stun duration.** The stun flag `+0xA8` stayed on for 1.99, 1.33, 1.21, 2.87, 1.47 and 1.99 s in this run, not the
10.0 s of `0x193E048`. The unstun check `0xCA0620` takes the duration from a table at `[G+0x2C]`, indexed by
`[G+0x18]` plus a clamped per-unit value, so the duration depends on the unit. Not a constant.

**User answers (2026-11-14, after run 4):** enemy labels carry the same morale state; `+0x15C` = undetected
(the label pulses); tiles may keep vanilla's "low" (< 25 %) meaning; the stun timer stays even though durations
vary per unit.

**Loaded transports (static, 2026-11-16).** `+0x13C` was the open field: it is the loaded-passenger icon.
`0xC02AB0` (called per tick from `0xC0308D` and `0xC032F8`): if the label's entity has a component in the pool at
`module+0x20` (the transporter side), and an owner check `0xB7ABA0(unit's player, local player)` passes (inferred:
own/allied), it takes the **last** entry of that component's passenger list (`0x6E11A0`), gets the passenger's
TTransportableModule from the pool at `module+0x44`, and `0xD8C1A0` returns `[[tm+4]+0x3C]`, the
`TTransportableModuleDescriptor.TransportedTexture`. `0xC01D80` writes it to `L+0x140`; otherwise `L+0x140 = 0`.
The square is drawn by TFeedbackIcons like the others (index 7 takes `F+0x120` before the refill switch,
`0x11B5CC5`), steady, never in refill form. 290 transportable descriptors use 15 textures,
`LabelIcons/Transport*.png`: `Transport_REGINF` (92), `Transport_RECO` (43), `Transport_COMMAND` (23),
`Transport_ATGM` (17), plus `ELIINF`, `LAAD`, `FLAME`, `SUPPORT`, `CMD`, `howitzer`, `flak`, `APC`, `armored`,
`supply` and a generic `Transport.png`. The label descriptor's own `TransportTexture` (`+0x84`) and
`IsTransporter` (`+0x1F`) are not set in NDF / not read. `MinorCritTexture` (`+0x88`) is used by TCriticalIcon
(`0x11ADE41`), not square 7.

### Facts the redesign build uses (static, 2026-11-14)

- **Feedback list.** F's live list is 8 × `{index dword, blink byte, refill byte, padding}` at `F+0xB0`,
  with the count at `F+0xF0` (`0x11B50C0`, `0x11B5B8C`). Entry `+4` controls blinking, including low-fuel
  blinking (`0x11BA521`); entry `+5` selects the refill texture (`0x11B5CD2`). The previous redesign mistook
  the blink byte for refill. `F+0x114` counts cached image widgets at `F+0xF4`, rebuilt by `0x11B5A30`
  inside the vanilla draw; the replacement must use the live count so additions/removals show immediately.
- **Aiming icon.** `K+0xD4` and `K+0xF0` are both `TAimingIcon` (`0x19FF6F4`) and get the same values. Event `0x19`
  (`0x11BA5C7`) sets `+0x78` = IsAimingTexture and `+0x74` = IsAimingBlinkingTexture, event `0x1A` (`0x11BA651`)
  sets `+0x7C`, event `0x1B` clears `+0x78`. The draw (`0x11BCC30`) needs both textures and draws the ring at
  `1 - [+0x7C]`. The setter (`0x11CC07C`) sends `1 - min(+0x18 * 0.01, min(+0x14 * 0.01, 1))` of the `+0xF8`
  record, so `[+0x7C]` is the aim left and `L+0x110` the aim progress in percent.
- **Crit entries.** `L+0x1A4` entries are `{key, text handle, seconds left, timed byte}`. The crit text builder
  (`0x11B67B0`) prints the name and, when timed, the seconds left (`COLON_FOR2`, `T_SECOND`): vanilla shows a
  countdown. The redesign dropped it at first (Spec4), then the user asked for it back (2026-11-16): each word
  now carries its own whole seconds, rounded up ("IMMOB 23s"). The sim rebuilds the list every tick with
  seconds = expiry − now and timed = effect `vt[0x38]()` > 0 (`0xC59AB0`), and the commit copies it to L
  unconditionally (`0x9B59A9`), so the applied entries are always current. The key is the crit effect's `[+0x20]`
  (`0xC59B96`, crit module `0xC59AB0` walks its `{expiry, effect}` list at `+0x7C`, count `+0x80`); the text is the
  effect's `Token` (`+0x18`). Effect classes (vtables `0x19B2618..0x19B29C0`) map to the label words:
  ReduceSpeed SLOW, ReduceRotation TURRET, LimitVision BLIND, LimitPrecision -ACC, DisableShoot JAM,
  DisableShootInMotion -STAB, IncreaseFuelConsumption -FUEL, LoseFuel LEAK, RemoveAmmo -AMMO,
  ReduceIdentification -ID (COMMS until 2026-12-12), ReduceHelicoManiability -HANDL, Disrupt DSBLD, AddDamages +DMG,
  DieDieDie DEAD. The sim leaves an effect with a zero Token off the list (`0xC59B7C` tests `+0x18 | +0x1C`), so the
  unnamed effects paired with a named one on the same roll (LimitVision with Optical failure, ReduceRotation with
  Track / transaxial hit, the extra AddDamages / RemoveAmmo) never show. Two named crits are therefore keyed by
  Token, the 8 NDF bytes at `+0x18`, instead of class (user decision 2026-12-12): Optical failure
  (`0x42337913D7000000`) reads BLIND, Track / transaxial hit (`0x46337913D7000000`) reads TURRET. The helicopter's
  "Transaxial hit" (`0x87D04CDEC4350000`) stays SLOW. LimitPrecision's `Limitation` (`+0x2C`) is a cap, not a multiplier: apply (`0xC5B3C0`) sets
  the weapon state's cap `+0xAC` (`+0xA8` when `+0x30` "Limit on MG?" is set, unset in every NDF entry) to
  min(cap, Limitation), removal (`0xC55FC0`) resets it to FLT_MAX, and the hit roll (`0xC8F783`) takes
  min(accuracy, cap). Caps: 0.05 for Firing computer reset, Weapon operator injured, Turret crew injured, Targeting
  system hit and HUD failure; 0.15 for Weapon officer down. All read -ACC: a --ACC for the 5% caps was tried
  (9a4a9a1) and reverted, since every one leaves the unit nearly unable to hit (user decision 2026-12-15). Colours (2026-12-12): SLOW, -STAB, -ID, -FUEL, LEAK, -AMMO and
  -HANDL orange `#FFA845` (`GP_TEXT_3`, vanilla's crit text slot); TURRET, BLIND, -ACC, JAM, DSBLD, +DMG, DEAD, IMMOB,
  CRIT and ROUT / STUNROUT red `#FF5454` (`GP_TEXT_6`). A separator dot takes the colour of the word before it.
  A ReduceSpeed whose `Multiplier` (`+0x2C`, float) is 0 reads IMMOB instead: the NDF leaves it unset on the
  crits that stop the vehicle (Stuck in the mud, Detracked, Lost track / transaxial broke, Engine stall), and
  the constructor (`0xC53F90`) zeroes it. The others are 0.1–0.9 (Mud, Track in the mud, Gearbox hit, ...).
  EvacuateAirplane is omitted because the separate evacuation text already covers it; unknown effects use CRIT.
  NDF: `gfx\everything.ndfbin`, `TCriticalEffect_*` (Token, TimeOut, Roll).
- **Stun duration.** `0xCA0637`: `P = [G+0x2C][[G+0x18] + clamp([[m+0x244]+0x10] - [[m+0x244]+0x14], [G+0x20],
  [G+0x1C])]` (the same per-unit profile also scales suppression regen, `P+0x28`). Duration: kind 1 → int
  `[P+0x48]`, kinds 3/4 → int `[P+0x34]`, else 10.0. So it varies per unit and with that clamped value.
- **Ids (seen in game, first redesign run).** The owner id in a damage module's UI data (`[[[m+0xC]+0x1C]+0x14]`,
  which the removed `mstate_record` in `wgmod.c` used) never matched any label's unit id `[[L+0x48]+8]`. That's probably why
  the old `morale_colour` tint never showed. The stun timer is now keyed by L instead: `0xC02C20` calls
  `0xBFE080(units, &id, rec, ...)` (cdecl) for each of the label's units, then `0xC01980(label module, rec)` copies
  `rec` to L's pending damage record (`[module+0x10] = L`).
- **Element owners (seen in game).** The unit icon's `+0xB0` chain reaches K, but TFeedbackIcons has 0 at `+0xB0` and
  TMinorCritsList a code address (`0x011B3A49`), so they keep no owner there. The build now scans K's fields
  `+0xB4..+0x15F` once per K for those two vtables (expected `K+0xD0` and `K+0xE0`) and maps element → K.
- **Merged labels (seen in game).** Zoomed out, when labels merge, vanilla still shows its own crit icons. The user
  likes that; leave it.
- **STUNNED text.** `TTextElement` keeps its kind at `+0xB4` (the draw pushes it, `0x11BD8A6`); kind `0xC` is the
  STUNNED / ROUT / STUNROUT slot.

## Earlier fields of L inventory (superseded by the field map above)

| Offset | Meaning |
|---|---|
| `+0x58` | IsSupply |
| `+0x78` | 5-float gauge (inferred) |
| `+0x8C`, `+0xC8`, `+0x138`, `+0x15E`, `+0x160`, `+0x162`, `+0x164` | Refill and feedback flags, set by `0xBFE180` and reset by `0xBFCFA0` |
| `+0x90` | Damage summary from `0xBFE080`: damage module `+0x19C` / `+0x194` HP, `+0x190` suppression. No event draws HP. |
| `+0xCC` | Supply level |
| `+0xD4` | Team index |
| `+0xDE`, `+0xE0`, `+0xE2`, `+0xE4` | Flags from `0xC034B0` / `0xC03820` (unclear) |
| `+0xE8` | CompanyName |
| `+0xF8` | Turret / aim state that feeds the aiming icon (inferred) |
| `+0x144` | IsBuilding |
| `+0x148` | Unit count (`[company+0x34]`), drawn as stack blocks or as text |
| `+0x150` | IsCommandementUnit |
| `+0x154` | Relation: 0 own, 1 ally, 2 enemy, 3 other (from `0xC02320`) |
| `+0x168` / `+0x170` | NATO / RTS texture |
| `+0x178` | Repair cost (`0xC62E10`) |
| `+0x180` | HintToken |
| `+0x190` | Owner player name |
| `+0x198` | Bool, unknown |
| `+0x19A` | IsPlane |
| `+0x19E` | IsAltitudeDependent |
| `+0x1A0` | Observer flag |
| `+0x1A4` | Crit list |
| `+0x1B4` | Plane evacuation reason: 1–4 select the EVAC tokens, 5 or more hides. Setter `0x11CB940`, event `0xF`. This is **not** veterancy. |
| `+0x1BC` / `+0x1C4` | Unidentified textures |
| `+0x1CC` | State, unknown |

**Morale.** The later field map confirms morale state at `L+0x9C`; the redesign
reads this directly for worried/shaken/panicked rings. Routed/stunned flags
also drive ROUT / STUNNED / STUNROUT. `0xA772B0` is the 3D model's under-fire
tint, not part of the label.

**Veterancy.** No label code path was found. The NDF field `LevelDisplayInLabel`
exists on `TModernWarfareExperienceLevelDescriptor`, but nothing reads it.

### Label module descriptor

`TWargameLabelModuleDescriptor`:

| Offset | Field |
|---|---|
| `+0x18` | DisplayDescriptor |
| `+0x1C` | IsAltitudeDependent |
| `+0x1D` | IsSupply |
| `+0x1E` | IsBuilding |
| `+0x1F` | IsTransporter |
| `+0x20` | IsCommandementUnit |
| `+0x21` | IsPlane |
| `+0x24` | Texture |
| `+0x28` | CompanyName |
| `+0x30` | HintToken |
| `+0x38` / `+0x3C` | NATOTexture / RTSTexture |
| `+0x40` / `+0x44` | Unidentified NATO / Unidentified RTS |
| `+0x48` | NATOTextureName (48 icon families: `LabelIcons/RTS/*.png`, `LabelIcons/NATO/*.png`) |

## NDF resources

- `components.ndfbin` #2202, `TGfxDescriptorCompanyInfoLabel`. Textures:
  Target, TargetLoading, fuel, Missile, Bullets, Shell, Life, Stress, Gauge, the
  `*_supply` refill variants, supply, critical, rout, evacuation. Stress is
  probably the panic square (inferred).
- #2205 / #2206, `TModernWarfareLabelTransformation`: PreTranslate `0,-12,0`;
  PostTranslate z 8000 (12000 in districts); RefResolution 1920.
- #2229, `TUIWargame2InGameLabelResource`: FadeTime 0.5; composition
  PreTranslate / FaceCam / FakePerspective.

## Options

`Option.ini` `[gui_hud]`, defined in `gameoptionsinterface.ndfbin`:

| Option | Values |
|---|---|
| IconType | 0 RTS, 1 NATO |
| LabelsStyle | 1 ALB (default), 2 EE, 0 Custom |
| LabelsSize | 0–5, Min..XL, default 3 |
| LabelsVerticalMargin | 0–5, default 3 |
| DisplayIconsInLabels | Default true. Forced off when size or margin is 0. |
| LabelsMerging | 0 Strong, 1 Normal, 2 Soft, 3 Never |
| UnitsPerCompany | 0 Blocks, 1 Text |

The ALB preset is size 3, margin 3, icons on, merging 1, blocks. The EE preset
is size 2, margin 0, icons off, merging 3, text. `NbLinesInMultipleSelection`
and `LabelsSizeInMultipleSelection` affect only the multi-selection panel.

**What LabelsSize and the margin do (static, 2026-12-29).** `0x11BC360` turns LabelsSize (getter `0x12060D0`) into a
factor f at `0x204DBE0`: 0.8, 0.9, 1, 1.15, 1.3, 1.5. LabelsVerticalMargin (getter `0x12060B0`) gives m = 6, 8, 10, 12,
14, 16. The plate is f × (26 + m) × HUD scale tall: 43.7 px at the defaults, as logged in label runs 2 and 3. Icons are
f × 26. Label text, crit lines included, is style text size 0 (17) × f × HUD scale (`0x11B797E`), without the margin.
The aiming icon is measured at its texture's own size at every setting (`0x11BF370`) and sits 1 px off the plate.
DisplayIconsInLabels = 0 only clears the full label's icon texture (`0x1205AF0`, `0x11BC7D0`); its draw still runs.

## Stun timing (sim)

All fields below are on the damage module.

- `+0x1A0` accumulated stun damage. It regenerates by descriptor `+0x40` per
  tick, and the unit is stunned when it reaches descriptor `+0x44`
  (`StunDamagesToGetStunned`, `0xC9FD4D`).
- On stun, `+0x1CC` is set to the current time (`0xC9FD96`), and `0xC9EFF0`
  sets the flag `+0x1C7`.
- The unstun check is in `0xCA0620`: `now - [+0x1CC] >= duration` clears the
  stun damage and calls `0xC9EFF0(0)`.
- The duration is 10.0 s (`0x193E048`) by default. Unit kind `[[u+0xDC]+0xFC]`
  (via `0xA72D10`) selects other values: kind 1 uses int `[G+0x48]`, kinds 3
  and 4 use int `[G+0x34]`. G = `[0x2026C0C]`, the global gameplay constants.
  The NDF name of G hasn't been found; kinds 3/4 may be helicopters (string
  `UnitHelicoEndStunned`).
- Remaining stun = duration − (now − start). The label itself receives only the
  stunned flag, so a timer needs a lookup from each label to its units' damage
  modules (`panel_status.h` already reads `+0x1C7` for the selected unit).

## Redesign (user decisions, 2026-11-14)

- **Unchanged:** the plate, team tint, vanilla unit icon (texture), stack blocks
  and name. Plane evacuation text, repair cost and unidentified contacts keep
  vanilla behaviour.
- **Morale ring:** replaces the plate edge. Worried: 1 px green `#7FFF75`
  (`GP_TEXT_12`). Shaken: 2 px orange `#FFA845` (`GP_TEXT_3`). Panicked: 3 px
  red `#FF5454` (`GP_TEXT_6`). Calm gets no ring. Shown on enemies too: the vanilla unit panel shows identified
  enemies' morale state. The panic square is dropped. The state is read directly
  from `L+0x9C`, as in the field map above.
- **Status tiles:** half-height tiles right of the plate, drawn only when
  something is wrong. The top row holds shells, missiles, then bullets;
  the bottom row holds repair, fuel, then supply. Tiles are packed
  left with no gaps. Black glyphs on white mean low; yellow `#CDD700` (`GP_BLOCK_30`)
  means being resupplied (color correction, 2026-11-14). No pulsing.
- **Lock-on tile** (user design "Lock-on tile", 2026-11-18,
  https://claude.ai/artifact/4dCmLNswbGfMN9awweJGFo; replaces the aim bar): a
  17 × 17 design-px tile 4 px left of the plate, centred on its height. On
  plates below the default 43.7 px it shrinks half as fast as the plate and
  its gap closes faster, down to the halo's width (`ut_tile_slot`; user,
  2026-12-29: too small and too far away at small label sizes). Dark
  tile, white ring filling clockwise from 12 o'clock while aiming, four
  crosshair ticks. Locked: white tile, dark ring, ticks and centre dot. It
  stays full until a new target (the vanilla aiming icon's own behaviour, so we
  reuse its data); nothing is drawn before the first aim. The user's sequence
  (2026-11-18): the first shot flashes white for 0.4 s (full opacity, 2 px
  halo; 0.4 s chosen on the design's test bench), then dims to 45 %; while the
  unit keeps firing it blinks 0.4 s flash / 0.4 s dim on its own clock; when
  the salvo is spent the dimmed tile fills from the bottom over the salvo
  reload, then is full white until the next shot; a new target starts over.
  The unit icon never changes. This supersedes the earlier "no shot flash"
  decision, which was about flashing the icon. Refill driver = salvo reload
  timer (user's choice over resupply). Data: the label's per-tick record
  writer calls `0xBFDF20(units, &id, rec, &flag)` per unit; the map entry is
  the sim weapon manager M, `M+0x20` its turrets T, `0x5BA420` = `T+0x1B4`,
  T's UI copy (`0xD8FD20`: +0 state, +4 active weapon index, +8 aim, +0xC
  reload, +0x14 flags, bit 7 engaged); the first engaged turret with an
  active weapon sets the flag and fills rec+0x10..+0x1E (so `L+0x10C` aim and
  `L+0x110` reload, ints 0..100; vanilla's ring is min of the two). Hooks on
  it and `0xC017C0` read that turret's active weapon `[T+0x80]`: last shot
  `W+0x30` (a shot) and its stock's salvo reload. Ammo-fraction drops in
  `L+0xF8` also count as shots. Untested in game; `wgmod.log` counts shots
  and reloads every 10 s.
  First in-game test (2026-11-18) found three bugs, all from reading the
  game's ring and the active weapon's clock (static RE of the causes):
  - Ring ended early: the sim calls the aim done once `now + 0.18 > end`
    (`0xD8DD8D`, constant `0x19BECE0`), on a 0.2 s tick, and fires on that
    same tick (`0xD8DF29` calls the fire loop right after the state machine),
    so up to 0.18 s of a ~1 s aim was cut, and the game's value is
    truncated in 0.2 s steps (`0xD8FDFD`).
  - First shot missed: the last-shot clock only counted a change from a
    known value.
  - Reload never filled: a spent salvo sends the turret back to state 1
    (`0xD8B3E0`, stock state 1 = `0xCE1F50`) and it re-aims the same target;
    the game's ring (`0x11CC07C`) is min(aim, reload) while the salvo is spent
    (rec `+0x1E`) or the state is 0..2, and `0xBFDF20` writes aim 0 unless the
    UI flag bit 2 (states 2..6) is set. The tile took each dip below 1 for a
    new target. The reload start could also be recomputed as "now" every tick.
  Rebuilt (2026-11-18): the record now carries the turret's target handle
  `T+0x120` (entity handle, -1 none; `0xD891F1`), state `T+0x84`, aim clock
  `T+0x2C`/`T+0x28` (`0xD8DD5D`), the rounds in its weapons' stocks
  (`T+0x20`, 0x70 bytes each, count `T+0x24`; reserve + loaded, so a guided
  launch counts) and the salvo reload of the latest-fired weapon (max
  `W+0x30` over weapons sharing its stock). The pure state machine is
  `ut_aim_step` in `unit_tiles.h` (host scenarios in `tests/label-tile.c`):
  only a new target handle restarts; the ring follows the clock smoothly
  and a shot before its end waits for it (at most 0.3 s); the reload's first
  seen start is latched. Engaged = `T+0x88` (target / weapon eligibility,
  `0xD8961F` -> UI flag bit 7 at `0xD9014F`), with no stock gate. `0xBFDF20`
  record bytes: `+0xC` state, `+0x10` active weapon index, `+0x14` aim (if
  flag bit 2), `+0x18` reload (if bit 1), `+0x1C` bit 5, `+0x1D` engaged
  (vanilla hides its aiming icon without it), `+0x1E` salvo spent.
  Follow-up salvos (user, 2026-11-18): the fill shows the longer of the salvo
  reload and the re-aim. A spent salvo always sends the turret to state 1,
  which re-aims at once (no stock gate) for the full aim time (`0xD89CF0`:
  state 1 = TempsDeVisee `A+0x58` x modifier `0xCE0F20`; state 0, a fresh
  target, takes a random part of it); the next salvo fires only when both
  are done. Fill end = max(reload end, aim end); an aim not started yet is
  estimated as now + the active weapon's `A+0x58`; when the end moves, the
  rest of the fill is stretched from its current level (never steps back).
  A shot before the fill ends (the aim's 0.18 s early end) waits for it.
  Unidentified units (user, 2026-11-18): the tile shows, but never the
  reload or its end; it stays dimmed between shots.
  Reload removed (user, 2026-11-18): in game the tile was only ever fully
  dimmed or flashing, the fill never showed, and the user judged it too
  noisy anyway. The tile no longer shows the salvo reload at all (record
  and fill code gone): after the first shot it stays dimmed between shots,
  flashing on each, until a new target. The reload RE above stays for
  reference. `L+0x1CC` is the
  identification state: setter `0x11CD5F0`, event 5 -> `0x11B97A0` copies it
  to the unit icon's `+0xD0`, and `0x11BC7D0` shows the real icon only when it
  is 2 (otherwise the unidentified texture).
- **Crits:** vanilla's crit list, drawn as one line of short words joined
  with " · ", orange for crits that only hamper the unit and red for the rest
  (2026-12-12; see "Crit entries" above). Each effect class gets one word: SLOW, TURRET, BLIND, -ACC,
  JAM, -STAB, -FUEL, LEAK, -AMMO, -ID, -HANDL, DSBLD, +DMG, DEAD, and
  IMMOB for a speed crit that stops the vehicle outright (added 2026-11-16
  after a tester saw "Stuck in the mud" shown as SLOW). Timed crits show
  their seconds left after the word, e.g. "SLOW 41s · IMMOB 23s"
  (2026-11-16, reverses the original "timed crits dropped").
  Aircraft evacuation keeps its separate text; unknown effects use CRIT.
  They replace the names on labels only; editing the localisation would also
  rename them in the unit panel.
- **Stun:** the hatched timer (`Stun` artboard, option B). White diagonal stripes
  at 135°, about 34 % alpha, cover the plate behind its contents. They are
  anchored left, with width = remaining fraction, so they shrink right to left.
  This replaces the vanilla STUNNED text. The user granted an exception to the
  no-extra-information rule here, because stuns almost always last the same
  time.
- **Merged labels and stacks** show the worst unit: worst morale, longest stun
  left, and that unit's tiles.
- **Colours** come from the game palette (`src/lib/game_palette.h`). The old
  `morale_tint` (removed) used `GP_BLOCK_30` yellow for worried, unlike the
  panel; the new labels supersede it.

## Implementation status

The implementation keeps the vanilla label objects for projection, size, merging,
fade, culling and clicks, replacing their status elements. The
[HUD README](../wgmod/README.md#label-redesign-test-build) lists the patch sites.

- Plate hooks draw stun stripes before child contents and add morale rings from `L+0x9C`.
- The native feedback list drives packed glyph tiles; native aiming-icon state drives the lock-on tile.
- A simulation hook maps active crit keys to effect classes for the short-word crit line.
- Damage-record hooks carry the longest remaining stun into a copied label timer.
- Label destruction clears the K-to-L and element-to-K caches. Startup regressions cover cache reuse.

Plate snapping (2026-11-18, built, untested in game): the plate rectangle arrives at fractional screen pixels, so each edge rounded on its own and the morale ring (and vanilla plate) changed width by a pixel as units moved. With `redesign=1` the plate wrapper passes vanilla `0x11B7170` and our parts a snapped rectangle (`ut_plate_snap`: whole-pixel size, corners a quarter pixel past a boundary so coverage is the same whether pixel centres sit at n or n + 0.5). Vanilla's own edge (`0x1167900`) is also unsnapped, thickness = style scale and half of it.

Native validation still needs to check tile symbols, stripe layering, crit words and stun timing
across full/merged labels, zoom levels and own/allied/enemy selections. The diagnostics in
`wgmod.log` count rendered elements and missing label mappings every ten seconds.

### Original implementation plan (historical)

Status (2026-11-14, later): steps 3–5 **built, not yet seen in game** (`[labels] redesign=1`, `labels.h` "Redesign";
the README table lists every patch). Tiles keep vanilla's "low" meaning (user, after run 4).

Status (2026-11-14): step 1 **confirmed in game**. Shapes queued from the TUnitIcon draw follow the labels
(pan, zoom, fade) on full and merged labels, and draw on top of the plate. The frame uses the rectangle passed to
the plate draw `0x11B7170`. Cost is about 0.2–0.3 us per label. Step 2 (logger) runs; first reading: `L+0xF8` and
`L+0x118` are two copies of one 0x20-byte record (aim setter `0x11CBF20` gets `L+0xF8`), whose `+0x18` (`L+0x110`)
runs 0..100 (aim or reload progress, to confirm). Logs: `tools/wgmod/build/label-run{1,2,3}.log` (not in git).
The later run 4 field map above resolves the feedback and morale fields.

1. **Prove the draw context.** Hook the container draw (`0x11BE7F0`, and
   `0x11BDFE0` for merged labels). From inside it, emit one test rectangle with
   the batched rectangle renderer (`panel.h`, context transform `0x96DDF0`).
   Check that it follows the label's 3D placement, fade and draw order.
   Fallback: screen space, but world labels draw over the HUD panel, so
   screen-space parts could end up over HUD panels.
2. **Logger.** A `dump=1`-style log of the applied L fields, to confirm the
   inferred ones: aim state `+0xF8`, the refill and out-of-ammo slot meanings
   (events `0x13`–`0x15`), and the crit list entry layout.
3. **Hide vanilla elements:** status squares, aiming icon, crit list,
   STUNNED/ROUT text.
4. **Draw** the morale ring and aim bar (label data only; now the lock-on tile), then the status
   tiles, then the crit line using the wgmod font.
5. **Stun timer:** label → units → damage module lookup; take the longest
   remaining stun. Add a slanted-quad variant to `pb_write` (about 15 quads per
   stunned label); stripes are clipped at the timer's right edge.

The `pb_write` variant only needs the top two corners shifted by the slant.
Cache each label's layout until its dirty bits change (hook `0x9B4930`).
Estimated cost: 0.3–0.6 ms per frame for 200 labels. The panel already batches
about 3,500 rectangles in 0.1–0.17 ms.

## Original research questions (historical)

The implementation now draws its own tile glyphs, places stripes before the icon/name,
reads the native feedback list and maps crit keys through active effect classes. The questions
below record the original investigation; they are not a list of missing implementation work.

- **Status tile symbols.** Either reuse vanilla's square textures moved into the
  new layout (likely stuck in vanilla's tan unless the colour hook works), or
  draw our own simple symbols in the spec's colours.
- **Stripe layering.** If our drawing can only go on top of vanilla's, the
  stripes would cross the icon and name. The plan is to leave a gap at the icon
  tile.
- **Untraced:** which fields drive each "out of" square and the panic square;
  the crit id → token mapping; events `0x22..0x25`; ally, enemy and other plate
  tints; the "(13)" in a seen label "JIKSA-HWAGI-BAN (13)" (part of the name, or
  added by the label?).

**Status slot and crit line (static, 2026-11-18).** `K+0xDC` is built as a TTextElement of kind `0xC`
(`0x11B1D64`) under the full label `[K+0xB8]`, like the crit list `K+0xE0`. Event `0xF` (`0x11BB156`) puts the
evacuation token in the same element, sets its kind to `0xE` and locks it (`+0x199`) against the stun/rout events.
The evacuation reason is the applied field `L+0x1B4` (pending `+0x1B8`), pushed by `0x9B4E7B`; `0x11B6650` maps
1 `EVAC_BINGO`, 2 `EVAC_WINCH`, 3 `EVAC_CRITI`, 4 `EVAC_ORDER`, anything else shows nothing. Merged labels hide
`[K+0xB8]` and show the compact set `[K+0xE4]` (`0x11BE748`), which has no crit list. Child draws skip elements
whose `+0x26` bit 0 is clear (`0x10C4BD9`). The redesign draws the crit line from the plate wrapper while
`[K+0xB8]` is visible: routed labels lead with ROUT / STUNROUT, and an evacuation reason replaces the whole line with
one white word (BINGO, WINCHESTER, CRIT, EVAC; user decision 2026-11-18).

**Merged label layout (static, 2026-11-18).** The aggregate draw `0x11BDFE0` splits the group rectangle into equal
slots in one row (each plate the full row height), sets the compact set `[K+0xE4]`'s rectangle (`+0x68`) to the slot and
draws the plate there, so the compact elements are laid out on the plate rectangle. The compact set (built
`0x11B202D..0x11B23A7`): `[E4+0x64]` holds TCompanyCount `K+0xEC` and TUnitIcon `K+0xE8`; directly under E4 are the
TTextElements `K+0xFC` (kind 3, unit name, set with `K+0xC0` by `0x11B97E0`) and `K+0x100` (kind 4, owner player
name, set with `K+0xD8` by `0x11B9BB0`, event 2), TAimingIcon `K+0xF0`, and TCriticalIcons `K+0xF4` (kind `0xC`,
texture desc `+0x8C`, shown by event `0xD` = stun / rout, hidden by `0xE`) and `K+0xF8` (kind `0xD`, MinorCritTexture
`+0x88`, shown when a crit line is added). Layout params (via `0x5CB300`): the aiming icon, text kinds 3 / 4 / `0xC` /
`0xE` and crit icon `0xC` all use anchors (0.5, 1) / (0.5, 1) with offset (0, −1): centred above the plate (crit icon
`0xC` with `+0xC` = −2, slightly higher). Crit icon `0xD` uses (0.5, 0) / (0.5, 0), offset (0, +1), `+0xC` = +2:
below. The names show while event 7 (`K+0x14B` from model `+0xF8`, fed by the label module's handle list `+0x5C` ->
`+0x16C`, `0x9B4F20`; inferred: mouse-over) is set on exactly one unit of the group (two or more: hidden for all,
`K+0x14C`). The redesign draws the merged lock tile in the aiming icon's spot and, with stun stripes, skips crit icon
kind `0xC` (user decision 2026-11-18).

**Rout has no timer (static, 2026-11-18).** The routed flag (damage module `+0x1C6`) is written only by
`0xC9EDA0(bool)`, reached through `0xC584E0` from a behaviour state machine: enter actions `0xBE5070` / `0xBE6080`
set it, exit actions `0xBE5200` / `0xBE6200` clear it (registered at `0xBE70C9` / `0xBE74E4` with other actions).
No stored end time, so the redesign shows ROUT and STUNROUT as red stripes at full width for the whole rout, user
decision 2026-11-18; the ROUT / STUNROUT words stay on the crit line only with `stun_stripes=0`.
