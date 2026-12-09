# gamefiles — 自定义资产 / 配置源

本目录是 reVC 这个 fork **受 Git 跟踪**的自定义资产与配置源，不包含完整游戏；配合你自己的正版
GTA: Vice City 安装即可还原本 fork 的玩法（战机、武器、海洋着色器、HUD、中文等）。

部署统一走 [`utils/install_fixedwing_assets.py`](../utils/install_fixedwing_assets.py)（底层依赖
[`utils/img_archive.py`](../utils/img_archive.py)），按两类处理：

1. `gta3_models/` 下的 `.dff` / `.txd` → **增量注入** `models/gta3.img`，并更新 `models/gta3.dir`，
   写入后做 1:1 SHA-256 回读校验；
2. 其余所有文件（`gta3_models/` 与参考索引 `models/gta3.dir` 除外）→ 按相对路径**原样复制**到游戏运行目录。

```bash
python utils/install_fixedwing_assets.py --release-dir "<你的 GTA Vice City 目录>"
# 只注入模型：--models-only    只校验：--verify-only    预览：--dry-run
```

## 目录一览

| 路径 | 内容 | 部署方式 |
| :--- | :--- | :--- |
| [`gta3_models/`](gta3_models) | 10 架固定翼的 `.dff` + `.txd`（fighter / f18 / su27 / mig29 / shamal / su25 / f5f / f15e / dodo / skimmer），共 20 项 | 注入 `gta3.img` |
| [`gta3_models/gta3.dir.ref`](gta3_models/gta3.dir.ref) | 原版 `gta3.dir` 参考索引 | **仅参考，禁止覆盖本地 `models/gta3.dir`** |
| [`models/`](models) | `particle.txd`（`ocean_normal` 海面法线 + 各机型 `shad_*` 剪影）、`fonts_r.txd`、`frontend_*.txd`、`coll/vehicles.col` | 复制 |
| [`data/`](data) | `aircraft.cfg`、`heli.cfg`、`handling.cfg`、`default.ide`、`carcols.dat`、`freeroam_miami.scm`、`paths/` | 复制（`paths/` 见下） |
| [`audio/`](audio) | 喷气 / 涡扇 / 机炮 / RWR / 干扰弹 / 121.5 通讯音效（`.wav`） | 复制 |
| [`TEXT/`](TEXT) | GXT 语言表（中 / 英等），可用 [`utils/gxt/gxt_tool.py`](../utils/gxt/gxt_tool.py) 重建 | 复制 |
| [`neo/`](neo) | Neo 渲染管线 tweaking table | 复制 |
| [`gamecontrollerdb.txt`](gamecontrollerdb.txt) | 手柄映射数据库 | 复制 |

> 授权：`gta3_models/`、`models/`、`TEXT/*.gxt`、`audio/*.wav` 为本 fork 自制或改造后的资产；
> 原版 GTA VC 数据（如 `data/paths/flight*.dat`、`spath0.dat`）再分发前请自行确认授权。

## `data/paths/` — 路径数据（分发备份）

`paths/` 是游戏 `data\paths\` 的**分发 / 备份副本**。游戏运行时只读自身运行目录下的该文件夹
（例如 `bin\win-amd64-librw_d3d9-oal\Release\data\paths\`），**不会**直接读取本仓库这一份。

> 目前 `install_fixedwing_assets.py` 的 `COMPANION_FILES` **不含**本目录，
> 因此它不会自动同步到 Release，需要手动复制到 `<游戏目录>\data\paths\`。

### 实际调用位置

| 文件 | 加载点 | 说明 |
| :--- | :--- | :--- |
| `flight.dat` | `CPlane::InitPlanes()` — [src/vehicles/Plane.cpp:826](../src/vehicles/Plane.cpp#L826) | `LoadPath(..., loop = true)`，Airtrain 巨型机航线 |
| `flight2.dat` | `CPlane::InitPlanes()` — [src/vehicles/Plane.cpp:905](../src/vehicles/Plane.cpp#L905) | `loop = true`，Dodo 航线 |
| `flight2.dat` | `CAirUnitMgr::EnsurePatrolPathLoaded()` — [src/control/AirUnitMgr.cpp:468](../src/control/AirUnitMgr.cpp#L468) | 环境机巡逻，`SamplePatrolPoint` 按距离采样 |
| `flight3.dat` | `CPlane::InitPlanes()` — [src/vehicles/Plane.cpp:911](../src/vehicles/Plane.cpp#L911) | `loop = false`，直升机航线 |
| `spath0.dat` | SCM `COMMAND_INITIALISE_OBJECT_PATH`（[src/control/Script6.cpp:1660](../src/control/Script6.cpp#L1660-L1666)）→ `CScriptPath::InitialiseOne(numNodes)` 拼 `data\paths\spath%d.dat`（[src/renderer/Fluff.cpp:1230](../src/renderer/Fluff.cpp#L1230-L1231)） | 仅当脚本传入 `numNodes = 0` 时命中 `spath0.dat` |
| `route_*.dat`（6 条） | **当前无代码引用** | AI 空中走廊设计数据（Corridor ID 1–6）；格式与 `CPlane::LoadPath` 完全一致，接入时无需改动格式 |

### 文件格式

纯文本，由 `CPlane::LoadPath`（[src/vehicles/Plane.cpp:945](../src/vehicles/Plane.cpp#L945-L979)）解析：

- 第 1 行：节点数 `N`
- 第 2 .. N+1 行：`X Y Z`（空格分隔的浮点数）
- 第 N+2 行起：任意注释；`LoadPath` 读满 N 个节点即停止，**注释永远不会被解析**
  （`route_*.dat` 的 UTF-8 中文说明即利用此特性）

### 文件清单

| 文件 | 大小 | SHA-256（前 16 位） | 来源 |
| :--- | ---: | :--- | :--- |
| `flight.dat` | 8,376 B | `46E1AFB8EB8CC7C5` | 原版 GTA VC 路径数据 |
| `flight2.dat` | 3,614 B | `CF2DDD832513E985` | 原版 GTA VC 路径数据 |
| `flight3.dat` | 12,290 B | `060CD5FAD77377DA` | 原版 GTA VC 路径数据 |
| `spath0.dat` | 1,886 B | `327FCFA5B3C12D2F` | 原版 GTA VC 路径数据 |
| `route_se_airport.dat` | 1,205 B | `3A642311435B910F` | 自制（Corridor 1） |
| `route_n_to_s_eastbay.dat` | 1,204 B | `BE6DF0BA2E8269D8` | 自制（Corridor 2） |
| `route_sw_port_low.dat` | 1,208 B | `F19DCEE851331AC3` | 自制（Corridor 3） |
| `route_w_baxter_coast.dat` | 1,209 B | `A0157E5CAC0F5AFD` | 自制（Corridor 4） |
| `route_e_offshore_bvr.dat` | 1,161 B | `74252630BADCC615` | 自制（Corridor 5） |
| `route_nw_se_high.dat` | 1,257 B | `B85C6FFE03576F28` | 自制（Corridor 6） |
