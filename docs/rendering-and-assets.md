# Rendering, Shaders, `librw` & Asset Pipeline

This document summarizes the D3D9 rendering upgrades, shader build commands, `vendor/librw` tracking policy, and runtime asset deployment.

## 1. Extended Render Distance & Open Sea

Source: [`src/core/config.h`](../src/core/config.h), [`src/renderer/WaterLevel.cpp`](../src/renderer/WaterLevel.cpp), `src/renderer/DistantCars.*`, `src/renderer/Font.cpp`

- `EXTENDED_RENDER_DISTANCE`: `NUMPEDS = 240`, `NUMVEHICLES = 126`, `NUMENTRYINFOS = 12000`, `NUMPTRNODES = 150000`, `512–1,536 MB` streaming budget (capped at `3/4` startup free RAM), `LODDistMultiplier` cap `3.2x`, `FarClip` floor `1,800 m` (`3,500 m` open-ocean floor above `50 m`).
- `EXTENDED_AIRSPACE`: `20 km` airspace (`5,000 m` ceiling, `25 km` unified `6.0 m` open sea); aircraft bypass vanilla `±1950 m` world-edge turnback.
- `CDistantCars`: up to `1,024` distant low-poly vehicles (`920 m`) and light streaks (`1,850 m`) on a `256 m` spatial road grid (toggle stored in `reVC.ini`).
- `CjkFont`: batched `2048×2048` CPU shadow atlas flushed once per `CFont::RenderFontBuffer()` call.
- Vegetation (`56b87828`, `f6f9d623`): washed 80s vegetation pack, high-altitude draw-distance cap, `golf_hedge1` alpha fix, timed hotel foliage cutout.
- Streaming IDs cover models, TXDs, collision and animation blocks. `SetModelIsDeletable` rejects IDs outside the stream table and only looks up vehicle type below `STREAM_OFFSET_TXD`. Script ownership and the vehicle list still govern retention.

### Streaming and frame pacing controls

Set these in `reVC.ini` before starting the game. Defaults are shown below. Use decimal integers, 0 or 1 for switches. Invalid entries are logged and use 0 (stock for `ReclaimMode`); an invalid `MaxFPS` keeps the current target. Keep the same renderer, streaming budget, population sliders and frame target when comparing runs.

| Section | Key | Default | Effect |
|---|---|---:|---|
| Performance | IslandPrefetch | 1 | At a HIGH VC free-roam crossing, leave up to two distant, renderer-only TXD groups in the normal asynchronous queue. Require extra lead for two groups. Reduce to one or none if the estimated submissions do not fit 200 game ms. Other synchronous callers keep their normal drain rules. |
| Performance | ReclaimMode | 2 | 0: stock LRU. 1: evaluate alternatives but evict the stock victim. 2: rank a bounded LRU window during the regular HIGH VC free-roam pump. Prefer cold detail over nearby models, recently reloaded dictionaries and visible LODs. |
| Performance | StreamTime | 1 | Use eligible game time for model rotation cooldowns and per-model fades. |
| Performance | FramePacing | 0 | Win32: set to 1 to use interruptible timed waits; when VSync is requested, count refresh intervals from presentation instead of adding a second full delay. 0 restores the old polling loop. |
| Graphics | MaxFPS | 30 | Target when `FrameLimiter` is on (1-1000). The display can limit actual presentation. A synchronized cap below refresh uses whole refresh intervals, e.g. 60 on 144 Hz targets 48, not 60. Menus still request VSync. |
| Performance | DisplayTime | 1 | Scale held map controls by elapsed menu time and water UV motion by game time. Wheel notches and drag distances are not time-scaled. |
| Performance | ScaleDebugMenu | 1 | Scale librw debug text, controls and cursor with the viewport. |
| Performance | CameraFixes | 1 | Preserve view direction when switching from pad to mouse via the menu. Once the mouse takes over during a visible fade-in, keep pitch between samples until the fade ends or control changes. |
| Rendering | LightCubes | 0 | Set to 1 to restore the old close-range car-light boxes. Does not control headlight beams or coronas. |

Win32 tries a high-resolution timer, then a standard timer, then a message timeout. Only the last resort allows up to half a millisecond of clock rounding. If four consecutive present intervals are more than 2% shorter than the requested period, software pacing takes over until the mode changes or the pacer resets.

## 2. D3D9 Shaders & Runtime Controls

All effects default **On** under `Ctrl+M -> Render` (session-only unless noted) and gracefully fall back when unavailable.

| Feature | Commit | Key Behavior / `reVC.ini` Setting |
|---|---|---|
| **Ace Ocean Shader** (`ACE_OCEAN_SHADER`) | `636d0beb`, `3be5a413`, `a702d41f` | `vs_3_0`/`ps_3_0` multi-layer waves, `ocean_normal` (`particle.txd`), offshore foam field, Fresnel sky reflection, glint & moonlight lane; automatic fixed-function fallback |
| **Terrain Shader** (sand & grass) | `cecfb774` | World-space variation, grain, rotated second sample (tile blend `0` skips it), shoreline wet darkening. Works with/without Neo World Lightmaps |
| **Ace Sky** (`ACE_SKY_WEATHER`) | `8cae1855`, `15aa3d92` | Per-pixel sky using time-cycle colours, horizon fog convergence, sun halo, night stars on High. Persistent key: `[Rendering] AceSkyQuality` (`0` auto / low on Intel, `1` low, `2` high) |
| **Ace Rain** | `8cae1855`, `284c57b7` | 3 depth-tested rain layers (2 on low), roof/bridge thinning, velocity-stretched streaks, game-time/slow-mo aware, tapered lightning bolts & moderated ambient flash |
| **Ace Clouds** | `8cae1855` | Single world-anchored cloud layer at `900 m` (requires Ace Sky), weather-driven cover, occludes sun halo/flare/glint/wet-sand highlight, fades out `600–850 m` |
| **Lens Flare & 3D Grass** (`ACE_LENS_FLARE`, `ACE_GRASS`) | `759916a9`, `e62be5f1` | Occlusion-queried sun flare & 3D grass tufts on vanilla grass surfaces (D3D9) |

### Rebuilding HLSL Shaders

Embedded bytecode lives in `src/extras/shaders/obj/`. After editing HLSL, run from `src/extras/shaders` with Windows SDK `fxc.exe` (and `pwsh`) available, then rebuild `reVC`:

```cmd
make_hlsl.cmd terrain
make_hlsl.cmd sky
make_hlsl.cmd grass
make_hlsl.cmd          &:: rebuilds all targets incl. ocean_VS/PS
```

## 3. Vendored `librw` & D3D9 Diagnostics

Commit `ab8c43cd` tracks [`vendor/librw`](../vendor/librw) directly in Git (matching `Overheat999/librw` `4e2d24f`, upstream `0ad67ee` + D3D9 safeguards; license at [`vendor/librw/LICENSE`](../vendor/librw/LICENSE)). Commit `librw` edits alongside `reVC`.

- **Upgrading an old pre-migration checkout:** save local `librw` edits, then run `git submodule deinit -- vendor/librw` from the old commit before pulling.
- **Startup/device diagnostics:** failed immediate-mode locks skip the draw; failed native D3D8/D3D9 texture reads abort. Check `reVC_d3d9.log` in the working directory (up to 64 entries per process: operation, `hr`, `coop`, parameters, and reset failures).

### Streaming diagnostics (Windows, opt-in)

Regenerate the project to include `src/core/StreamTrace.cpp`. Define `STREAMING_DIAGNOSTICS` for the entire non-`MASTER` test target, not just the new file. In `Ctrl+M` > `Debug`, use `Stream: start`, then `Stream: stop + export`. Capture starts on the next `Idle` and stops at a frame boundary. Export writes `StreamTrace-*.csv` to the game root. A full buffer stops recording without writing; export manually, shorten the run and retest. A failed export keeps the data until a successful retry or process exit.

Run `python tools/stream_trace.py capture.csv --fps 60` on the saved CSV. Durations use monotonic microseconds. `self_us` excludes instrumented children on the game thread; do not add the worker's `io` duration to main-thread waits. `draw` and `show` time CPU submission, not GPU completion. Generation zero denotes a pre-existing or untracked resource.

The analyzer also accepts earlier captures without option markers. `island_tail` lists the TXD and its parents; `tail_parent` records dictionary ID, distance, lead and safety margin (distances in decimeters). Compare `tail_ready`, `tail_drop` and near misses by generation. `evict_choice` records original ID, suggested ID (-1 if none), visited nodes, eligible models and tier. An alternative is not an actual eviction in observation mode. `rotation_tick` sums eligible game milliseconds, not total route time. `fade_full` counts natural completions, not forced opacity. `pace` shows requested cap (0 if off), requested VSync, menu state and the refresh used for pacing (0 if not used); it does not measure monitor output.

For complete tail timings, start before crossing and record until the queue settles. `pending` counts open tail members at capture end, `interrupted` counts those open at a world reset, and `unpaired` counts completions or cancellations with no matching selection in the capture. These are not evidence of a successful or failed full group.

## 4. Asset Deployment Pipeline

Full asset layout and new-vehicle SOP: [`gamefiles/README.md`](../gamefiles/README.md) and [`gamefiles/gta3_models/README.md`](../gamefiles/gta3_models/README.md).

```powershell
# Inject gamefiles/gta3_models/*.dff|.txd into gta3.img/.dir (with SHA-256 readback),
# sync runtime data/configs/audio/paths/PEDS_EXT/nimitz, run vehicle_tables.py preflight,
# and idempotently register USS Nimitz in data/gta_vc.dat (backup: gta_vc.dat.nimitz_bak).
python utils/install_fixedwing_assets.py --release-dir "<Your GTA Vice City Dir>"
```

- **Key helpers:** `utils/export_fixedwing_assets.py` (discovers tracked `.dff`/`.txd` + `ground_vehicles.ini`), `utils/vehicle_tables.py` (cross-IDE/handling preflight), `utils/img_archive.py`, `utils/gxt/build.bat` (rebuilds `american.gxt` from `american_en.json` + `zh_cn_ui.json`).
- **Required `models/particle.txd` entries:** `shad_fighter`, `shad_f18`, `shad_dodo`, `shad_shamal`, `shad_mig29`, `shad_su27`, `shad_su25`, `shad_f5f`, `shad_f15e`, `ocean_normal`, plus the cleaned symmetric `corona` texture.
- **Neo Vehicle Pipeline:** default is enabled; if an old `reVC.ini` has `[Graphics] VehiclePipeline = 0`, set it to `1` (`NeoVehicleShininess = 0.9`, `NeoVehicleSpecularity = 0.8`).
- **Warnings:**
  - Never overwrite your local `models/gta3.dir` with `gamefiles/gta3_models/gta3.dir.ref`.
  - Code mods (`asi`/CLEO/limit adjusters) are unsupported; configure limits in `src/core/config.h`.
  - OpenAL dynamically allocates `SFX_BANK_0` and enforces `nLoopStart < nLoopEnd < nSize` when `nLoopStart > 0`.
  - Stock `gamefiles/data/main.scm` is tracked for reference and excluded from runtime copies (`8c3f8b56`).
