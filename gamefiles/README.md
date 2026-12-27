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

### 玩家制服扩展包

完整部署会同时复制 `data/ped_models.ini` 和 `models/PEDS_EXT.IMG`、`models/PEDS_EXT.DIR`，无需注入 `gta3.img`。
扩展包包含军装、两款 FBI 制服、消防服和 SWAT 制服。若目标目录已有自定义同名包，先成对备份；安装器按文件覆盖，不合并归档。
军装、FBI 和 SWAT 满足脚本的 `player6` 警服检查。消防服仅在穿戴期间防止普通引燃、火焰及燃烧瓶伤害，不改写永久奖励，也不阻止剧情脚本点火。

### 棕榈树群：近景、远景与碰撞

完整部署需同时更新程序、IMG 和 `data/maps/palms/`，不要只跑 `--models-only`。
`palms.dat` 每行是原模型 ID、原模型名、近景 ID、按树群中心计算的切换距离（米）。
6020–6083 保留给近景树群，`vcp<原模型ID>.dff` 使用现有 generic 纹理。
远景大建筑保留原贴片并配对普通近景实体；普通树群使用同一 DFF 的 L0/L1。
`palms.col` 每个木质盒只覆盖一根树干，外层包围盒仅供剔除，不是实心墙。
调整树位时同步修改近景、远景和 COL，并在高尔夫球场 (127.36, 624.62) 复查昼夜、飞行切换和树干两侧通行。

## 地面车辆

[`gta3_models/` 车辆清单与部署说明](gta3_models/README.md)收录 **36 辆独立民车 + 4 辆军车**（ID 4810–4849）及 **Infernus 原位替换**（ID 141），共 82 个 DFF/TXD 文件。
收藏车通过 `Ctrl + M → Collection` 生成，不加入 NPC 车流，不设置固定刷新点。Infernus 保留原车槽位和生成规则。
首次部署请运行上面的完整安装命令，不能只用 `--models-only`：车辆还依赖本目录中的 IDE、物理表、配色、地面车辆规格和碰撞体。

### 新车导入 SOP：从原始 Mod 到游戏验收

适用于普通四轮汽车。**先在项目外整备，再把通过检查的成品放进 `gamefiles/`，最后由安装器同步到游戏。** 不把下载包直接解压进游戏，也不要只改 `bin/`：下次同步会覆盖运行目录里的改动。

#### 1. 选槽位、留原件、做备份

- **独立收藏车（默认）**：从 `4810–4949` 选未占用 ID，跳过 `4850/4851`。查目标 `data/gta_vc.dat` 启用的所有 IDE、现有 IMG 文件名和物理键，不按清单末尾盲目加一。安装器限制全部车辆合计不超过 320 条。已发布 ID 不随意重排，避免旧存档指向别的车。
- **原位替换**：例如 Infernus（141）。沿用原 ID、模型名、TXD 名、原版物理绑定和生成规则；按需调整原槽的轮径、碰撞和配置，不另建同名车或扩展物理行。下载包写着“替换 Infernus”不代表独立接入也要占用 141。
- 在仓库外按车型分开保存原包、工作副本、对比图、作者与来源、许可及改动记录。核对多版本差异（自带轮/公共轮、高清/低配、不同涂装），不要混搭不同版本的 DFF、TXD、COL。仅提取需要的资产和参数，不安装附带的插件或整包配置。
- 退出游戏。改源文件前保存当前工作副本（含未跟踪资产）；部署前备份目标运行目录，至少包括同一时点的 **`models/gta3.img` + `models/gta3.dir`**、安装器会覆盖的文件、`data/gta_vc.dat` 和将被重编的程序。记录 SHA-256，确认备份可读。安装器会同步整套资源，不只同步这一辆车。

#### 2. 离线整备模型与贴图

用支持 VC RenderWare 的工具打开 DFF/TXD/COL，在同一坐标系下检查。先留正侧、正前、后方、底盘和斜视图，修完用相同镜头对照。

| 检查项 | 处理与放行标准 |
|---|---|
| 尺寸与方向 | 对照同级原版车、角色身高及实车轴距，量车长、宽、高、轮距和前后悬。确需缩放时同步处理网格、层级偏移、轮心、座位、灯位、门轴、碰撞及物理尺寸，再复量；不要只放大车壳。 |
| 几何与法线 | 分开统计正常、损坏和远景网格的三角面及材质数。查反面、零面积面、破洞、重叠闪烁、异常法线和硬边。局部修正绕序与平滑组，不全车一键重算法线。高面数先查隐藏内构和重复件，减面后复查轮廓、UV、门缝及损坏件。 |
| 层级与活动件 | 对照 [车辆节点表](../src/modelinfo/VehicleModelInfo.cpp) 检查底盘、车门、引擎盖、后备箱、保险杠、完好/损坏件、座位、灯光和排气点。确认父子关系与旋转轴正确，别把活动件合并进车身。特殊机构单独验证，不照搬 Countach 的翻灯逻辑。 |
| 贴图与材质 | 逐材质核对 TXD 或公共字典中的纹理名、UV、透明通道、玻璃、灯罩、轮胎、车标和远景。保留可换色材质及反射；缺图先修引用。清晰度足够就保留原图，只有明显模糊的关键图再考虑升到 1024，复查文字、接缝、Alpha 和 mipmap。 |
| 风格 | 与同级原版车同光照对照。先排除法线、反射和材质错误，再调饱和度、亮度、黑位及漫反射。做旧按车型选用，不把阴影、高光或固定车色烘死在可换色区域。 |

#### 3. 轮胎、底盘、碰撞和悬挂联合适配

1. 对齐四个轮心 `wheel_lf_dummy`、`wheel_rf_dummy`、`wheel_lb_dummy`、`wheel_rb_dummy`。侧视检查轴距和轮拱中心，前后视检查轮距、轮胎宽度及左右对称；轮毂与轮胎同轴，转向和滚动不能偏心。
2. **只选一种轮型**。DFF 自带轮（如 `tstar86`）用 IDE 倒数第二列 `-1`，检查轮节点下确有可渲染网格；公共轮（如 `roller` 用 `253`）保留轮节点、去掉重复轮网格，扩展汽车可选 `237–239` 或 `250–256`。空节点配 `-1` 可能无轮，自带轮再挂公共轮会重叠。
3. IDE 最后一列是 `wheelScale`。按**含胎外径**而不是轮毂直径取初值；引擎在接地和滚动计算中用其一半作半径。自带轮要单独核对网格实测直径，不能指望改 IDE 自动修正网格。前后异宽车分别查轮宽和外沿，当前汽车行只有一个轮径字段。
4. 将本车 COL 记录改成最终模型名，叠加检查车身、底盘、车顶、车头车尾及包围范围。合入 [vehicles.col](models/coll/vehicles.col) 时只新增或替换目标记录，核对其他车型记录未丢失；不能用 Mod 附带的整库覆盖项目碰撞库。
5. 用同级、同驱动形式的车作物理起点。先校尺寸和重心，再调悬挂上下限、弹力、阻尼和前后分配，最后调抓地、转向、制动与动力。弹力须为正、阻尼非负、上限大于下限。平地静置、满舵、急刹、坡顶及落地都要检查；不要靠降低整车或改轮径掩盖错误的轮心或碰撞。

#### 4. 登记成品与生成入口

以下路径相对 `gamefiles/`，以已接入的 Testarossa 为例。示例是查列用的现有记录，**不要重复追加**：

```text
# ID, 模型, TXD, 类型, 物理键, 游戏名键, 动画, 车流类别, 频率, level, 组件规则, 轮模型, wheelScale
4811, tstar86, tstar86, car, TSTAR86, X4811, null, ignore, 10, 7, 0, -1, 0.714
```

| 位置 | 独立新车要做什么 |
|---|---|
| [gta3_models/](gta3_models/) | 顶层放同名小写 `.dff`、`.txd`，建议用简短 ASCII 字母和数字，主名不超过 19 字符。不要放备选版、旧版或测试车，安装器会自动发现。 |
| [data/default.ide](data/default.ide) | 在 `cars` 段的 `end` 之前加一行。第 5 列是物理键，第 6 列是唯一游戏名键（如 `X4811`，扩展车最多 7 字符、不能含下划线）。收藏车用 `ignore`，不加 IPL、脚本或固定生成器；不要靠频率填 0 禁止车流。 |
| [data/vehicle_handling.ini](data/vehicle_handling.ini) | 新增一条独立汽车基础物理行，首字段匹配 IDE 第 5 列。每车一键，不用迁移保留键 `V53_*`，也不要用 Mod 的整份 handling 文件覆盖项目配置。 |
| [data/ground_vehicles.ini](data/ground_vehicles.ini) | 用模型名作节名，如 `[tstar86]`。选相近的 `Inherit` 模板，设 `bIsTemplateOnly = 0`，核对 `NameEn`、`NameZh`、`AudioClone`。启用 `PaintCorrection` 时按实际外漆材质填 `PaintTexture` 和远景 `PaintLodTexture`，不要照抄样板车纹理名。 |
| [data/carcols.dat](data/carcols.dat) | 在车辆配色段按模型名登记主色/副色编号对，最多 8 组，使用现有调色板有效编号。实测换色只影响预期材质。 |
| [models/coll/vehicles.col](models/coll/vehicles.col) | 确认整合后的本车记录唯一，名称与 IDE 模型名一致。 |
| [src/core/re3.cpp](../src/core/re3.cpp) | 若要从 `Ctrl + M → Collection` 生成，仿照现有 `DebugMenuAddCmd("Collection", …)` 注册 `SpawnNamedCar("模型名")`，然后重编 Release。菜单不会自动扫描 INI；调试生成也不等于已实现购买或奖励。 |
| [车型清单](gta3_models/README.md) | 更新 ID、文件名、车型、轮型或特殊处理，同步本页统计。确认新文件出现在版本控制清单中。 |

#### 5. 预检、部署与回读

从**仓库根目录**运行 PowerShell。示例对应本项目 Windows x64 D3D9/OpenAL；其他安装位置修改 `$release`。先看预检结果，意外替换原车、覆盖本地调参或出现未计划的文件时先查清差异。

```powershell
$release = (Resolve-Path 'bin/win-amd64-librw_d3d9-oal/Release').Path
python -B utils/install_fixedwing_assets.py --release-dir "$release" --dry-run
if ($LASTEXITCODE) { throw '车辆预检失败' }
```

若改了 C++，在 VS 2022 开发者 PowerShell 中运行以下命令。已有工程可跳过第一行；仅更新资源、配置时无需重编。

```powershell
if (!(Test-Path 'build/reVC.sln')) { .\premake5.exe --with-librw vs2022; if ($LASTEXITCODE) { throw '工程生成失败' } }
MSBuild.exe build/reVC.sln /m /p:Configuration=Release /p:Platform=win-amd64-librw_d3d9-oal
if ($LASTEXITCODE) { throw 'Release 编译失败' }
```

确认备份和预检结果后执行完整安装；任何一步失败都停止，不带着半套文件启动游戏。

```powershell
python -B utils/install_fixedwing_assets.py --release-dir "$release"
if ($LASTEXITCODE) { throw '安装失败，检查是否需要成套回滚' }
python -B utils/install_fixedwing_assets.py --release-dir "$release" --verify-only
if ($LASTEXITCODE) { throw '资源回读失败' }
python -B utils/img_archive.py audit --source "$release/models"
if ($LASTEXITCODE) { throw 'IMG/DIR 结构异常' }
```

完整回读比对部署源与运行文件，但不能代替模型、碰撞和驾驶测试。追加后出现空洞或索引不连续不等于资源损坏；发布前按[离线整理步骤](gta3_models/README.md#离线整理-gta3img)重排并逐项校验。不要手工截断 IMG 或用 `gta3.dir.ref` 覆盖运行索引。

#### 6. 游戏验收与回滚

- **加载**：重启、读旧档、生成新车，再生成原版对照车。检查中英文名、引擎声、上下车、座位、车门、灯光、排气、碰撞和损坏件。收藏车另查车流及地图/脚本配置，确认没有新增自然生成入口。
- **外观**：同机位留前后、侧面、斜视和轮拱近照；晴天、阴影、夜间及远近切换各看一次。白模先查 TXD 与纹理名，车漆像纯填色先查法线、可换色材质和反射，远处跳色查 LOD。仅非结构调参可在同步后用 `Debug → Reload Ground Vehicle Specs`；换模型、轮型、物理或碰撞后重启。
- **驾驶**：平路起停、满舵倒车、急刹、路缘、坡道及高速变向。悬空或陷地按“轮心 → 实测外径 → IDE 轮径 → COL → 悬挂”排查。保存测试结论和已知问题，未实测的项目不要标为通过。
- **回滚**：退出游戏，按同一备份批次恢复 IMG/DIR、被覆盖的运行文件和程序；撤回本车对应的源资产、配置与菜单改动，保留其他工作。仅删除源 DFF/TXD 并重跑增量安装不会移除 IMG 旧条目。恢复后核对备份哈希，再用匹配版本的源目录执行回读和读档测试。

## 目录一览

| 路径 | 内容 | 部署方式 |
| :--- | :--- | :--- |
| [`gta3_models/`](gta3_models) | 10 架固定翼 `.dff` + `.txd`（fighter / f18 / su27 / mig29 / shamal / su25 / f5f / f15e / dodo / skimmer）、新增直升机（`uh60` / `ah6`，含 32-bit `1024×512` 深炭灰重绘 `ah6.txd`）、USS Nimitz 航母模型（`wnimitz*.dff` / `LODmitz*.dff` / 高清重绘 `wnimitz.txd`）及后续扩展载具 `.dff`/`.txd` | 注入 `gta3.img`（自动发现 + 预检） |
| [`gta3_models/gta3.dir.ref`](gta3_models/gta3.dir.ref) | 原版 `gta3.dir` 参考索引 | **仅参考，禁止覆盖本地 `models/gta3.dir`** |
| [`models/`](models) | `particle.txd`（`ocean_normal` 海面法线 + 各机型 `shad_*` 剪影）、`fonts_r.txd`、`frontend_*.txd`、`coll/vehicles.col`、`coll/nimitz.col` | 复制 |
| [`data/`](data) | `aircraft.ini`、`heli.ini`、`handling.ini`、`vehicle_handling.ini`（20 款独立航空物理 + 扩展载具物理表）、`boats.ini`（水上飞机/扩展船只 `%` 表）、`ground_vehicles.ini`（可选地面车辆/坦克模板与规格）、`properties.ini`（房产数据表）、`text.ini`（本分支的中英文本表）、`default.ide`、`carcols.dat`、`freeroam_miami.scm`、`maps/nimitz/`（150 盏夜航灯 IDE + 动态 IPL）、`paths/` | 复制（校验跨 IDE/物理/INI 绑定，并幂等写入 `data/gta_vc.dat`；`paths/` 见下） |
| [`audio/`](audio) | 喷气 / 涡扇 / 机炮 / RWR / 干扰弹 / 121.5 Guard（13 条）+ 空战义警 `[VICE RADAR]`（16 条）通讯音效（`.wav`） | 复制 |
| [`TEXT/`](TEXT) | GXT 语言表（中 / 英等）。`american.gxt` 用 [`utils/gxt/build.bat`](../utils/gxt/build.bat) 从 `american_en.json` + `zh_cn_ui.json` 重建；本分支自己的文本不在 GXT 里，在 `data/text.ini` | 复制 |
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
