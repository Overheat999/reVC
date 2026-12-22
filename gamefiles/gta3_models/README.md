# 地面车辆资源

本目录中的每个车名对应一对同名文件：`.dff` 是模型，`.txd` 是贴图字典。
安装器只扫描本目录顶层，不要把它们移入车型子目录。运行时游戏从 `models/gta3.img` 读取车辆，不直接读取这里的文件。

## 车型与生成方式

在启用调试菜单的本项目版本中，按 **Ctrl + M → Collection** 选择下列车辆。
这 40 辆车使用独立 ID，车流类别为 `ignore`，没有固定刷新点，也不会取代原版车辆。

| ID | 文件名（不含扩展名） | 车型 | 当前外漆 |
|---:|---|---|---|
| 4810 | `cntach` | Lamborghini Countach | 轻度做旧，已调整悬挂 |
| 4811 | `tstar86` | Ferrari Testarossa | 轻度做旧，关键贴图 1024 |
| 4812 | `starion` | Mitsubishi Starion | 轻度做旧 |
| 4813 | `bmw535` | BMW 535i | 轻度做旧，关键贴图 1024 |
| 4814 | `cherok` | Jeep Cherokee | 中度做旧 |
| 4815 | `chgstock` | Dodge Charger Stock | 中度做旧 |
| 4816 | `fiat131` | Fiat 131 Abarth | 轻度做旧 |
| 4817 | `jalpa` | Lamborghini Jalpa | 轻度做旧 |
| 4818 | `gt40` | Ford GT40 | 轻度做旧，模型及底盘按 105% 适配 |
| 4819 | `roller` | Scarface Roller | 轻度做旧，使用轮型 253 |
| 4820 | `chall70` | Dodge Challenger 1970 | 中度做旧 |
| 4821 | `spy550` | Porsche 550 Spyder | 轻度做旧 |

### 第二批与军车

第 1–12 位见上表。第 13–36 位为第二批民车，第 37–40 位为军车。第 29 位为 FD3S 而非 FC3S，第 33 位为 Silverado，第 34 位为 Bronco。Camaro SS 350（4845）使用自带轮，轮径 0.712 m，保留原车身比例和双色材质；已修正轮组与法线、清理远景退化面、补齐 19 张贴图的 mipmap。轮心与 CAMARO69 悬挂参数配套，更新 DFF 时同步 vehicle_handling.ini。无需外置 ASI。

| 序号 | ID | 模型 | 车型 |
|---:|---:|---|---|
| 13 | 4822 | bmwm1 | BMW M1 E26 (1979) |
| 14 | 4823 | p911t | Porsche 911 Turbo 930 |
| 15 | 4824 | corvc3 | Chevrolet Corvette C3 (1969) |
| 16 | 4825 | forde150 | Ford E-150 Econoline Van |
| 17 | 4826 | elcamino | Chevrolet El Camino (1973) |
| 18 | 4827 | plym65 | Plymouth Station Wagon (1965) |
| 19 | 4828 | gt500kr | Shelby GT500KR (1968) |
| 20 | 4829 | dart71 | Dodge Dart Demon 340 (1971) |
| 21 | 4830 | ae86 | Toyota Sprinter Trueno AE86 |
| 22 | 4831 | mb560sel | Mercedes-Benz 560 SEL (W126) |
| 23 | 4832 | blazerk5 | Chevrolet Blazer K5 (1986) |
| 24 | 4833 | f288gto | Ferrari 288 GTO (1984) |
| 25 | 4834 | olds442 | Oldsmobile 442 (1970) |
| 26 | 4835 | ren11 | Renault 11 GTL (1983) |
| 27 | 4836 | transam | Pontiac Firebird Trans Am (1977) |
| 28 | 4837 | esprits3 | Lotus Esprit S3 (1981) |
| 29 | 4838 | rx7fd | Mazda RX-7 (FD3S) |
| 30 | 4839 | z31zx | Nissan Fairlady Z 300ZX (Z31) |
| 31 | 4840 | cobra427 | Shelby AC Cobra 427 (1965) |
| 32 | 4841 | p959 | Porsche 959 (1986) |
| 33 | 4842 | silvk10 | Chevrolet Silverado K-10 (1986) |
| 34 | 4843 | bronco80 | Ford Bronco (1980) |
| 35 | 4844 | miura | Lamborghini Miura P400 SV |
| 36 | 4845 | camaro69 | Chevrolet Camaro SS 350 (1969) |
| 37 | 4846 | m1025 | M1025 HMMWV |
| 38 | 4847 | m939 | M939A2 Truck |
| 39 | 4848 | m1a1 | M1A1HA Abrams |
| 40 | 4849 | m2a2 | M2 Bradley IFV |

### 第二批车漆维护

第一批（4810–4821）为参照，不改动。第二批每辆车的专属外漆使用 `vp<模型 ID>a`，保留 TXD 原纹理供非外漆材质使用。修改时同时核对 DFF、TXD 和 `ground_vehicles.ini`，不要只按原纹理名批量替换。

- 轻度做旧：BMW M1、911、Corvette、GT500KR、AE86、560 SEL、288 GTO、Esprit、RX-7、Z31、Cobra、959、Miura。
- 中度做旧：E-150、El Camino、Plymouth、Dart、K5、442、Renault 11、Trans Am、Silverado、Bronco、Camaro。Dart 副色面板另用 `vp4829b`，保留副色标记，单独调漫反射和环境反射，不与主色共用 UV 纹理。
- 军车（4846–4849）保留固定涂装，通过车身材质和专属纹理做哑光、积尘及边缘磨损，不启用民车换色逻辑。

**Infernus 是替换车**：`infernus.dff` 和 `infernus.txd` 覆盖游戏归档里的同名资源，沿用 ID 141 和原有车流规则。手动生成入口为 `Ctrl + M → Spawn → Spawn Infernus`。

这套资源保留动态换色、做旧贴图及引擎级车漆校准。Testarossa、Jalpa 和 Charger 使用漆面重建前的版本，不含试验性的反射替换、AO 和曲率烘焙。

## 安装与验证

使用与本仓库代码匹配的 reVC 可执行文件。关闭游戏，在仓库根目录运行以下 PowerShell 命令；若游戏装在别处，替换第一行路径。

```powershell
$game = "bin/win-amd64-librw_d3d9-oal/Release"
python utils/install_fixedwing_assets.py --release-dir "$game" --dry-run
python utils/install_fixedwing_assets.py --release-dir "$game"
python utils/install_fixedwing_assets.py --release-dir "$game" --verify-only
```

完整安装会同步 [gamefiles](../README.md) 中的其他运行资源，不是只安装汽车。若本地有改动，先备份目标目录中的 `models/gta3.img`、`models/gta3.dir` 和自定义配置、碰撞文件。归档和索引应成对恢复，**不要用 `gta3.dir.ref` 覆盖运行索引**。

## 配套文件

| 文件 | 作用 |
|---|---|
| [default.ide](../data/default.ide) | 模型 ID、贴图字典、物理键、车流类别及轮胎尺寸 |
| [vehicle_handling.ini](../data/vehicle_handling.ini) | 40 辆独立车的物理与悬挂参数 |
| [carcols.dat](../data/carcols.dat) | 每辆收藏车各 8 组主色和副色编号 |
| [ground_vehicles.ini](../data/ground_vehicles.ini) | 显示名称、音效来源、外漆贴图名和校色参数 |
| [vehicles.col](../models/coll/vehicles.col) | 整合后的车辆碰撞体 |

替换模型时，应保持 DFF 的可换色材质、TXD 内的外漆贴图名和配置中的 `PaintTexture`、`PaintLodTexture` 一致。仅调整校色参数时，可在同步配置后用 `Debug → Reload Ground Vehicle Specs` 重载；更换模型或贴图后重启游戏。

### 离线整理 GTA3.IMG

退出游戏并暂停资源安装。在仓库根目录执行，默认源为 Windows D3D9/OpenAL Release 的 `models`，也可用 `--source` 指定同时含有 `gta3.img` 和 `gta3.dir` 的目录。

```powershell
python -B utils/img_archive.py audit
python -B utils/img_archive.py repack --dry-run
python -B utils/img_archive.py repack --output ../vc-packed
python -B utils/img_archive.py verify --output ../vc-packed
```

`repack` 只写入新目录，不覆盖源文件。按 DIR 原顺序复制完整扇区（含填充），只更新偏移，并自动逐项核对名称、扇区数和 SHA-256。若中断或校验失败，不要使用残留输出。成功后备份原文件，再**成对替换** IMG 和 DIR，不能用 `gta3.dir.ref` 代替。换完可用 `verify --source <原备份目录> --output <游戏的models目录>` 复查。日常追加安装后不必立即重排。
