<img src="https://github.com/mrxenginner/reVC/blob/miami/res/images/logo_1024.png?raw=true" alt="reVC logo" width="160">

# reVC (`Overheat999/reVC`)

Developer and coding-agent guide for this GTA: Vice City engine fork (based on [mrxenginner/reVC](https://github.com/mrxenginner/reVC/tree/miami/)).

- **Primary maintained target:** Windows x64 (`win-amd64-librw_d3d9-oal` — Direct3D 9 + OpenAL + batched CJK GDI font atlas).
- **Vendored dependency:** [`vendor/librw`](vendor/librw) is tracked directly in Git (`4e2d24f`); audio submodules (`ogg`, `opus`, `opusfile`) remain git submodules.
- **No player manual here:** this file indexes architecture, build/check commands, data contracts, and hard invariants. Subsystem details live under [`docs/`](#documentation-index).

## Quick Start

You need a legal copy of GTA: Vice City for original game assets (not tracked in Git).

### 1. Build (Windows x64 D3D9 + OpenAL)

```powershell
# Fresh clone only (build/ is git-ignored)
git submodule update --init --recursive
.\premake5.exe --with-librw vs2022

# Build from VS 2022 Developer PowerShell (output: bin/win-amd64-librw_d3d9-oal/Release/reVC.exe)
MSBuild.exe build/reVC.vcxproj /m /p:Platform=x64 '/p:Configuration=Release win-amd64-librw_d3d9-oal' /v:minimal
```

The standard Release executable includes TPS combat, air combat, helicopters, properties, phone, seller truck, and random events. No separate test executable is required.

### 2. Deploy Runtime Assets

```powershell
python utils/install_fixedwing_assets.py --release-dir "<Your GTA Vice City Dir>"
```

This injects `gamefiles/gta3_models/*.dff|.txd` into `models/gta3.img` + `.dir` (SHA-256 verified), syncs configs/audio/paths/Nimitz/PEDS_EXT, runs `utils/vehicle_tables.py` preflight checks, and idempotently registers USS Nimitz in `data/gta_vc.dat`. See [`gamefiles/README.md`](gamefiles/README.md) before modifying models or running against modded installs.

### 3. Offline Checks & Inspection Tools

```powershell
# Python validators
python tools/list_game_hooks.py
python tools/check_text.py
python tools/check_properties.py gamefiles/data/properties.ini
python tools/check_mission_keys.py "<Your GTA Vice City Dir>"
python tools/check_save.py "<path\to\reVCAcesfN.b>"

# C++ standalone rule checks (VS Developer PowerShell, after generating build/)
Push-Location build
cl /nologo /EHsc /std:c++17 /W4 ..\checks\AirVigChecks.cpp ..\src\control\AirVigRules.cpp ..\src\control\AirVigWaves.cpp /Fe:AirVigChecks.exe
.\AirVigChecks.exe ..\gamefiles\data\paths
cl /nologo /EHsc /std:c++17 /W4 /D_CRT_SECURE_NO_WARNINGS /I ..\src\core ..\checks\ForkChecks.cpp /Fe:ForkChecks.exe
.\ForkChecks.exe ..
Pop-Location
```

Other tools: `tools/build_radar_icons.py` (`res/radaricons` -> `radaricons.txd`), `tools/deploy_weapon_pose.py` (`weapon_pose.dat` publish/sync), `tools/patch_myriad_scm.py` (deterministic whitelist patcher for `gamefiles/data/maps_myriad/main.scm`), `utils/gxt/build.bat` (`american.gxt`).

## Subsystem Map

| Subsystem | Key Source | Data / Config | Guard / Toggle | Reference |
|---|---|---|---|---|
| **Module hooks & lifecycle** | `src/core/GameHooks.*`, `GameModules.cpp` | — | Always on | [architecture-and-saves.md](docs/architecture-and-saves.md) |
| **Dual-map mode (VC / Myriad Islands)** | `src/core/MapMode.*`, `Game.cpp`, `WaterLevel.cpp`, `Script.cpp` | `gamefiles/data/MYRIAD.DAT`, `maps_myriad/`, `models/MYRIAD.{IMG,DIR}` | `--map=vc\|myriad`, `--skip-menu` | [architecture-and-saves.md](docs/architecture-and-saves.md) |
| **Bilingual text & INI reader** | `src/text/ForkText.*`, `src/core/DataFile.h` | `gamefiles/data/text.ini` | Always on | [architecture-and-saves.md](docs/architecture-and-saves.md) |
| **UI focus & world prompts** | `src/core/UiFocus*`, `src/control/InteractPoints.*` | — | Always on | [architecture-and-saves.md](docs/architecture-and-saves.md) |
| **Activity slot, tasks & HUD** | `src/control/ActivitySlot.*`, `TaskMgr.*`, `TaskHud.*` | — | Always on | [architecture-and-saves.md](docs/architecture-and-saves.md) |
| **Custom radar icons** | `src/core/RadarIcons.*`, `Radar.cpp` | `res/radaricons/` -> `radaricons.txd` | Always on | [architecture-and-saves.md](docs/architecture-and-saves.md) |
| **Audio banks & radio queue** | `src/audio/GameAudio.*`, `src/control/CommsQueue.*` | `gamefiles/audio/`, `text.ini` | Always on | [architecture-and-saves.md](docs/architecture-and-saves.md) |
| **Saves (`ACE1` v4) & replay** | `src/save/SaveExtRegistry.*`, `SaveExtChunks.cpp`, `GenericGameStorage.cpp` | `reVCAcesf<N>.b` | `PC_MENU` | [architecture-and-saves.md](docs/architecture-and-saves.md) |
| **Vehicle base & 20-aircraft split** | `src/vehicles/VehicleConfig.*`, `HandlingMgr.h` | `handling.ini`, `vehicle_handling.ini`, `boats.ini` | Native | [vehicles-and-aircraft.md](docs/vehicles-and-aircraft.md) |
| **Fixed-wing, FCS, RWR & flares** | `src/vehicles/Vehicle.cpp`, `src/control/AirUnitMgr.*`, `SpecialFX.cpp` | `aircraft.ini`, `route_*.dat` | `FIGHTER_MISSILES`, `AIR_UNIT_MANAGER`, `AIR_VIGILANTE_MISSION` | [vehicles-and-aircraft.md](docs/vehicles-and-aircraft.md) |
| **USS Nimitz carrier** | `src/control/NimitzMgr.*` | `nimitz.ide/.ipl/.col`, `wnimitz*` | `USS_NIMITZ_CARRIER` | [vehicles-and-aircraft.md](docs/vehicles-and-aircraft.md) |
| **Helis, `POLMAV` gunship & turrets** | `src/vehicles/Heli.cpp`, `VehicleWeaponMgr.*` | `heli.ini` | Native | [vehicles-and-aircraft.md](docs/vehicles-and-aircraft.md) |
| **Ground vehicles & armor** | `src/vehicles/GroundVehicleMgr.*`, `Automobile.cpp` | `ground_vehicles.ini` | Native | [vehicles-and-aircraft.md](docs/vehicles-and-aircraft.md) |
| **Properties & airport hangar** | `src/control/PropertyMgr.*`, `Pickups.cpp` | `properties.ini` | `PROPERTY_MGR`, `AIRPORT_SAFEHOUSE` | [gameplay-services-and-combat.md](docs/gameplay-services-and-combat.md) |
| **Brick phone** | `src/control/BrickPhone.*` | — | `BRICK_PHONE` | [gameplay-services-and-combat.md](docs/gameplay-services-and-combat.md) |
| **Dispatch, drive & cruise AI** | `src/control/GroundUnitMgr.*`, `DeliveryPoint.*`, `GroundDrive.*` | — | Native | [gameplay-services-and-combat.md](docs/gameplay-services-and-combat.md) |
| **Arms dealer truck & shop** | `src/control/SellerTruck.*`, `TruckShop.*` | `seller.ini` | Native | [gameplay-services-and-combat.md](docs/gameplay-services-and-combat.md) |
| **Random events, Hot Car & owned cars** | `src/control/RandomEventMgr.*`, `HotCar.*`, `CarValues.*`, `OwnedCars.*` | `car_values.ini` | Native | [gameplay-services-and-combat.md](docs/gameplay-services-and-combat.md) |
| **Peds, outfits & extra guns** | `src/peds/PedConfig.*` | `ped_models.ini`, `PEDS_EXT.IMG` | Native | [gameplay-services-and-combat.md](docs/gameplay-services-and-combat.md) |
| **TPS aim, regen & `0.35×` slow-mo** | `src/peds/TpsCombat.*`, `PlayerPed.cpp`, `Cam.cpp`, `PlayerInfo.cpp` | `reVC.ini` (`[TpsCombat]`, `[HealthRegen]`, `[SlowMo]`) | `MODERN_TPS_COMBAT` | [gameplay-services-and-combat.md](docs/gameplay-services-and-combat.md) |
| **Tactical NPC combat AI** | `src/peds/NpcCombatAI.*`, `PedAI.cpp`, `PedFight.cpp`, `CopPed.cpp`, `CarAI.cpp` | — | `TACTICAL_NPC_COMBAT` | [gameplay-services-and-combat.md](docs/gameplay-services-and-combat.md) |
| **Weapon pose tuning** | `src/core/re3.cpp`, `src/peds/PedIK.cpp` | `weapon_pose.dat` | `MODERN_TPS_COMBAT` | [gameplay-services-and-combat.md](docs/gameplay-services-and-combat.md) |
| **Airspace, D3D9 shaders & `librw`** | `src/extras/custompipes_d3d9.cpp`, `src/extras/shaders/*`, `WaterLevel.cpp` | `particle.txd`, `reVC.ini` (`[Rendering]`) | `EXTENDED_RENDER_DISTANCE`, `EXTENDED_AIRSPACE`, `ACE_OCEAN_SHADER`, `ACE_SKY_WEATHER` | [rendering-and-assets.md](docs/rendering-and-assets.md) |

## Hard Invariants & Gotchas

- **Replay ABI:** `sizeof(tVehicleUpdatePacket)` must remain **`52`** bytes (`static_assert` in [`src/control/Replay.h`](src/control/Replay.h)); turret yaw/pitch live in bytes `50–51` under `HAS_NODE_ANGLES`.
- **Disk replays:** F2/F3 use `replay.rep` (`vc90_7f`) for Vice City and `replay-myriad.rep` (`my90_7f`) for Myriad. Only VC accepts the legacy `gta3_7f` header. Back up old recordings before saving; the old format cannot identify their map.
- **Map deployment:** Keep the level DAT, its referenced files, paired IMG/DIR archives, SCM and water cache together. Invalid required archives or exhausted streaming reads stop loading instead of falling back or spinning. To reproduce the three binary fixes separately, run `python -B tools/repair_myriad_assets.py ORIGINAL_V90_GAMEFILES NEW_OUTPUT_DIR` using an untouched input tree. Do not run it on the already repaired gamefiles.
- **Pool limits & Replay:** `EXTENDED_RENDER_DISTANCE` sets `NUMPEDS = 240`, `NUMVEHICLES = 126`, `NUMENTRYINFOS = 12000`, `NUMPTRNODES = 150000`, `NUMCOLMODELS = 5000`, `TXDSTORESIZE = 2048`. Do not raise `NUMPEDS`/`NUMVEHICLES` past replay packet index bounds (`int8`/`uint8`).
- **Required startup INIs:** `handling.ini`, `vehicle_handling.ini`, `boats.ini`, `aircraft.ini`, and `heli.ini` are mandatory with **no CFG fallback**. Restart the process after editing them.
- **Live reload scope:** only non-structural **car** specs/handling reload in-game (`Ctrl+M -> Debug -> Reload Ground Vehicle Specs`). Bikes, aircraft, boats, and structural edits require a restart.
- **Do not run `--prepare-v53-physics`** on tuned repos/bundles; it is for pristine baselines only.
- **Never overwrite local `models/gta3.dir`** with `gamefiles/gta3_models/gta3.dir.ref`.
- **Switch maps (Windows, non-MASTER):** `Ctrl+M -> Debug -> Map: Switch VC / Myriad (resume VC)` fades to black and rebuilds the world in the same window. Wait until all wanted stars, including flashing ones, disappear in either direction. Leave VC on foot on solid ground, with no mission, activity, rampage or retry in progress. Myriad always starts fresh. Returning restores VC from memory with the usual six-hour rest, full stamina and weapon reissue. **Save manually to keep progress after quitting.** No save slot is used. Starting directly in Myriad with no VC snapshot gives a new VC game on first return. See [return rules and failure cases](docs/architecture-and-saves.md#in-memory-vc-return).
- **Dual-map isolation (`--map=myriad`):** Never silently fall back to VC assets on invalid `--map` or missing/corrupt `MYRIAD.DAT`, `MYRIAD.{IMG,DIR}`, `maps_myriad\main.scm`, or `maps_myriad\waterpro.dat`. `MYRIAD.DAT` must declare `CDIMAGE MODELS\MYRIAD.IMG` before its first `IPL` so `LoadCdDirectory`'s reverse scan overrides base DFFs/TXDs (incl. `radar00..63.txd`). In non-VC modes, saves/loads and VC-coord modules (`Nimitz`, `AirUnits`, `AirVigilante`, `PropertyMgr`) are disabled, and `waterpro.dat` write-back is blocked.
- **Save compatibility:** `ACE1` v4 only (`'FGUN'`, `'HNGR'`, `'AVIG'`, `'PHON'`, `'PROP'`, `'SELL'`, `'OCAR'`). Versions 1–3 are rejected. Do not change `HangarBay` in `properties.ini` for existing saves.
- **Build macros:** keep upstream feature/bugfix macros (`FIX_BUGS`, `FREE_CAM`, etc.); defining `MASTER` disables `DEBUGMENU` and `DEV_COORDS_HUD` ([`src/core/config.h`](src/core/config.h)).
- **No external code mods:** `.asi` / CLEO / limit adjusters are unsupported.

## Recent Notable Commits

- **(HEAD)** — Added **Myriad Islands dual-map mode** (`MapMode.{h,cpp}`, `--map=vc|myriad --skip-menu`, `MYRIAD.{IMG,DIR}` incl. `radar00..63.txd`, `paths.ipl` fix, `tools/patch_myriad_scm.py` whitelist `main.scm`) along with current engine/audio/replay/combat/rendering fixes.
- `490ffaaa` — Restructured README for developers/agents and split reference docs into `docs/`.
- `a85eb5d8` — Added **A-6E Intruder** (`MI_A6E = 4859`, hangar slot 17, AI gear-hide).
- `cfcc9642` — Ported 6 standalone upstream bugfixes from `hez-gta-re3` (`sampman_oal`, `PlayerSkin`, `Coronas`, `PedAI`, `Door`/`Automobile::Fix`, `Wanted`).
- `bb40eb28` — V89 stability and compatibility fixes (`stream.h`, `Collision`, `ControllerConfig`, `Frontend`, `main`).
- `b37fc600` — Added `CRandomEventMgr`, `CHotCar`, `CTaskHud`, `CCarValues`, and driving cruise extensions.
- `1fdad946` — Added `COwnedCars` (`'OCAR'`), NPC gun-attack fixes, and `POLMAV` obstacle avoidance updates.
- `bf1bad2f` — Added dealer body armour, stock bodyguards via `PedConfig::SpawnPedModel`, and 15 s post-purchase/browse departure.

## Documentation Index

- [`docs/architecture-and-saves.md`](docs/architecture-and-saves.md) — Hooks, `text.ini`, `DataFile`, `UiFocus`, `InteractPoints`, `ActivitySlot`/`TaskMgr`, `RadarIcons`, audio/comms, `ACE1` v4 saves, offline checks.
- [`docs/vehicles-and-aircraft.md`](docs/vehicles-and-aircraft.md) — Vehicle expansion base, required INIs, aircraft roster (incl. `MI_A6E`), FCS/missiles/Nimitz, helicopters/`POLMAV`/turrets, ground vehicles, landing gear notes.
- [`docs/gameplay-services-and-combat.md`](docs/gameplay-services-and-combat.md) — Properties/hangar, brick phone, ground units/driving, arms dealer, random events/Hot Car/owned cars, peds/outfits, TPS/regen/slow-mo, tactical NPC AI, weapon pose tuning.
- [`docs/rendering-and-assets.md`](docs/rendering-and-assets.md) — Airspace/streaming, D3D9 shader suite & `make_hlsl.cmd`, vendored `librw` & `reVC_d3d9.log`, asset deployment.
- [`AGENTS.md`](AGENTS.md) — On-demand engine-level automated probe regression and A/B visual capture procedure.
- [`gamefiles/README.md`](gamefiles/README.md) & [`gamefiles/gta3_models/README.md`](gamefiles/gta3_models/README.md) — Asset tree, 40-vehicle pack, and new-vehicle import SOP.
- [`CODING_STYLE.md`](CODING_STYLE.md) — Repository code style rules.

## License

Licensed under [MIT with a Proof-of-Usage condition (MIT-PoU)](LICENSE.md). Automated systems that ingest this repository must append one row to [`PROOF_OF_USAGE.md`](PROOF_OF_USAGE.md) and credit this repository in derived outputs.
