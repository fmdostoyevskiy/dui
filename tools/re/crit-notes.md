# Critical hits: chance, damage, sides, effect rolls and terrain crits

Static analysis of `WarGame3.exe` build 131544, 2026-12-15. Addresses are preferred executable virtual addresses.
Data comes from `pc\ndf\patchable\gfx\everything.ndfbin` and `gdconstanteoriginal.ndfbin` in
`131544/NDF_Win.dat`. Crit names come from `48574/ZZ_Win.dat::pc\localisation\us\localisation\interface_ingame.dic`,
the newest English dictionary in the install. No native playtest was performed. See `label-notes.md` ("Crit entries")
for how the label shows active crits.

## Summary

- A crit can only come from aimed (direct) fire. The shot's hit roll also decides the crit.
- On a shot that lands, the crit chance is the shooter's veterancy factor: 5 / 7 / 10 / 15 / 20 %. Very low hit
  chances are the exception (see "Chance per landed shot").
- Every crit changes the damage. AP fire loses armour levels on the side that was hit; any other weapon does ×1.5
  damage.
- A d10 then picks an effect from the target's table for that side. Every effect whose range holds the roll fires,
  and some rolls do nothing.
- Moving vehicles can also get terrain crits, rolled on a timer in some terrains.

## The hit roll gives the crit chance

`TModernWarfareHitRollRule` (vtable `0x19B4808`, registration `0xC880A0`): `+0xC` HitProbability, `+0x10`
HitProbabilityWhileMoving, `+0x14` MinimalHitProbability (0.05 on all rules), `+0x18` MinimalCritProbability
(0.01 on all but one test indirect weapon, which never uses this roll). Ammunition holds the rule at `+0xCC`.

The roll:

- Slot 10 (`0xC889E0`) zeroes the 0x20-byte result. It draws `u` from the sim RNG `0xBB19B0` (uniform [0,1)) and
  stores `u` at result `+0`. Then it calls slot 11.
- Slot 11 (`0xC8F700`) computes the hit chance:
  - base accuracy, stationary or moving by the shooter's movement state;
  - capped by the shooter's accuracy caps at `+0xA8` / `+0xAC` (set by LimitPrecision, below), the `+0xA8` cap for
    WeaponCursorType 6;
  - then the modifier pipeline;
  - floored at MinimalHitProbability.
- It stores the result at `+4`.
- It then computes the crit chance:

```
critP = max(hitP × ExperienceLevel.MargeDeReussite_Critique, MinimalCritProbability) × shooter[+0xB0]
```

- It stores `critP` at `+8`.
- If the settings flag `+0x3F` is set, it writes −1 instead (`0xC8FB84`). That flag is NDF `NoCrit`, and the script
  getter `CriticFromHitDisabled` (`0x9EA488`) reads it.
- The experience descriptor comes from `0xC9BE20` for the **shooter** (the same argument as the cap object).
  `MargeDeReussite_Critique` is at `+0x64` (registration `0xC9DC94`).

| Level | NDF name | In game | MargeDeReussite_Critique |
|---|---|---|---|
| −1 | Fatigue_1 | (exhausted) | 0.05 |
| 0 | Bleu | Rookie | 0.05 |
| 1 | Regular | Trained | 0.07 |
| 2 | Veteran | Hardened | 0.10 |
| 3 | Crack | Veteran | 0.15 |
| 4 | Elite | Elite | 0.20 |

In-game names are matched by level number, not checked against the localised rank text.

Shooter `+0xB0` is a crit multiplier:

- It starts at 1.0 (`0xA69F8F`).
- The modifier setter `0xA76D70` sets it as type 6. Its only caller is the mission-script binding `SetSortilegeOn`
  (`0x9DA400`, format `BE|f`).
- `0xA76B30` (SetSortilegeOff) resets it.
- It is therefore 1 in normal play.

The fire path `0xC9A980` uses the hit roll only for direct fire. For ProjectileType 1 and 2 (indirect), it takes
`0xC9AB09`, which leaves the shot struct zeroed by `0xC79C10`.

## Hit and crit share one roll

`0xCE1ABF` (shot struct in `ebx`):

- The shot hits when the rolled flag `+0x2C` is set and `u ≤ hitP`.
- The crit margin is `critP − u` when `u ≤ critP`, otherwise −1.0 (`0x1932748`).
- The margin travels with the shot and lands in the damage record at `+0x54`.

`hitP ≥ 0.05 > 0.01`, so `critP ≤ hitP` with the stock multiplier. A crit is therefore always a hit.

### Chance per landed shot

Given a hit, `u` is uniform on `[0, hitP]`, so

```
P(crit | landed) = critP / hitP = veterancy factor   (when hitP × factor ≥ 0.01)
                 = 0.01 / hitP                       (otherwise)
```

Accuracy, range, suppression and movement cancel out. For example, a Veteran (0.15) at 60 % hit chance hits on
`u ≤ 0.60` and crits on `u ≤ 0.09`, and 0.09 / 0.60 = 15 %.

The 1 % floor takes over below hit chance 20 % (Rookie), 14.3 % (Trained), 10 % (Hardened), 6.7 % (Veteran) or 5 %
(Elite). At the 5 % minimum hit chance, every level crits on 20 % of landed shots. Per shot fired, the crit chance
is `critP` itself.

## When a crit is applied

The damage module's record loop `0xC95040` walks the damage records at module `+0x15C` (0x15C bytes each). It calls
the crit-effect entry `0xC4DE60` (thunk to TModernWarfareDamageModule slot 39, `0xC94F30`) when all of these hold:

- the record's target `+4` is this unit, i.e. the shot hit the unit it was aimed at;
- the margin `+0x54` is ≥ 0;
- the record's shot `+8` differs from the previous record's, so it fires at most once per shot.

The side passed is the record's `+0x6C`. Slot 39 forwards it to the crit module `0xC53270`. That function runs only
when descriptor `+0x84` bit 0 is set ("has hit effects"), then rolls the d10 on list `desc + 0x18 + 16 × side`.

## What every crit does to damage

`0xCFA120` builds the damage. The damage family is ammo `Arme` (`+0xE8`), possibly adjusted for range when
`EfficaciteSelonPortee` is set. The armour is the target's runtime armour for that side (`0xDA3A20` → module
`+0x21C + 4 × side`, raw BaseBlindage, displayed = raw − 4). A crit is a record with `+4` = target and margin ≥ 0:

- **Arme 5..64** (`0xCFA258`): these are all AP weapons; stock AP families run 5..64.
  - If raw armour > 3, it drops by `int(margin / CritMarginForArmorReduction + 1)` levels, with a floor of raw 3,
    one step under displayed 0.
  - In practice this is one level. It reaches two only when `critP > 0.1`.
- **Any other family** (1 small arms, 3 HE, 4): damage × `CritDefaulDamagetMultiplier`.
- When the damage-type argument `+0x1C` is 1, the family is forced to 4, so the ×1.5 rule applies. Which damage
  type that is was not identified.

`TModernWarfareTunableConstante` (`gdconstanteoriginal.ndfbin`, registration `0xCC1500`, post-load `0xCBA1C0`):

| Field | Offset | Value | Copied to |
|---|---|---|---|
| CritMarginForArmorReduction | `+0xA8` | 0.1 | `0x203DD0C` |
| CritDefaulDamagetMultiplier | `+0xAC` | 1.5 | `0x203DD10` |
| FrontSideAngleInDeg | `+0xB0` | 90 | `0x1DA7C50` (computed from the half angle) |
| RearSideAngleInDeg | `+0xB4` | 90 | `0x1DA7C54` (computed from the half angle) |

## Side

`0xC842C0` → `0xC83FD0` (pure classifier `0xC84320`) returns:

| Side | When |
|---|---|
| 1 Front | incoming direction within ±45° of the hull front (half of FrontSideAngleInDeg) |
| 3 Rear | within ±45° of the hull rear |
| 2 Sides | the two 90° arcs between them |
| 4 Top | IsSubAmmunition ammo (`+0xF9`), some indirect-fire cases (`+0xF1` TirIndirect with `0xC2CE70`), and a unit state test (`+0x50` bit 0) |

Units with flag `0x10` or `0x400` at `+0x60` (via `0xA94230`) always count as Front. Those flags were not identified.

The crit module descriptor lists (registration `0xC551C0`): `+0x18` EffectsOnDefault, `+0x28` EffectsOnFront,
`+0x38` EffectsOnSides, `+0x48` EffectsOnRear, `+0x58` EffectsOnTop, `+0x68` EffectsFromTerrain. `+0x78` Bounds is a
map (min 1, max 10) and `+0x80` is TerrainCriticalEffectTimer. No stock module fills Default or Top, so top hits and
side 0 roll nothing.

## d10 effect roll

`0xC52A20(out, list, u)`:

- The roll is `int(Bmin + (Bmax − Bmin + 1) × u)`. With Bounds 1..10, that is uniform 1–10.
- It collects **every** effect whose `Roll` range (effect `+0xC..+0x10`) holds the roll, so overlaps stack.
- Each collected effect goes to `0xC4CCE0`, with the current time from `0xBB04D0`. The expiry is now + TimeOut, with
  no random duration.

Effect fields (registration `0xC55180..0xC55580`):

| Field | Offset | Notes |
|---|---|---|
| Roll | `+0xC` | |
| Token | `+0x18` | |
| TimeOut | `+0x28` | |
| Second field | `+0x2C` | Multiplier, Limitation, MaxRange or LossRatio |
| LimitOnMG | `+0x30` | LimitPrecision only |
| Damages | `+0x28` | AddDamages |
| LossRatio | `+0x28` | RemoveAmmo |

The constructor `0xC53F90` zeroes Multiplier. Effects without TimeOut are instant.

| Class | Effect |
|---|---|
| ReduceSpeed | speed × Multiplier; unset (0) means immobilised |
| ReduceRotation | rotation × Multiplier |
| LimitPrecision | `0xC5B3C0`: caps shooter `+0xAC` (non-MG weapons) or, with LimitOnMG, `+0xA8` (WeaponCursorType 6), at Limitation |
| LimitVision | `0xC5B410`: caps the vision module (`[201E6A0]+0xB4`) `+0x2C` at MaxRange. 6000 engine units ≈ 80 m (74.3 units/m, cf. PorteeMaximale 169000 = 2275 m) |
| ReduceIdentification | identification; Multiplier never set (0) |
| DisableShoot | can't fire (weapon `+0x69`, see `weapon-firing-notes.md`) |
| DisableShootInMotion | can't fire on the move (weapon `+0x68`) |
| LoseFuel | loses fuel by LossRatio; whether a timed loss drains gradually was not checked |
| IncreaseFuelConsumption | fuel use × Multiplier |
| RemoveAmmo | ammo × (1 − LossRatio) |
| AddDamages | + Damages HP (ground units have 10) |
| ReduceHelicoManiability | manoeuvrability × Multiplier |
| Disrupt | damage flag `+0x1D1`, blocks firing (DISABLED) |
| DieDieDie | destroys the unit |
| EvacuateAirplane | forced evacuation |

### Hit tables

Modules: ToutTerrain `#34411`, Chenilles (tracked) `#34437`, Roues (wheeled) `#35338`, BoatMedium `#43388`,
BoatSmall `#43401`, BoatHeavy `#43434`, Helico `#43694`, Airplane `#45192`. Infanterie `#34537` has no lists, so
infantry get no effects but still take the damage change. "+" marks effects that fire together on one roll.

**Ground vehicles** (ToutTerrain, Chenilles and Roues have identical hit tables):

| Side | d10 | % | Crit | Effect |
|---|---|---|---|---|
| Front | 1–4 | 40 | — | nothing |
| | 5 | 10 | Optical failure | ReduceIdentification + LimitVision (~80 m), 120 s |
| | 6–7 | 20 | Stabilization malfunctioning | can't fire on the move, 120 s |
| | 8–9 | 20 | Firing computer reset | accuracy cap 5 %, 60 s |
| | 10 | 10 | Weapons jammed | can't fire, 60 s |
| Sides | 1–3 | 30 | — | nothing |
| | 4–6 | 30 | Track / transaxial hit | speed ×0.5 + rotation ×0.5, 60 s |
| | 7–8 | 20 | Fuel leak | LoseFuel 0.25, 60 s |
| | 9 | 10 | Lost track / transaxial broke | immobilised, 60 s |
| | 10 | 10 | Ammo internal explosion | all ammo lost + 2 damage |
| Rear | 1–2 | 20 | — | nothing |
| | 3–5 | 30 | Gearbox hit | speed ×0.25, 120 s |
| | 6–7 | 20 | Major fuel leak | LoseFuel 0.5, 60 s |
| | 8–9 | 20 | Engine stall | immobilised, 120 s |
| | 10 | 10 | Fuel tank explosion | all fuel lost + 1 damage |

**Helicopters:**

| Side | d10 | % | Crit | Effect |
|---|---|---|---|---|
| Front | 1–4 | 40 | — | nothing |
| | 5–6 | 20 | Targeting system hit | accuracy cap 5 % on all weapons (two LimitPrecision, one LimitOnMG), 60 s |
| | 7–9 | 30 | Ammo box hit | half the ammo lost |
| | 10 | 10 | Fire control malfunctioning | can't fire, 60 s |
| Sides | 1–3 | 30 | — | nothing |
| | 4–6 | 30 | Transaxial hit | speed ×0.5, 60 s |
| | 7–9 | 30 | Fuel leak | LoseFuel 0.25, 60 s |
| | 10 | 10 | Turbine failure | all fuel lost + 2 damage |
| Rear | 1–2 | 20 | — | nothing |
| | 3–6 | 40 | Collective malfunctioning | manoeuvrability ×0.25, 60 s |
| | 7–9 | 30 | Tail rotor damage | Disrupt, 10 s |
| | 10 | 10 | Tail rotor destroy | destroyed |

**Aircraft:**

| Side | d10 | % | Crit | Effect |
|---|---|---|---|---|
| Front | 1–3 | 30 | Radar malfunctioning | ReduceIdentification, 10 s |
| | 4–5 | 20 | (no token) | LimitVision ~80 m, 10 s |
| | 6–7 | 20 | Kerosene leak | LoseFuel 0.5, 10 s |
| | 8–10 | 30 | HUD failure | accuracy cap 5 %, 20 s |
| Sides | 1 | 10 | — | nothing |
| | 2–6 | 50 | Kerosene leak | LoseFuel 0.5, 10 s |
| | 7–9 | 30 | Turbine failure | forced evacuation |
| | 10 | 10 | Critical incendiary | +2 damage |
| Rear | 1 | 10 | — | nothing |
| | 2–4 | 30 | Radar malfunctioning | ReduceIdentification, 10 s |
| | 5–7 | 30 | Kerosene leak | LoseFuel 0.5, 10 s |
| | 8–9 | 20 | Turbine failure | forced evacuation |
| | 10 | 10 | Critical incendiary | +2 damage |

**Boats** (BoatMedium and BoatHeavy are identical; BoatSmall where it differs):

| Side | d10 | % | Medium / Heavy | Small |
|---|---|---|---|---|
| Front | 1–3 | 30 | nothing | nothing |
| | 4 | 10 | Officers injured on bridge: speed ×0.5, 30 s | same, 60 s |
| | 5 | 10 | Radar operator killed: LimitVision, 60 s | Smoke on bridge: LimitVision, 20 s |
| | 6 | 10 | Fire in arms room: can't fire, 15 s | Turret crew unconscious: can't fire, 30 s |
| | 7 | 10 | Weapon operator injured: accuracy cap 5 %, 30 s | Turret crew injured: same |
| | 8–9 | 20 | Water ingress: speed ×0.5, 15 s | Small water ingress: same |
| | 10 | 10 | Explosion in ammo room: +25 damage + 25 % ammo lost | Ammo box explosion: +5 damage + 25 % ammo lost |
| Sides | 1–2 | 20 | nothing | nothing |
| | 3 | 10 | Radar antenna crippled: LimitVision, 20 s | Spotter crew stunned: same |
| | 4 | 10 | Weapon system reboot: can't fire, 60 s | Turret crew losses: can't fire, 10 s |
| | 5 | 10 | Weapon officer down: accuracy cap 15 %, 60 s | same |
| | 6–8 | 30 | Water ingress: speed ×0.5, 45 s | same, 60 s |
| | 9 | 10 | Explosion in ammo room: +50 damage + 25 % ammo lost | Ammo box explosion: +5 damage + 25 % ammo lost |
| | 10 | 10 | Captain killed on bridge: speed ×0.1, 60 s | same |
| Rear | 1–4 | 40 | nothing | nothing |
| | 5 | 10 | Panic in engine room: speed ×0.9, 20 s | Engine stall: speed ×0.9, 30 s |
| | 6–9 | 40 | Propeller hit: speed ×0.5, 45 s | same, ×0.25, 80 s |
| | 10 | 10 | Fuel tank fire: +50 damage + all fuel lost | Engine fire: +5 damage + all fuel lost |

The chance of a given effect per landed shot is the crit chance per landed shot × its d10 share. For ground
vehicles, the chance of any effect is factor × 60 % (front), 70 % (sides) or 80 % (rear).

## Terrain crits

Crit module tick `0xC5B9B0`:

- It runs only while the unit moves (`0xA73740`, speed `0xB15D20` ≠ 0).
- The current terrain is the movement module's `+0xF0`. A terrain change resets the countdown (`+0x64`) and calls
  `0xC4E820(1)`.
- When the countdown runs out, the game makes one check and the countdown restarts at TerrainCriticalEffectTimer
  (5 s; boats 1 s). The check needs all of these:
  - a terrain is set;
  - descriptor `+0x84` bit 1 is set;
  - settings flag `+0x40` is clear (`CriticFromTerrainDisabled`);
  - `u < TGameplayTerrain.CriticalEffectProbability` (`+0x3C`, registration `0xAB2773`).
- On success, a d10 on EffectsFromTerrain decides the effect.

| Terrain (NDF) | In game | Chance per check |
|---|---|---|
| BocageLourd | Dense hedged farmland | 0.02 |
| ForetDense | Dense forest | 0.02 |
| ForetLegere | Light forest | 0.02 |
| BocageMoyen | Medium hedged farmland | 0.01 |
| ChampFriche | Swamp | 0.01 |

Every other terrain has no terrain crits.

| Module | d10 | % | Crit | Effect |
|---|---|---|---|---|
| Chenilles (tracked) | 1–5 | 50 | Rough ground | fuel use ×2, 30 s |
| | 8–9 | 20 | Track in the mud | speed ×0.5, 15 s |
| | 10 | 10 | Detracked | immobilised, 60 s |
| | 6–7 | 20 | — | nothing |
| Roues (wheeled) | 1–2 | 20 | Rough ground | fuel use ×2, 60 s |
| | 4–5 | 20 | Mud | speed ×0.5, 30 s |
| | 8–10 | 30 | Stuck in the mud | immobilised, 60 s |
| | 3, 6, 7 | 30 | — | nothing |
| ToutTerrain (all-terrain) | 1–4 | 40 | Rough ground | fuel use ×2, 60 s |
| | 6–7 | 20 | Mud | speed ×0.5, 30 s |
| | 9–10 | 20 | Stuck in the mud | immobilised, 30 s |
| | 5, 8 | 20 | — | nothing |

Example: a tank moving through dense forest is detracked with 2 % × 10 % = 0.2 % chance per 5 s check.

## Open questions

- Indirect fire leaves the shot struct zeroed (`u = 0`, `critP = 0`). That would give margin 0, which counts as a
  crit. If such a shot's record names its target unit, artillery fired at a unit would always get the ×1.5 HE bonus
  on it, though Top rolls no effect. Not traced.
- The damage-type argument that forces family 4 (`0xCFA1FD`) and the `+0x60` flags that force Front are unidentified.
- Which units use ToutTerrain versus Roues was not listed. The counts of `CriticalEffectModule` references do not
  map one-to-one to units.
- Whether timed LoseFuel drains gradually, and how ReduceIdentification's zero multiplier plays out, were not checked.
