# Core Architecture, Hooks, Data & Saves

This reference documents the fork's core engine infrastructure (Phases 1–5 and subsequent modules) and how to use or extend each piece directly.

## 1. Module Wiring Table (`CGameHooks`)

Source: [`src/core/GameHooks.h`](../src/core/GameHooks.h), [`src/core/GameHooks.cpp`](../src/core/GameHooks.cpp), [`src/core/GameModules.cpp`](../src/core/GameModules.cpp)

Instead of scattering module calls across `Game.cpp`, `Replay.cpp`, `GenericGameStorage.cpp`, and `re3.cpp`, the engine calls `CGameHooks` at 12 lifecycle stages (data load, reset, session start, world ready, after load, per-frame update, session end, shutdown, 3 replay stages, debug menu), emits 5 signals (mission passed, ped killed, vehicle destroyed, player down, area changed), and queries 4 save-exclusion predicates (vehicle, object, pickup, radar blip).

- **Register a module:** add its callback rows to the tables in `src/core/GameModules.cpp`.
- **Inspect current wiring:**
  ```powershell
  python tools/list_game_hooks.py
  ```

## 2. Shared Data-File Reader & Bilingual Text Table

Source: [`src/core/DataFile.h`](../src/core/DataFile.h), [`src/text/ForkText.h`](../src/text/ForkText.h), [`gamefiles/data/text.ini`](../gamefiles/data/text.ini)

- `DataFile::Read` rejects a file at the first invalid line (strict tables such as vehicles/peds).
- `DataFile::ReadSections` drops only the offending section (`properties.ini`, `text.ini`).
- `DataFile::Utf8ToWide` is the single UTF-8 decoder.
- `tools/datafile.py` mirrors these parsing rules for offline validation scripts.

Fork-owned UI strings live in UTF-8 `data/text.ini` as `[key]` sections with `zh =` and `en =` entries (including `gxt.<key>` fallbacks for models absent from the stock GXT, and radio captions).

- **Use in code:** call `CForkText::Get("section.key")`. Language selection follows `CText::IsUiChinese()` (computed once per GXT load). Unsafe strings fall back to the other language; missing keys display verbatim.
- **Validate offline:**
  ```powershell
  python tools/check_text.py
  ```

## 3. UI Focus Arbiter & Interaction Points

Source: [`src/core/UiFocus.h`](../src/core/UiFocus.h), [`src/core/UiFocusRules.h`](../src/core/UiFocusRules.h), [`src/control/InteractPoints.h`](../src/control/InteractPoints.h)

- `CUiFocus` arbitrates exclusive UI input using `eUiFocus` priority (`NONE < PHONE < HANGAR < SHOP < CARSHOP < DEBUG_MENU`).
- The truck shop and showroom stay open behind pause. `CPad` waits for held confirmation keys to be released after resuming, and consumes the enter/exit action used to close a shop until release.
- Call `MayOpen` / `Take` / `MayStay` / `Release`; `Take` and `Release` manage the matching `CPad::DisablePlayerControls` bit.
- Opening a higher-priority UI closes the lower one. Global hotkeys (`G`/`J` carrier, `CapsLock`/`+` Air Vigilante, `Ctrl+O` outfits) check `CUiFocus::HotkeysAllowed`.
- `CInteractPoints` manages ground rings and prompts (`DrawMarker`, `IsAt`, `WalkedInto`, moving-vehicle `PointOn`, `ShowPrompt` / `HidePrompt`). Help prompts record `CHud::m_HelpMessageOwner` so clearing a prompt never erases a newer script/game message.

## 4. Activity Slot, Task Manager & Task HUD

Source: [`src/control/ActivitySlot.h`](../src/control/ActivitySlot.h), [`src/control/ActivityRules.h`](../src/control/ActivityRules.h), [`src/control/TaskMgr.h`](../src/control/TaskMgr.h), [`src/control/TaskHud.h`](../src/control/TaskHud.h)

- `CActivitySlot` provides mutual exclusion between script missions, rampages, cutscenes, and fork activities. While held, the engine treats the player as on a mission and blocks saving. `Script*.cpp`, `Pickups.cpp`, and save code query `CActivitySlot` directly. Script missions preempt a fork holder cleanly.
- `CTaskMgr` runs one active task from `g_aGameTasks` in `GameModules.cpp` (start, per-frame update, unified end reason: passed, failed, timeout, cancelled, wasted, busted, interrupted, session end) and notifies `g_aTaskEndedHooks`.
- `CTaskHud` draws a mission-style timer and numeric counter line in `CHud::Draw`.
- **Smoke test:** `Ctrl+M` -> `Task demo` exercises every task end reason.

## 5. Custom Radar Icon Registry

Source: [`src/core/RadarIcons.h`](../src/core/RadarIcons.h), [`src/core/RadarRules.h`](../src/core/RadarRules.h), [`src/core/Radar.cpp`](../src/core/Radar.cpp)

- Custom icons use sprite IDs `>= 256` (avoiding stock `eRadarSprite`) and appear on the pause-map legend (respecting the 75-entry limit), but never on the airborne tactical air scope.
- `NUMRADARBLIPS = 75` and `sRadarTraceSave` remain untouched. Modules rebuild blips after load and register them in `g_aRuntimeRadarBlipOwners` so no custom sprite ID leaks into saves.
- **Use in code:** `CRadar::SetBlipSprite(blip, CRadarIcons::Find("name"))`.
- **Rebuild packed TXD** (`res/radaricons/*.png` -> `gamefiles/models/radaricons.txd`, 128×128 32-bit with mipmaps):
  ```powershell
  python tools/build_radar_icons.py
  ```

## 6. Audio Banks & Radio Scheduler

Source: [`src/audio/GameAudio.h`](../src/audio/GameAudio.h), [`src/control/CommsQueue.h`](../src/control/CommsQueue.h)

- OpenAL opens only the system default, retrying a failed open at 100 ms intervals for up to 3 seconds. The active context must support all game channels plus two sources per stream; EAX presets also require device EFX support. Initialization failure leaves the game silent; it never picks a different entry from a filtered device list.
- `GameAudio::PlayUiSound` uses two 2D sources; `GameAudio::PlayVoice` uses one non-interrupting source, each with a 32-entry OpenAL WAV cache independent of the aircraft mixer.
- Nearby jets use a separate 4-slot 3D pool (`MAX_JET_AUDIO_SLOTS = 4`).
- `CommsQueue` arbitrates Guard 121.5 and `[VICE RADAR]` calls by priority without cutting off the active line. RWR queues new calls and ducks voice to 25%; only active speech ducks the car radio. Pause, replay, and focus loss suspend playback. Captions draw even when WAV files are absent (requires `data/text.ini`).

## 7. Save Format (`ACE1` v4) & Extension Chunks

Source: [`src/save/SaveExtRegistry.h`](../src/save/SaveExtRegistry.h), [`src/save/SaveExtChunks.cpp`](../src/save/SaveExtChunks.cpp), [`src/save/GenericGameStorage.cpp`](../src/save/GenericGameStorage.cpp)

- Save filename: `reVCAcesf<N>.b` (`PC_MENU` required, `NUM_CARGENS = 512`, magic `'ACE1'`, version **4**). Versions 1–3 are rejected as corrupted; legacy `!FORK_VERSIONED_SAVES` / `!COMPATIBLE_SAVES` / `FIX_INCOMPATIBLE_SAVES` branches were removed in `fa0788bb`.
- Outer and inner block bounds are strictly validated. Unknown trailing extension chunks are skipped safely.
- **Add a chunk:** append one row to `s_aSaveChunks[]` in `src/save/SaveExtChunks.cpp` (max `SAVE_EXT_MAX_BLOCKS`).

| Tag | Ver | Max Payload | Module | Stored Data |
|---|---:|---:|---|---|
| `'FGUN'` | 1 | 16 B | `CFighterVulcanTracers` | Last player aircraft cannon ref, rounds, reload flag & elapsed ms |
| `'HNGR'` | 1 | 16 B | `CPickups` (`AIRPORT_SAFEHOUSE`) | Selected hangar aircraft model ID & unlock bitmask |
| `'AVIG'` | 1 | 16 B | `CAirVigilanteMgr` | Career flags, highest cleared wave, total kills (not active patrol) |
| `'PHON'` | 1 | 16 B | `CBrickPhoneUI` (`BRICK_PHONE`) | Phone unlock/state data |
| `'PROP'` | 1 | 578 B (`2 + 64 * 9`) | `CPropertyMgr` (`PROPERTY_MGR`) | Hashed section IDs, ownership/unlock flags, uncollected rent (orphans preserved) |
| `'SELL'` | 1 | 16 B | `CSellerTruck` | Open mission-unlocked dealer tiers bitmask (`uint32`) |
| `'OCAR'` | 1 | `Owned::SAVE_BYTES` | `COwnedCars` | Owned vehicle records (model name, colour, shared durability & tyres) |

- **Inspect a save offline:**
  ```powershell
  python tools/check_save.py "<path\to\reVCAcesfN.b>"
  ```
- **Replay preservation:** `F1`–`F3` instant replay preserves pool references for active missiles, launchers, FCS, guns, flares, flight slots, turret managers, and `ACTIVE`/`WRECKED` air units.

### In-memory VC return

On Windows with `DEBUGMENU`, use `Ctrl+M -> Debug -> Map: Switch VC / Myriad (resume VC)`. [MapMode](../src/core/MapMode.cpp) requires normal gameplay and checks for **both active and flashing wanted stars** at request time and again before unloading either world. A refusal leaves the map, wanted state and any existing VC snapshot alone. No code clears or reapplies stars. The normal save's wanted limits and career statistics are unchanged.

- **VC to Myriad:** use the standard VC `main.scm`, with control of the player and camera. Stand on dry, stable ground on foot. Finish any mission, activity, rampage or retry first. After a black frame is presented, `VCReturn::Capture` writes a bounded 8 MiB memory buffer before VC shuts down. It wraps the ordinary v4 blocks with a script image ID and player heading. It does not use a temporary file, the eight save slots or the mission-retry slot. Myriad always starts fresh.
- **Myriad to VC:** preflight checks the snapshot, including its checksum, player record, chunk order and script ID. The ID covers the initial script image read by the engine and the file length, not every mission byte. Do not replace assets mid-session. [Game initialisation](../src/core/Game.cpp) loads definitions, then restores the saved player, scripts and all registered chunks instead of starting a new `MAIN`. The first resumed script tick waits for spawn collision; the overlay stays black until a world frame is presented. A cold Myriad start without a snapshot starts a new VC game, never an arbitrary disk save.
- **Save semantics:** one successful restore advances VC by six game hours and refills stamina. Pickup timers follow `CPickups::PassTime`; Myriad playtime is not added. Weapons are reissued from saved totals, not exact magazines or firing state. This is a game save, not a frozen copy of traffic, vehicles or active missions.
- **Lifetime and errors:** a successful restore consumes the snapshot. Ordinary new games, load/restart and exit discard it. Failed preflight or capture keeps the current world and charges no rest; the normal serializers can still tidy garages, remove temporary objects or stop slow motion. A bad snapshot never falls back to a new game. Unrecoverable failures after teardown stop the game; there is no old world to roll back to.

## 8. Offline Check Programs

Build and run from a Visual Studio Developer PowerShell after generating `build/`:

```powershell
Push-Location build
cl /nologo /EHsc /std:c++17 /W4 ..\checks\AirVigChecks.cpp ..\src\control\AirVigRules.cpp ..\src\control\AirVigWaves.cpp /Fe:AirVigChecks.exe
.\AirVigChecks.exe ..\gamefiles\data\paths
cl /nologo /EHsc /std:c++17 /W4 /D_CRT_SECURE_NO_WARNINGS /I ..\src\core ..\checks\ForkChecks.cpp /Fe:ForkChecks.exe
.\ForkChecks.exe ..
Pop-Location
```

`ForkChecks.cpp` uses `ForkStandins.h` to test UI focus, interaction points, `PolMavNav` rules, communications, `DataFile`, `CForkText::Fill`, shipped `data/text.ini`, delivery/driving/cruise rules, seller rules, random events, Hot Car, and owned-car rules.
