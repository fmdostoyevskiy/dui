# Artillery flight time tool: specification

Status: design only, not implemented. Target build: 131544.
The open questions below are answered statically in `tools/re/shell-flight-notes.md`. The engine's
model (linear drag, g = −3000, low-arc Newton solve, 1.2x speed escalation) is transcribed in
`tools/re/flight_time.py`; it replaces the provisional `ballistic` form.

## Purpose

Given a ground unit with indirect-fire weapons and a distance, estimate how long its shells take
to fly from the gun to the impact point in game.

The tool covers tube artillery, mortars and rocket artillery (MLRS): every weapon that fires indirect
ammunition, other than a missile. It does not cover aircraft bombs, missiles, direct fire or
death-explosion ammunition.

## Command line

The tool is a new `wgtool` command, so it reuses the existing package and NDF readers.

```sh
tools/wgtool/wgtool flight-time SOURCE UNIT DISTANCE [options]
tools/wgtool/wgtool flight-time SOURCE UNIT --list
```

| Argument | Meaning |
|---|---|
| `SOURCE` | `everything.ndfbin`, loose or `PACKAGE.dat::pc\ndf\patchable\gfx\everything.ndfbin` |
| `UNIT` | Unit `ClassNameForDebug`, with or without the `Unit_` prefix, case-insensitive (`2S19_MstaS`) |
| `DISTANCE` | Gun-to-target horizontal distance. Default unit: displayed metres (see [Units](#units)) |

| Option | Meaning |
|---|---|
| `--units tactical\|rts\|native` | Unit of `DISTANCE`. `tactical` (default) is the metres the game displays |
| `--weapon N` | Only weapon N (turret index . weapon index, both from 0, e.g. `0.1`), as numbered by `--list` |
| `--height DZ` | Target height minus gun height, same unit as `DISTANCE`. Default 0 |
| `--model straight\|ballistic\|table` | Force one flight model; default is the best calibrated one available |
| `--salvo` | Also report the time from the first shot to the impact of the last shell of the salvo |
| `--json` | Machine-readable output |
| `--constants FILE` | Read `gdconstanteoriginal.ndfbin` from a different source. Default: the same package as `SOURCE` |

`--list` prints the unit's indirect weapons with their range bands and speed data, with no time.

Exit status: 0 on success, 1 when the unit or weapon cannot be resolved, 2 on a usage error
(the same as the other commands).

## Resolving the unit's weapons

Path, as observed in build 131544 (e.g. `Unit_152mm_SpGH_Dana`):

```
TUniteAuSolDescriptor                     ClassNameForDebug = Unit_...
  Modules (Map) key "WeaponManager"
    -> TModuleSelector                    Default ->
      TWeaponManagerModuleDescriptor
        TurretDescriptorList[i]           TTurretTwoAxisDescriptor / other turret classes
          MountedWeaponDescriptorList[j]  TMountedWeaponDescriptor
            Ammunition                    -> TAmmunition
```

Rules:

1. Find units by `ClassNameForDebug`. Search for any class that has the property, not only
   `TUniteAuSolDescriptor`. If several match a prefixless or case-folded name, fail and list them.
2. Follow `Modules["WeaponManager"]`. If it is a `TModuleSelector`, use `Default`. When
   `Selection` holds filters that lead to a different weapon manager, print a warning that names
   them. Selecting between them is out of scope for version 1.
3. Walk turrets in list order and weapons in list order. Name each weapon `i.j` (0-based), plus the turret
   `Tag` and the mounted weapon `EffectTag`.
4. Keep an ammunition entry only when it is artillery:
   `TirIndirect == True`, `ProjectileType == 1`, no `MissileDescriptor`.
   In build 131544 all 183 such entries carried by units have `PorteeMinimale` and no
   `FX_tir_tendu`. Flag any entry that breaks this pattern; don't drop it.
5. Do not read `DeathExplosionAmmo`. It hangs directly off the unit, not off the weapon manager,
   so the path above never reaches it.

Fields read per ammunition entry:

| Field | Use |
|---|---|
| `FX_vitesse_de_depart` | Launch speed (native units per second, assumed) |
| `FX_frottement` | Drag coefficient (0.01 for all artillery in 131544) |
| `FX_tir_tendu`, `FX_tir_sans_physic` | Trajectory flags; absent on artillery, reported if present |
| `PorteeMinimale`, `PorteeMaximale` | Range band check |
| `NbTirParSalves`, `TempsEntreDeuxTirs` | `--salvo` timing |
| `DescriptorId`, `Caliber`, `Name` | Identification in output (hashes until a localisation reader exists) |

From the turret: `AngleRotationMaxPitch` and `AngleRotationBasePitch`. These are kept in case
elevation limits turn out to restrict the launch angle (see [Open questions](#open-questions-to-settle-by-reverse-engineering), question 4).

## Units

- Native NDF distances: 26 native = 1 RTS metre (`tools/re/los-notes.md`, "Distance and sampling").
- Displayed (tactical) metres = RTS metres × `MultiplicateurMetreRTSVersDistanceFeedbackTactique`.
  Read this from `gdconstanteoriginal.ndfbin`. It is 0.35 in 131544, so 1 displayed metre ≈ 74.29 native.
  Never hard-code 0.35.
- Check: the conversion maps tank-gun `PorteeMaximale` 169000 to the displayed 2275 m.
  `PorteeMinArmeEstConsidereCommeArtillerie` (169000) is the same value.
- Speed: `FX_vitesse_de_depart` is assumed to be native units per sim second. Question 2 below must
  confirm this. The output shows speeds in native/s and displayed m/s.
- Time: sim seconds at normal game speed. The sim clock runs in 0.2 s ticks (`0xBB04D0`,
  `tools/re/panel-notes.md`). An exact model therefore quantises flight time to 0.2 s.

## Range check

`d_native` is the converted distance. If it lies below `PorteeMinimale` or above
`PorteeMaximale`, the game would not fire. The firing gate at `0xD8944D..0xD8953B` compares
squared distance against both bounds (`tools/re/weapon-firing-notes.md`). The tool marks the weapon
`out of range` and prints no time unless `--model` is given explicitly.

## Flight models

The data alone does not fix the flight time. No gravity constant exists in the NDF files searched
(`everything`, `gdconstanteoriginal`), and the `FX_` prefix may mean the fields only drive the
visual effect. The tool therefore has three models behind one interface:

```
interface FlightModel {
    string Name; bool Calibrated;
    double? Time(AmmoParams a, double dNative, double dzNative);   // null = cannot reach
}
```

### Model `straight`: lower bound, always available

```
t = sqrt(d² + dz²) / v
```

This is a lower bound for a shell moving at the speed in the data. It is the fallback when nothing
else is known, and every result from it is labelled `uncalibrated, lower bound`.

### Model `ballistic`: exact once the engine constants are known

Integrate the engine's own projectile update with its constants and step. Until reverse engineering
supplies those, use this provisional form:

```
state: position p, velocity u;  u0 = v · (cos θ, sin θ) in the vertical plane
each step dt:  u += (g_vec − k · u) · dt     (k = FX_frottement, g_vec = (0, −g))
               p += u · dt
impact: first step where p.z ≤ dz while descending; interpolate linearly inside the step
```

- **Launch angle θ:** solve so that the impact lands at `d`. Bisect on θ within the elevation
  limits. If a high arc and a low arc both reach `d`, use the arc the engine uses (question 4);
  until that is known, report both.
- **Engine parameters:** `g`, `dt`, the drag form (linear, quadratic, or a per-tick factor) and the
  angle rule must all come from the executable. Until then, the model is marked `provisional` and
  its constants come from a `--constants`-style JSON file, not from code.
- **Out-of-reach angles:** if no θ within the elevation limits reaches `d`, return null and say so.
  That result itself shows that the provisional constants are wrong, because the game does fire at
  that distance.

### Model `table`: empirical, preferred once measured

A small checked-in JSON table: for each ammunition (key: `DescriptorId`, falling back to
`(FX_vitesse_de_depart, FX_frottement)`), a list of measured `(distance, time)` pairs. Times
between points come from piecewise-linear interpolation. Times outside the measured span are not
extrapolated; the tool falls back to `ballistic` or `straight`.

Default model order: `table` if the ammunition has an entry, else `ballistic` if it is calibrated,
else `straight`.

## Open questions to settle by reverse engineering

These must be answered in `WarGame3.exe` 131544 before `ballistic` can be calibrated.
Write the findings to a new `tools/re/shell-flight-notes.md`.

1. **Does impact wait for the projectile?** Is damage applied when the simulated shell reaches the
   ground, at fire time, or after a fixed delay? Start at projectile creation `0xCE1830`
   (`ProjectileType` 5 = missile, so follow type 1) and find the projectile's update and impact
   handlers. If damage does not wait for the shell, the tool's answer is the time that delay gives,
   whatever the visual shows.
2. **Field offsets and units.** Find the `TAmmunition` property registration (near `0xC2FC95`,
   which registers `IsFireAndForget`) and get the offsets of `FX_vitesse_de_depart` and
   `FX_frottement`. Then find the code that reads those offsets. Is the speed per second or per
   tick? Does `FX_frottement` scale velocity per step, per second, or with speed squared?
3. **Gravity and step.** Find the gravity constant, the integration step (the 0.2 s sim tick, or a
   finer substep) and the integrator form.
4. **Launch angle.** Is θ fixed, solved for range (high or low arc), or derived from a maximum
   height? What does `FX_tir_tendu` change? Do turret pitch limits (Dana: max 1.309 rad) constrain
   it?
5. **Height difference.** Does the trajectory account for target height and terrain along the
   path, or does it resolve against a flat plane at the target?
6. **Dispersion.** Shells aim at a point offset by `DispersionAtMinRange` / `DispersionAtMaxRange`,
   so the flight distance differs slightly from the distance to the target. Is that small enough
   to ignore? (Assumption: yes; the tool uses the target distance.)

## Calibration and validation

- **Instrumented (preferred):** a small `wgmod` hook logs projectile creation and destruction for
  type-1 projectiles. Each line logs sim time, shooter id, ammunition descriptor, launch and impact
  positions. Fire each speed class (55000 howitzer/MLRS, 43000 heavy mortar, 36000 light mortar) on
  a flat map at about five distances spread over its range band. The log yields `table` entries
  directly and the ground truth for `ballistic`.
- **Fallback:** a stopwatch from the firing sound to impact on a replay. Accuracy about ±0.5 s.
  Good enough to rule models in or out, not to fill the table.
- **Acceptance:** `ballistic` is marked calibrated when every measured point is within one sim tick
  (0.2 s) or 3 %, whichever is larger.

## Output

Text (default):

```
Unit_2S19_MstaS   distance 12000 m (891429 native)   model: straight (uncalibrated, lower bound)
weapon  turret      ammo            speed          drag  range (m)       time
0.0     tourelle1   #81257 0xB23C…  55000 (740/s)  0.01  2905–29050      ≥ 16.2 s
0.1     tourelle1   #81258 0xB23C…  55000 (740/s)  0.01  2905–29050      ≥ 16.2 s
```

JSON (`--json`): an object with `unit`, `distance` in all three units, `model`, and `weapons[]`
whose entries hold `index`, `turretTag`, `effectTag`, `ammoId`, `caliberHash`, `speedNative`,
`drag`, `minRange`, `maxRange` (displayed m), `inRange`, `time` (null if not computed),
`timeKind` (`exact` | `estimate` | `lowerBound`), `warnings[]`, and with `--salvo` also
`salvoLastImpact`.

`--salvo`: last impact = `(NbTirParSalves − 1) × TempsEntreDeuxTirs + flight time`. This ignores
`NbrProjectilesSimultanes` grouping until question 1 shows how simultaneous projectiles are
released.

## Edge cases

- **Unit has no artillery ammunition:** exit 1 with a message that names its weapons' ammunition
  classes.
- **Several artillery weapons** (Dana and 2S19: two on turret 0, next to a direct-fire weapon and
  an MG that the filter drops): report all of them, unless `--weapon` is given.
- **Units sharing an ammunition descriptor:** this is normal; no deduplication is needed.
- **Ammunition carried by no unit:** never reached, because the tool starts from a unit.
- **`DISTANCE` ≤ 0 or not a number:** usage error.
- **Missing `FX_frottement`:** treat as 0 and warn. This does not happen for artillery in 131544.

## Implementation notes

- New files: `src/FlightTimeCommand.cs` (argument parsing, resolution, output) and
  `src/FlightModels.cs` (the three models, with no NDF dependency, so they can be unit-tested
  alone). Register the command in `src/Program.cs` usage text and dispatch.
- Follow references through the parsed NDF object graph; do not text-dump the whole file.
- Constants for `ballistic` and the `table` data go in `tools/wgtool/data/flight-time.json`, keyed
  by build, so a game patch does not silently reuse old calibration.
- Tests: resolving `Unit_152mm_SpGH_Dana` finds exactly weapons `0.0` and `0.1` (speed 55000,
  drag 0.01, range 140400–1404000 native = 1890–18900 m), and drops `0.2` and `1.0`; unit conversion round-trips; `straight` matches
  the formula; `ballistic` with drag 0 matches the closed-form vacuum time
  `t = 2 v sin θ / g` for flat ground; `table` interpolates and refuses to extrapolate.
