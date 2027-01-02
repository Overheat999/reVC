# Gameplay Systems, Services, Combat & Pose Tuning

This document covers the fork's interactive world systems, combat modules, and developer tuning workflows (with primary commit references).

## 1. Properties & Airport Hangar (`PROPERTY_MGR` / `AIRPORT_SAFEHOUSE`)

Source: [`src/control/PropertyMgr.h`](../src/control/PropertyMgr.h), [`src/control/PropertyMgr.cpp`](../src/control/PropertyMgr.cpp), [`gamefiles/data/properties.ini`](../gamefiles/data/properties.ini), [`src/control/Pickups.cpp`](../src/control/Pickups.cpp)

- Loads up to 16 UTF-8 property sections from `data/properties.ini` (persisted via `'PROP'` save chunk using hashed section IDs). Removed entries stay preserved as orphans.
- Fields: `NameZh`/`NameEn`, `Price`, `BuyPos`, `SavePoint`, `Rent`/`RentCap`/`RentPos`, non-retroactive `UnlockMission` (<= 8 chars), and `Facility = hangar` (`HangarBay`, `HangarMenu`).
- **Save invariant:** do **not** change `HangarBay` for existing saves (it identifies the car generator).
- **Hangar selector (`[airport]`):** pulsing pink `CInteractPoints` marker opens the tilted trapezoid menu (17 entries incl. `MI_A6E` slot 17 from `a85eb5d8`), persisting selected model & unlock bitmask in `'HNGR'`. Future mission unlocks call `CPickups::UnlockHangarAircraft(modelId)`.
- **Tools & debug:** `python tools/check_properties.py gamefiles/data/properties.ini`; `Ctrl+M -> Debug -> Properties: own all / unlock all / reset`.

## 2. Brick Phone (`BRICK_PHONE`)

Source: [`src/control/BrickPhone.h`](../src/control/BrickPhone.h), [`src/control/BrickPhone.cpp`](../src/control/BrickPhone.cpp) (commit `baa2db09`)

- Toggled with `T` (arbitrated by `CUiFocus`), contact registry persisted in `'PHON'`, uses `GameAudio` UI cues.
- Current contacts: **Mechanic** (Admiral delivery via `CGroundUnitMgr`), **Police Insider** (reduce or clear wanted stars), **Arms Dealer** (`CSellerTruck`).
- Orders and cooldowns are session-only. Replay does not consume live orders. Cutscenes pause pending deliveries, active ground units and dealer visits, not cooldowns. Phone timers use elapsed game time across a millisecond counter wrap.

## 3. Ground Units, Delivery & Driving Layer

Source: [`src/control/GroundUnitMgr.h`](../src/control/GroundUnitMgr.h), [`src/control/DeliveryPoint.h`](../src/control/DeliveryPoint.h), [`src/control/GroundDrive.h`](../src/control/GroundDrive.h), `DeliveryRules.h`, `DriveRules.h` (commits `f2958080`, `422141ea`, `b37fc600`)

- **Static placement (`CDeliveryPoint`):** picks a clear outer-lane node on the main connected road network within `50 m` on the player's level (preferring off-camera spots, one-way safe). Refused indoors, on water, airborne, or on the carrier.
  - The mechanic can reuse a still-valid spot after a road or clearance failure, never to bypass player eligibility.
- **Driven units (`CGroundDrive`):** spawns driver + mission vehicle `80–160 m` away on a loaded main-road node. States: `DriveTo`, `Hold`, `Cruise` (leash around player or point), `Leave` (normal or hurried). Two profiles: hurried (default) and lawful.
  - Routes must reach the destination without entering closed roads; a vehicle already on a closed stretch may drive out. Delivery requires the vehicle base at the target level, collision ready and speed at most `0.5 m/s`. A unit handle uses a 24-bit generation and an 8-bit slot so a callback can distinguish a replacement order.
- **Watchdogs:** `Drive::Step` handles stuck drives (reorder -> hidden respawn -> give up, `90 s` cap). `Drive::CruiseStep` and `Drive::RoamWatch` handle stuck cruising (go around -> reverse `1.5 s` -> hidden respawn -> give up). Every termination routes through `CGroundDrive::Release` (`CTheScripts::CleanUpThisPed`).
- **Debug:** `Ctrl+M -> Dispatch` and `Ctrl+M -> Drive` (includes a 1 km unloaded-collision experiment logger).

## 4. Arms Dealer's Truck (`CSellerTruck` / `CTruckShop`)

Source: [`src/control/SellerTruck.h`](../src/control/SellerTruck.h), [`src/control/TruckShop.h`](../src/control/TruckShop.h), [`gamefiles/data/seller.ini`](../gamefiles/data/seller.ini) (commits `ab68797f`, `bf1bad2f`, `380c7fc5`)

- Called via phone. The `$100` fare is charged once after the truck stops, only if the player is within `80 m` on the same level, can still pay in full and the dealer can serve them (no mission, at most one star, no withdrawal). Stepping into the rear ring of the parked Pony and pressing `G` opens the cargo-bay shop (`UIFOCUS_SHOP`, `PLAYERCONTROL_SHOP`).
- A full ammunition reserve blocks repeat purchases of the same weapon, not replacements in the same slot. The truck's tyres are protected while browsing. Outside the shop, shooting a tyre counts as an attack: player attacks incur the `300 s` penalty even before a paid visit begins. Road spikes do not count as gunfire.
- Stock comes from `seller.ini` (4 tiers, non-heavy guns, grenades, Molotovs, and `$200` body armour added in `bf1bad2f`). Tier 1 unlocks with the phone and in free roam; tiers 2–4 unlock via `g_aMissionPassedHooks` (`'SELL'` save chunk).
- Leaves `15 s` after purchase or browsing (`bf1bad2f`), or immediately (hurried) when attacked, damaged, on mission start, `>= 2` stars, or player > `80 m` away. Cooldowns are session-only.
- **Validate mission keys** (tiers 2–4 ship with placeholders):
  ```powershell
  python tools/check_mission_keys.py "<game folder>"
  ```
- **Debug:** `Ctrl+M -> Seller` (call without charge/wait, open shop, toggle tiers, print state).

## 5. Random Events, Hot Car & Owned Cars

- **Random Events (`CRandomEventMgr`, `b37fc600`):** rows in `g_aRandomEvents` (`GameModules.cpp`) offer free-roam encounters every `8–15 min` (no `>= 2` stars, indoors, flight, boat, water, or carrier). Offers hold no activity slot and are not saved. Debug: `Ctrl+M -> Events`.
- **Hot Car (`CHotCar`, `CCarValues`, `b37fc600`):** first random event. Models marked `Hot` in [`gamefiles/data/car_values.ini`](../gamefiles/data/car_values.ini) cruise lawfully within `100 m`. Taking the wheel starts the `CTaskHud` delivery task (`2` stars, Pay 'n' Spray blocked, value scales with worst damage state, buyer drives off after player exits). Debug: `Ctrl+M -> Hot car`.
  - A tentative destination has no delivery ring or automatic exit. Once collision is loaded, check ground, clearance and route together. Retry every `500 ms` and cancel after `20` failed attempts. A road closure reopens this check.
  - Abandonment and a contested driver's seat take precedence over payment. After payment the buyer's `15 s` boarding limit includes time in the entry animation. If boarding fails the sold car stays locked to the player.
- **Owned Cars (`COwnedCars`, `1fdad946`):** record-only registry (max 32 vehicles by model name, single colour, shared durability `100%`/`150%`/`300%`, bulletproof tyres) persisted in `'OCAR'`. Not yet wired to delivery or world vehicle tuning. Debug: `Ctrl+M -> Owned cars` (own current, disown, step durability/tyres, list).
- **Showroom (`CCarShowroom`):** [carshop.ini](../gamefiles/data/carshop.ini) lists the models. Only a matching, loaded display vehicle allows purchase or free repaint of an owned, paintable model. Retry after loading; confirmation is not queued. The preview cannot be entered, even after purchase. It uses no permanent streaming pin, is excluded from replay recording and is rebuilt after playback. Closing the menu still requires leaving the ring before re-entry.

## 6. Peds, Outfits & Extended Weapons

Source: `src/peds/PedConfig.{h,cpp}`, [`gamefiles/data/ped_models.ini`](../gamefiles/data/ped_models.ini) (commits `42753b0f`, `7830e466`, `ab68797f`, `bf1bad2f`)

- `v58` unified ped/outfit extension loads `models/PEDS_EXT.IMG` + `PEDS_EXT.DIR` and `data/ped_models.ini` (outfits `play10–12`, `tom_army`, `tom_fbi`, `tom_fbi_shades`, `tom_fireman`, `tom_swat`; PMC peds `jet_pilot`, `bw_pmc1`, `mw_pmc1–6`). Switch outfits via `Ctrl+O` or `Ctrl+M -> Peds & Outfits`.
- `PedConfig::SpawnPedModel` supports both extended models and stock civilian/criminal/gang models as `PEDTYPE_SPECIAL` bodyguards (`bf1bad2f`).
- Extended firearms: `MI_M249 = 4850` and `MI_M16A1 = 4851` (`7830e466`), plus shared drive-by, shotgun, Python, and MP5 balancing (`0edad84f`–`ee361e04`).

## 7. Modern TPS, Health Regen & Slow-Motion

Source: `src/peds/TpsCombat.*`, `src/peds/PlayerPed.cpp`, `src/core/Cam.cpp`, `src/core/PlayerInfo.cpp`, `src/renderer/Hud.cpp`, `src/audio/sampman_oal.cpp` (commits `d7fc4c94`, `667f3d18`, `4c808513`)

- **`MODERN_TPS_COMBAT`:** enabled by default on PC. Right Mouse aims, Left Mouse fires; normalized `1:1` X/Y mouse sensitivity, `[TpsCombat]` in `reVC.ini` (`AdsSensMult`, `VerticalSensRatio`, `AimSmoothTimeMs`), `0.12 s` gait masking, moving-fire forward-step compensation, muzzle blocking, and hitmarkers (on-foot center cross, vehicle impact-point cross, air `HIT`/`DESTROYED`). Live-tunable in `Ctrl+M -> TPS Combat`.
- **Health Regen:** `[HealthRegen]` in `reVC.ini` (`DelaySec = 6.0`, `RatePerSec = 9.0`, `CapPercent = 75`). Pause, cutscenes and remote control suspend both healing and the remaining out-of-combat delay. New health or armour loss restarts the delay. For example, entering RC one game second after damage leaves five seconds to wait on return. No player or save layout changes. Tunable in `Ctrl+M -> Gameplay`.
- **Slow-Motion (`0.35×`):** `[SlowMo]` in `reVC.ini` (default `TriggerKey = LALT`). Wall-clock resource bar, cyan vignette, in-memory synthesized OpenAL transition cues, Win32 `SC_KEYMENU`/`WM_SYSCHAR` freeze/beep suppression (preserving `Alt+F4`/`Alt+Tab`), arbitrates cleanly with script `COMMAND_SET_TIME_SCALE`, saves, focus loss, and replay. Tunable in `Ctrl+M -> Gameplay`.

## 8. Tactical NPC Combat (`TACTICAL_NPC_COMBAT`)

Source: `src/peds/NpcCombatAI.{h,cpp}`, `src/peds/PedAI.cpp`, `src/peds/PedFight.cpp`, `src/peds/CopPed.cpp`, `src/control/CarAI.cpp`

- Module-private `32`-slot sidecar (`CNpcCombatAI`) — zero layout change to `CPed`/`CCopPed`/`CWanted`.
- Burst scheduling, kneeling fire (`ownsCrouch`), dynamic spread, `100 ms` `CanFire` friendly-fire abort with `250 ms` debounce & `loopStart` ranged-anim restart (`6fd6da1a`), reload gating, `RIM_LINE` low-cover suppressive fire, car-cover peek lifecycle (`LeaveTemporaryCover`), `CCarAI::ProcessPatrolApproach` road-node approach & exit-stuck recovery, `SeekElevatedPlayer` 12-slot sidecar, 6-star army patrols (`UseSixStarPatrols`), `InActiveCombat` offscreen pool protection, and NPC sniper/rocket stance parity (`FileLoader.cpp`/`WeaponInfo.cpp` automatic fallbacks for stock `default.ide`/`weapon.dat`).

## 9. Weapon Pose Tuning Workflow (`weapon_pose.dat`)

- **Preview/Edit:** `Ctrl+B` freezes a supported pose with free camera (`WASD`/`EQ`/`Shift`, left-drag look). `Ctrl+M` locks the camera and shows **Weapon Support** only; press `Ctrl+M` again to fly or `Ctrl+B` to exit.
- **Files (anchored to game root, separate from saves):**
  - `weapon_pose_draft.dat` — auto-written recovery snapshot on edits (not auto-loaded at startup)
  - `weapon_pose_user.dat` — written by **Save tuning**, overrides `data/weapon_pose.dat` at startup
  - `weapon_pose_before_replace.dat` / `.prev` — safety backups before restore/reload/reset (requires **Allow replace**)
  - `weapon_support_pose_dump.txt` — optional TXT export
- **Publish without rebuilding** (from repo root):
  ```powershell
  python tools/deploy_weapon_pose.py --check
  python tools/deploy_weapon_pose.py
  # Fresh install only (refuses to overwrite pending user edits):
  python tools/deploy_weapon_pose.py --sync --check
  # Alternate game dir: pass --game PATH
  ```
  Then in-game enable **Allow replace** and run **Reload tuning**.
