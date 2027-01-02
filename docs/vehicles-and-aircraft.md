# Vehicles, Aircraft, Helicopters & Physics Base

This document summarizes the vehicle/aircraft expansions added across commits `4d2880de` through `a85eb5d8`, their data files, and extension rules.

## 1. Unified Vehicle Expansion Base

Source: [`src/vehicles/VehicleConfig.h`](../src/vehicles/VehicleConfig.h), [`src/vehicles/VehicleConfig.cpp`](../src/vehicles/VehicleConfig.cpp), [`src/core/config.h`](../src/core/config.h), [`src/vehicles/HandlingMgr.h`](../src/vehicles/HandlingMgr.h)

Made native (no `VEHICLE_EXT` guard) in `df322909` / `194c1ece`:

| Limit | Value | Note |
|---|---:|---|
| `VEHICLEMODELSIZE` | `320` | 118 stock + candidate custom slots (`4810–4849`, `4852–4949`) |
| `MAX_HANDLINGS` | `384` | `tVehicleType` widened to `int32` (`static_assert(sizeof(tVehicleType) == 4)`) |
| `MAX_CAR_MODELS_IN_ARRAY` | `64` | Per traffic rating |
| `MAX_VEHICLE_WEAPON_SPECS` | `64` | Turret/weapon specs (`CVehicleWeaponMgr`) |
| `NUMCOLMODELS` | `5000` | Collision model slots |
| `TXDSTORESIZE` | `2048` | TXD dictionary slots |

`VehicleConfig::Begin()` / `Finish()` pre-validate active IDE bindings and separate carrier type (`car` / `bike` / `boat`) from physics role (`Road`, `Bike`, `Boat`, `FixedWing`, `Rotor`, `WaterPlane`). Waterplane behavior is decoupled from `MI_SKIMMER` via `VehicleConfig::IsWaterPlane()`.

- **Safehouses:** the door waits for all stored models and enough vehicle slots. Failed construction leaves the entire batch stored. Storage removes only eligible vehicles that fit in a free record; excess vehicles do not gain a save slot. Cars and bikes use the same device field in the existing 38-byte record. Rotated garage bounds are rebuilt from all four corners on creation and load.
- **Pay 'n' Spray:** only the accepted car or bike has its fire timer held during closure and repair. Losing that vehicle aborts the service and returns control.
- **Traffic:** road links, lane offsets and curve directions follow the selected segment. A car on rails without a new segment waits instead of running past the old curve. Emergency recycling protects vehicles in safehouses and prefers distant off-screen candidates. Wheel state belongs to the individual car or bike.

## 2. Five Required Startup Physics/Aircraft INIs

All five files under `gamefiles/data/` are **mandatory at startup with no CFG fallback** (process restart required after edits):

1. `handling.ini` — stock handling rows (kept unmodified)
2. `vehicle_handling.ini` — dynamic rows including independent `V53_<id>` aircraft/heli rows and `$` flight rows
3. `boats.ini` — boat/waterplane handling including `% V53_190`
4. `aircraft.ini` — fixed-wing `CAircraftSpec` profiles (`inherit`, geometry, flight, weapons, flares, RWR, audio)
5. `heli.ini` — rotorcraft `CHeliSpec` profiles (`inherit`, yaw/SAS, gun/rocket/auto-aim, explosion scale)

> **Warning:** Do **not** re-run `python utils/install_fixedwing_assets.py --prepare-v53-physics` over manually tuned files. That flag is only for pristine baseline preparation.

## 3. Fixed-Wing Roster & `CAircraftSpec`

Source: [`gamefiles/data/aircraft.ini`](../gamefiles/data/aircraft.ini), [`src/modelinfo/ModelIndices.h`](../src/modelinfo/ModelIndices.h), [`src/vehicles/Vehicle.cpp`](../src/vehicles/Vehicle.cpp)

| Model Macro | ID | `aircraft.ini` Section | Role / Key Notes |
|---|---:|---|---|
| `MI_FIGHTER` | 248 | `[FIGHTER]` | F-16C, single AB, M61A1, AAMs, RWR, flares |
| `MI_F18` | 249 | `[F18]` | F/A-18C, twin AB, M61A1, AAMs, RWR, flares |
| `MI_SKIMMER` | stock | `[SKIMMER]` | Floatplane on shared `CAircraftSpec` |
| `MI_DODO` | 4800 | `[DODO]` | Cessna 152 trainer, dedicated `$ V53_4800` row |
| `MI_SU27` | 4801 | `[SU27]` | Su-27, GSh-30-1 30mm, AAMs, RWR, flares |
| `MI_MIG29` | 4802 | `[MIG29]` | MiG-29, GSh-30-1 30mm, AAMs, RWR, flares |
| `MI_SHAMAL` | 4803 | `[SHAMAL]` | Unarmed civil jet, airstair door (`bInstantEntry = 0`) |
| `MI_SU25` | 4804 | `[SU25]` | CAS attacker, GSh-30-2 twin-30mm, 6-station rockets (`bHasRockets`), `bHasMissiles = 0` |
| `MI_F5F` | 4805 | `[F5F]` | Unarmed twin-seat trainer, RWR, flares |
| `MI_F15E` | 4806 | `[F15E]` | Strike Eagle, M61A1, 4 AAMs (`wing_lr_ok`/`wing_rr_ok`), RWR, flares |
| `MI_A6E` | 4859 | `[A6E]` | A-6E Intruder (added in `a85eb5d8`, hangar slot 17, AI gear-hide enabled) |

Key runtime systems:
- **Runtime pools:** `MAX_ACE_RUNTIME_SLOTS = 48`, `MAX_FIGHTER_GUN_SLOTS = 8`, `MAX_FLARE_DISPENSERS = 8`, 24-missile pool.
- **Jet exhaust:** In dry weather, each active nozzle on the player's jet requests heat haze 15 times per game second (the original 30 FPS rate). No catch-up after rain or an inactive interval. Flame and corona registration still runs on every eligible render pass.
- **Boarding:** `bInstantEntry = 1` jets use cockpit-seat proximity scanning (`GetAircraftEntryAnchor` in `PlayerInfo.cpp` / `Ped.cpp`) with per-airframe lateral intake offsets.
  - Instant entry cannot displace a driver. Timed-out or forced passengers need a free seat and door; boarding must succeed before the ped is marked in the vehicle. Airborne Skimmer exits preserve flight velocity rather than using the beached-boat recovery.
- **Gear calibration:** missing A-6E wheel frames use the gear hierarchy's clump-space anchors. Each calibrated collision model keeps the original height of every sphere and the original bounds until unload. Changing or disabling `fGearGroundZ` starts from that baseline, then rebuilds the suspension bounds.
- **Weapons & avionics:** `FIGHTER_MISSILES` (pylon-alternating AAMs, proximity fuse, lateral-G smoothing made framerate-independent in `d7ada671`), `ACE_COMBAT_MISSILE_FCS` (search/focus/lock separation, airborne tactical scope), `CFighterVulcanTracers`, `ProcessUnguidedRocketPodStep` / `ComputeAircraftRocketCCIP` (`bHasRockets`), `CFighterRWR`, `CFighterFlares`.
- **Air intercepts & carrier:** `CAirUnitMgr` (`24` slots, `AIR_EVENT_SLOT_BEGIN = 12`) runs ambient patrols, 6-star dual `MI_F18` intercepts (`NORMAL`/`HARD`/`ACE`), scheduled `MI_AIRTRAIN` flights, and `AIR_VIGILANTE_MISSION` (`Caps Lock` / numpad `+`, 12 waves + endless, `'AVIG'` save chunk, `route_*.dat`). `CNimitzMgr` (`USS_NIMITZ_CARRIER`) places the CVN-68 carrier (`wnimitz*`, `nimitz.col`, `nimitz.ide`, `nimitz.ipl`), moored Sea Sparrow, configurable deck heli (`CNimitzMgr::SetReservedHeliModel`, default `MI_UH60`), and one custom radar blip.

Carrier spawns check rigid collision geometry at the intended pose in addition to the `10 m` clearance rule. A lost or displaced aircraft starts the `90 s` cooldown. The elevator's own collision surface determines who rides it and who can operate it from the platform; the separate deck and hangar consoles still work.

## 4. Helicopters, `POLMAV` Gunship & Vehicle Turrets

Source: [`gamefiles/data/heli.ini`](../gamefiles/data/heli.ini), [`src/vehicles/Heli.cpp`](../src/vehicles/Heli.cpp), [`src/vehicles/VehicleWeaponMgr.*`](../src/vehicles/VehicleWeaponMgr.h)

- `heli.ini` defines `MAVERICK`, `POLMAV`, `VCNMAV`, `SPARROW`, `SEASPAR`, `HUNTER`, `RCGOBLIN`, `RCRAIDER`, `UH60` (`MI_UH60 = 4807`), and `AH6` (`MI_AH6 = 4808`, doorless, `16°` M134 auto-aim from `667f3d18`). Tracks `MAX_HELI_RUNTIME_SLOTS = 8`.
- **Turrets & armor:** `CVehicleWeaponMgr` provides mouse-aimed ballistic turret control (`CAR_WINDSCREEN` + optional `"barrel"` frame). `MI_RHINO` replaces stock invincibility with `ComputeRhinoArmorDamage` (caliber & top-attack penetration). Replay encodes turret yaw/pitch in trailing bytes (`node_yaw`/`node_pitch`, flag `HAS_NODE_ANGLES = 0x40`) while keeping `sizeof(tVehicleUpdatePacket) == 52`.
- **Wanted `MI_POLMAV` gunship (`PolMavNav`):** 3–6 star police heli with pilot, copilot, and rear-bay door gunner (`Debug Menu -> Police Gunship`). Uses 5-ray horizontal/vertical sweeps, `24–128 m` braking lookahead, `26 m` tree checks, ceiling-hit hold (`200 ms`), and `5s / 10s / 20s` stuck recovery (detour flip -> clear-column climb -> offscreen+no-LOS recycle). Rules are verified in `ForkChecks.cpp`.
- **RC remote helis:** `Debug Menu -> Spawn` (`Spawn RC Goblin/Raider (Remote)` / `Stop RC Remote`) decouples `PLAYERCONTROL_DEBUGMENU` from camera restore; `F`/`Enter` exits safely.

## 5. Data-Driven Ground Vehicles (`CGroundVehicleMgr`)

Source: [`src/vehicles/GroundVehicleMgr.h`](../src/vehicles/GroundVehicleMgr.h), [`src/vehicles/GroundVehicleMgr.cpp`](../src/vehicles/GroundVehicleMgr.cpp), [`gamefiles/data/ground_vehicles.ini`](../gamefiles/data/ground_vehicles.ini)

- Optional `ground_vehicles.ini` (`192` slots) supports inherit templates (`[BASE_SPORTS]`, `[BASE_MUSCLE]`, `[BASE_AFV_MG]`, `[BASE_IFV_30MM]`, `[BASE_MBT]`), EN/ZH names, `AudioClone`, optional 3D OpenAL WAV loops/one-shots (`EngineIdleWav`, `EngineHighWav`, `TrackLoopWav`, `FireShotWav`, `ServoLoopWav` with stock fallback), `DefaultColours`, armor classes, turret subtree preservation, and decoupled law-enforcement/siren/radio flags.
- **Bundled packs:** 40-vehicle pack (IDs `4810–4849` + Infernus replacement `141`, see [`gamefiles/gta3_models/README.md`](../gamefiles/gta3_models/README.md)), 6-vehicle pack (`44fdea6a`: `lav150`, `dinghy4`, `wrang88`, `fleet84`, `mwapc`, `mwjeep`), and `BRDM-2 SAM` (`284c57b7`). Spawn via `Ctrl+M -> Collection` / `Extended Vehicles`.
- **Live reload:** `Ctrl+M -> Debug -> Reload Ground Vehicle Specs` reloads non-structural **car** specs and handling only. Bikes, aircraft, boats, and structural edits require a restart.
- **Add a new aircraft/vehicle:** follow the SOP in [`gamefiles/README.md`](../gamefiles/README.md), register IDs in `default.ide` (and `ModelIndices.h` if code-referenced), add handling/profile rows, sync via `utils/install_fixedwing_assets.py`.

## 6. Landing Gear: AI Hide vs. Shared Retract

`HideAiAircraftLandingGear` (`src/control/AirUnitMgr.cpp`) hides gear atomics on managed AI jets (`MI_FIGHTER`, `MI_F18`, `MI_SU27`, `MI_MIG29`, `MI_SHAMAL`, `MI_SU25`, `MI_F5F`, `MI_F15E`, `MI_A6E`) by clearing the render flag on `wheel_*` nodes, frames matching `wheel`/`gear`/`strut`/`tyre`/`tire` (skipping `chassis`/`body`/`wing`/`tail`/`windscreen`/`pylon`), and Shamal `misc_a`.

A generic physical retract is intentionally **not** implemented:
- On current `f18.dff`, `su27.dff`, and `mig29.dff`, gear meshes are merged into `body`/`chassis`.
- On `fighter.dff`, gears are separate atomics (`bump_front`, `bump_rear`, `bonnet`), not named with gear keywords.
- All four jets use `numLines = 0` collision spheres in `vehicles.col` (not suspension rays), so clearing `numLines` would not retract ground contact.
- Dodo, Skimmer, and helicopters keep fixed gear.
