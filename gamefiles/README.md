# gamefiles — 自定义资产 / 配置源

本目录是 reVC 这个 fork **受 Git 跟踪**的自定义资产与配置源，不包含完整游戏；配合你自己的正版
GTA: Vice City 安装即可还原本 fork 的玩法（战机、武器、海洋着色器、HUD、中文等）。

部署统一走 [`utils/install_fixedwing_assets.py`](../utils/install_fixedwing_assets.py)（底层依赖
[`utils/img_archive.py`](../utils/img_archive.py)），按两类处理：

1. `gta3_models/` 下的 `.dff` / `.txd` → **增量注入** `models/gta3.img`，并更新 `models/gta3.dir`，
   写入后做 1:1 SHA-256 回读校验；
2. 其余运行文件（`gta3_models/`、参考索引 `gta3_models/gta3.dir.ref`、`*.md` 说明文档，以及 `data/paths/` 中的原版 `flight*.dat` / `spath0.dat` 除外）→ 按相对路径**原样复制**到游戏运行目录（自制 `data/paths/route_*.dat` 会自动同步）。

```bash
python utils/install_fixedwing_assets.py --release-dir "<你的 GTA Vice City 目录>"
# 只注入模型：--models-only    只校验：--verify-only    预览：--dry-run
# 首次生成 20 款独立航空物理 INI（已存在时绝不覆盖用户调参）：--prepare-v53-physics
```

## 目录一览

| 路径 | 内容 | 部署方式 |
| :--- | :--- | :--- |
| [`gta3_models/`](gta3_models) | 10 架固定翼 `.dff` + `.txd`（fighter / f18 / su27 / mig29 / shamal / su25 / f5f / f15e / dodo / skimmer）、新增直升机（`uh60` / `ah6`，含 32-bit `1024×512` 深炭灰重绘 `ah6.txd`）、USS Nimitz 航母模型（`wnimitz*.dff` / `LODmitz*.dff` / 高清重绘 `wnimitz.txd`）及后续扩展载具 `.dff`/`.txd` | 注入 `gta3.img`（自动发现 + 预检） |
| [`gta3_models/gta3.dir.ref`](gta3_models/gta3.dir.ref) | 原版 `gta3.dir` 参考索引 | **仅参考，禁止覆盖本地 `models/gta3.dir`** |
| [`models/`](models) | `particle.txd`（`ocean_normal` 海面法线 + 各机型 `shad_*` 剪影）、`fonts_r.txd`、`frontend_*.txd`、`coll/vehicles.col`、`coll/nimitz.col` | 复制 |
| [`data/`](data) | `aircraft.ini`、`heli.ini`、`handling.ini`、`vehicle_handling.ini`（20 款独立航空物理 + 扩展载具物理表）、`boats.ini`（水上飞机/扩展船只 `%` 表）、`ground_vehicles.ini`（可选地面车辆/坦克模板与规格）、`default.ide`、`carcols.dat`、`freeroam_miami.scm`、`maps/nimitz/`（150 盏夜航灯 IDE + 动态 IPL）、`paths/` | 复制（校验跨 IDE/物理/INI 绑定，并幂等写入 `data/gta_vc.dat`；`paths/` 见下） |
| [`audio/`](audio) | 喷气 / 涡扇 / 机炮 / RWR / 干扰弹 / 121.5 Guard（13 条）+ 空战义警 `[VICE RADAR]`（16 条）通讯音效（`.wav`） | 复制 |
| [`TEXT/`](TEXT) | GXT 语言表（中 / 英等），可用 [`utils/gxt/gxt_tool.py`](../utils/gxt/gxt_tool.py) 重建 | 复制 |
| [`neo/`](neo) | Neo 渲染管线 tweaking table | 复制 |
| [`gamecontrollerdb.txt`](gamecontrollerdb.txt) | 手柄映射数据库 | 复制 |

> 授权：`gta3_models/`、`models/`、`TEXT/*.gxt`、`audio/*.wav` 为本 fork 自制或改造后的资产；
> 原版 GTA VC 数据（如 `data/paths/flight*.dat`、`spath0.dat`）再分发前请自行确认授权。

## `data/paths/` — 路径数据（自制走廊 + 原版分发备份）

`paths/` 包含本 fork 自制的 `R1 ~ R10` 空中走廊（`route_*.dat`）以及原版 `data\paths\` 的**分发 / 备份副本**。
游戏运行时只读自身运行目录下的该文件夹（例如 `bin\win-amd64-librw_d3d9-oal\Release\data\paths\`），**不会**直接读取本仓库这一份。

> `install_fixedwing_assets.py` 会**自动同步**本目录下的 `route_*.dat` 到 `<游戏目录>\data\paths\`，同时自动跳过原版 `flight*.dat` 与 `spath0.dat`（避免静默覆写玩家本地原版文件）。

### 实际调用位置

| 文件 | 加载点 | 说明 |
| :--- | :--- | :--- |
| `flight.dat` | `CPlane::InitPlanes()` — [src/vehicles/Plane.cpp:826](../src/vehicles/Plane.cpp#L826) | `LoadPath(..., loop = true)`，Airtrain 巨型机航线 |
| `flight2.dat` | `CPlane::InitPlanes()` — [src/vehicles/Plane.cpp:905](../src/vehicles/Plane.cpp#L905) | `loop = true`，Dodo 航线 |
| `flight2.dat` | `CAirUnitMgr::EnsurePatrolPathLoaded()` — [src/control/AirUnitMgr.cpp](../src/control/AirUnitMgr.cpp) | 环境机巡逻，`SamplePatrolPoint` 按距离采样 |
| `flight3.dat` | `CPlane::InitPlanes()` — [src/vehicles/Plane.cpp:911](../src/vehicles/Plane.cpp#L911) | `loop = false`，直升机航线 |
| `spath0.dat` | SCM `COMMAND_INITIALISE_OBJECT_PATH`（[src/control/Script6.cpp:1660](../src/control/Script6.cpp#L1660-L1666)）→ `CScriptPath::InitialiseOne(numNodes)` 拼 `data\paths\spath%d.dat`（[src/renderer/Fluff.cpp:1230](../src/renderer/Fluff.cpp#L1230-L1231)） | 仅当脚本传入 `numNodes = 0` 时命中 `spath0.dat` |
| `route_*.dat`（10 条，`R1 ~ R10`） | `CAirUnitMgr::EnsureCorridorsLoaded()` — [src/control/AirUnitMgr.cpp](../src/control/AirUnitMgr.cpp) | `R1 ~ R8` 单向走廊（`loop = false`）、`R9 ~ R10` 闭合盘旋环（`loop = true`），支持 `bReverse` 双向与航线单位驱动接口 |

### 文件格式

纯文本，由 `CPlane::LoadPath`（[src/vehicles/Plane.cpp:945](../src/vehicles/Plane.cpp#L945-L979)）及 `CAirUnitMgr` 解析：

- 第 1 行：节点数 `N`
- 第 2 .. N+1 行：`X Y Z`（空格分隔的浮点数）
- 第 N+2 行起：任意注释；读满 N 个节点即停止，**注释永远不会被解析**
  （`route_*.dat` 的 UTF-8 中文说明即利用此特性）

### 文件清单（仓库内统一为 LF 换行）

| 文件 | 大小 | SHA-256（前 16 位） | 来源 / 走廊模式 |
| :--- | ---: | :--- | :--- |
| `flight.dat` | 8,040 B | `A6892555704B5F03` | 原版 GTA VC 路径数据（LF；Windows CRLF 亦兼容） |
| `flight2.dat` | 3,455 B | `9FB15464EA51A429` | 原版 GTA VC 路径数据 |
| `flight3.dat` | 11,804 B | `7CFBCB61033EDBE3` | 原版 GTA VC 路径数据 |
| `spath0.dat` | 1,806 B | `ABFE9DA7E06A302B` | 原版 GTA VC 路径数据 |
| `route_se_airport.dat` | 1,897 B | `9E1AA5E510AB2534` | 自制 `R1`：东南外海→机场南湾→西外海（29 点，单向 `loop=false`） |
| `route_n_to_s_eastbay.dat` | 1,837 B | `DBA25D3F9426115C` | 自制 `R2`：北外海→东岸海湾→南外海（29 点，单向 `loop=false`） |
| `route_sw_port_low.dat` | 1,850 B | `4729DBACF5CFCE7F` | 自制 `R3`：西南外海→港口低空→东南外海（27 点，单向 `loop=false`） |
| `route_w_baxter_coast.dat` | 1,828 B | `640235A66496BD52` | 自制 `R4`：西北外海→Fort Baxter 西岸→西南外海（27 点，单向 `loop=false`） |
| `route_e_offshore_bvr.dat` | 1,837 B | `B41CD70AB3FF6385` | 自制 `R5`：东南外海→东岸远海 BVR→东北外海（29 点，单向 `loop=false`） |
| `route_nw_se_high.dat` | 2,005 B | `833B590170EA5250` | 自制 `R6`：西北外海→虾岛北湾高空→东南外海（33 点，单向 `loop=false`） |
| `route_central_bay_low.dat` | 2,104 B | `7D7A8C269EBBE143` | 自制 `R7`：中央水道低空穿岛走廊（35 点，单向 `loop=false`） |
| `route_east_beach_low.dat` | 1,776 B | `1DE03D40544E4A85` | 自制 `R8`：东海滩外侧掠海走廊（25 点，单向 `loop=false`） |
| `route_orbit_airport_west.dat` | 2,765 B | `C5213DE92F58B99A` | 自制 `R9`：机场西侧海面跑道型闭合盘旋（60 点，闭合 `loop=true`） |
| `route_orbit_eastbay_cap.dat` | 2,578 B | `48F55B58888477C7` | 自制 `R10`：东湾高空 CAP 跑道型闭合盘旋（60 点，闭合 `loop=true`） |
