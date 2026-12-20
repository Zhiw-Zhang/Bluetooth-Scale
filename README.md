# 蓝牙电子秤（BLE Scale）

[English](README.en.md) · [硬件与接线](hardware/README.md) · [电路仿真](simulation/README.md) · [ESP32 固件](firmware/README.md) · [Android 客户端](android/README.md) · [BLE 协议](android/ble-protocol.md) · [验收测试](tests/README.md)

![Hardware](https://img.shields.io/badge/Hardware-PCB%20V2.1%20%284--Layer%20SMT%20%2B%20Li--ion%29-2ea44f)
![Frontend](https://img.shields.io/badge/Frontend-INA333%20%2B%20ADS1232%2024--bit-0969da)
![Firmware](https://img.shields.io/badge/Firmware-ESP32%20%28Arduino%203.3.12--cn%29-E7352C)
![Android](https://img.shields.io/badge/Android-Kotlin%20v0.1.1%20%28API%2026--35%29-3DDC84)
![Protocol](https://img.shields.io/badge/BLE%20Protocol-v1%20%2810%20Hz%20Notify%29-6f42c1)

一套面向模拟电子技术课程与开源复刻的全栈**蓝牙电子秤**项目，覆盖 **4 层 PCB 硬件设计（嘉立创 EDA 专业版 + 锂电池充放 + 经济型 SMT）**、**ngspice 前端稳定性仿真**、**ESP32 嵌入式固件**、**原生 Kotlin Android 客户端**，以及两端共享的 **BLE 二进制协议与跨端测试向量**。

项目以 **0–10 kg 量程 / 5 g 显示分度** 为设计目标（实物称重精度待 V2.1 贴片回板与砝码标定实测验证），强调独立模拟前端可分析性、低噪声模数电源隔离，以及通过软件模拟采样实现的无硬件提前联调能力。

---

## 核心设计指标

| 指标 | 设计目标 | 当前验证状态 |
| --- | --- | --- |
| 称重范围 / 显示分度 | `0–10 kg` / `5 g`（协议内精度 `1 g`，内部滤波精度 `1 mg`） | 软件换算与模拟联调通过；实物待测 |
| 精度 / 重复性 / 偏载 | 基本误差 `±5 g`（±1d）、重复性 `≤ 2.5 g`、偏载 `≤ 10 g` | 待首板焊接后用标准砝码实测 |
| 无线通信与刷新率 | BLE 4.2 发包 `10 Hz` / 手机显示刷新 `≥ 5 Hz` | 实机模拟联调实测双端 **`10.0 Hz`** |
| 连续稳定性 | 通电连续运行 `≥ 30 min` | 待实物样机验证 |

---

## 系统架构

系统采用**比率测量（Ratiometric）**思路：称重电桥激励与 `ADS1232` 参考电压共用同一路取自升压前的低噪声模拟 `3.0 V`（`3V0_A`，覆盖单节锂电完整放电区间直至 `3.05 V` 不进 Dropout），抵消电源缓慢漂移并规避升压开关纹波；模拟电源 `3V0_A` 与独立数字 `3.3 V`（`3V3_D`）完全分开，经完整 `Inner1` 地平面参考共地。

```mermaid
flowchart LR
    subgraph Power["充放电、路径切换与电源隔离"]
        J1["J1 USB-C 5V"] --> U5["U5 TP4056（≈545 mA 充电）"]
        U5 <--> JBAT["J_BAT PH2.0 3.7V 锂电池"]
        J1 --> PP["Power-Path 自动切源（Q2 SI2301 + D3 SS34 + R17 10kΩ）"]
        JBAT --> PP
        PP --> SW["SW_PWR 硬总开关"]
        SW -->|"VSYS_SW（升压前纯净电源）"| U4["U4 TPS7A2030（模拟 LDO 3V0_A）"]
        SW -->|"R25/R26 100kΩ + C25 100nF"| VBATADC["BAT_ADC → J3-14 (GPIO35)"]
        SW --> U6["U6 MT3608 升压（5V_SYS ≈ 5.31V）"]
        U6 --> U7["U7 AMS1117-3.3（独立数字 3V3_D）"]
        U6 -->|"D5 SS34 防倒灌"| ESP5V["ESP32 5V 输入（≈ 5.0V）"]
    end

    subgraph Analog["模拟前端（全比率链路）"]
        LC["4 线全桥传感器（XH2.54-4P）"] -->|"R1/R2 100Ω + C1 + C23/C24 1nF"| INA["U1 INA333（R3=1kΩ 0.1%, G≈101）"]
        REF["U3 REF3012（VBIAS ≈ 1.25V, R7=10kΩ）"] --> INA
        INA -->|"R4/R5 100Ω + C2 100nF"| ADC["U2 ADS1232 24-bit ADC（CH1 / G=1 / 10 SPS）"]
    end

    subgraph Digital["主控、外设与手机端"]
        ADC <-->|"R22–R24 1kΩ 保护 · GPIO34/25/26"| ESP["外接 ESP32 开发板（直插 J3/J5 · 关 SW_PWR 免拔板烧录）"]
        IO["SW1 去皮键 · D1 LED · J4 5V 蜂鸣器驱动"] <--> ESP
        ESP <-->|"BLE 4.2 GATT v1（10Hz Notify + Indicate）"| APP["原生 Kotlin Android App（实时显示 · 两步标定 · 重连）"]
    end

    U4 -.->|"3V0_A 激励 & REFP"| LC
    U4 -.->|"3V0_A"| ADC
    U7 -.->|"3V3_D"| ADC
    VBATADC -.->|"ADC1 电量采样"| ESP
```

---

## 模块总览

### 1. 硬件 PCB 与电路仿真（[`hardware/`](hardware/README.md) · [`simulation/`](simulation/README.md)）

* **PCB 规格（V2.1）**：`100 × 80 mm` **4 层板**（满足嘉立创 1–4 层免费打样尺寸与工艺边界），共 77 个板上位号、45 个网络、95 颗过孔、152 个唯一钻孔（密度 19,000 孔/m²）；全部贴片器件集中于顶面，面向**嘉立创经济型单面 SMT** 优化（19 种 62 颗基础库 + 8+1 种 9 颗扩展库），仅留 6 颗防反接/排母直插插件手焊。
* **关键电路**：
  * **供电、充电与电量采样**：`TP4056`（≈ 545 mA 恒流充电）+ `SI2301/SS34/R17(10 kΩ)` Power-Path 自动切源 + `SW_PWR` 硬总开关；模拟 LDO 选用 **`TPS7A2030`（`3.0 V` / `3V0_A`）** 直接取自升压前纯净 `VSYS_SW`（电池低至 `3.05 V` 仍稳压不掉出），另经 `R25/R26 (100 kΩ)` + `C25 (100 nF)` 分压接入 `J3-14 (GPIO35 / ADC1)` 采样电池电压（关机零漏电）；`MT3608` 5.31 V 升压专供数字侧（独立 `AMS1117-3.3` + `D5 SS34` 防倒灌 `ESP_V5` + `J4` 蜂鸣器）；`J3.19` 悬空 + `R22–R24 (1 kΩ)` 串阻支持关总开关免拔板 USB 烧录。
  * **模拟链路**：`C23/C24 (1 nF)` 共模 EMI 电容 + `INA333`（`R3 = 1 kΩ ±0.1%` 薄膜电阻，`G ≈ 101`）+ `REF3012`（1.25 V 零点偏置，预偏置负载 `R7 = 10 kΩ`）+ `R4/R5 = 100 Ω` / `C2 = 100 nF` RC 滤波 + `ADS1232`（内部时钟、通道 1、增益 1、10 SPS）。
  * **接口与可测性**：双排 `1×19`（2.54 mm 针距、25.40 mm 排距）直插现有 ESP32 开发板（4 层铜皮天线区 0% 真铜净空）；XH2.54/PH2.0 防反接座；板载 6 枚测试点（`TP1 GND`、`TP2 5V_SYS`、`TP3 3V0_A`、`TP4 VBIAS`、`TP5 AMP_OUT`、`TP6 3V3_D`）。
* **硬件版本说明**：
  * **当前工作区版（`V2.1`，2026-12-20）**：4 层板 + 单节锂电池充放电自动切换 + `3.0 V` 低压差模拟 LDO + `GPIO35` 电量采样 + 嘉立创经济型 SMT 优化版（Gerber SHA-256 `367fa7fa...`），原理图 ERC 0 错误、**PCB 严格 DRC 连续两次 0 项错误（`passed: true`）**、Excel/CSV 两份 BOM 料号完全一致。
  * **历史版本（`v1.3`–`v2.0`）**：早期 2 层手工焊接版（`v1.5` 曾打样）及 `v2.0` 初版均完整归档于 Git 标签，可按 [hardware/CHANGELOG.md](hardware/CHANGELOG.md) 随时导出。
* **ngspice 独立仿真**：使用独立 `ngspice 41` 与 TI 官方 `INA333` SPICE 模型复现了 V1.4 前端 `47 Ω` 串联电阻引发的持续振荡问题，并验证 `100 Ω` 对照组稳定通过（已合入 V1.5+），同时覆盖供电切换、蜂鸣器、LED 与去皮键仿真。

### 2. ESP32 固件（[`firmware/`](firmware/README.md)）

基于 Arduino CLI 与 ESP32 开发板包 `3.3.12-cn`（目标板 `esp32:esp32:esp32`），采用无外部第三方库的模块化 C++ 头文件架构（入口 [ScaleFirmware.ino](firmware/ScaleFirmware/ScaleFirmware.ino)）：

* **双数据源采样（[`AdcSampling.h`](firmware/ScaleFirmware/AdcSampling.h) · [`Esp32Ads1232Pins.h`](firmware/ScaleFirmware/Esp32Ads1232Pins.h)）**：
  * 默认模式直接驱动 `ADS1232`（`GPIO34 DOUT` / `GPIO25 SCLK` / `GPIO26 PDWN`），读取有符号 24 位原始码，并识别 `timeout`、`missed_ready`、`data_line_fault` 三类硬件故障。
  * `-Simulated` 模拟构建无需秤板即可每 ~100 ms 生成受控原始码，并开放 115200 波特串口指令（`raw <code>`、`zero`、`ref <grams>`、`cancel`、`status`），便于脱板联调 Android App。
* **滤波与称重换算（[`Weighing.h`](firmware/ScaleFirmware/Weighing.h)）**：3 点中值滤波，兼容传感器正/反接线极性；内部以有符号毫克（`filtered_mg`）保留中间精度，超 `±10,000 g` 报告 `over_range`；故障、饱和或标定变更时自动清空滤波窗。
* **两步标定与断电保存（[`Calibration.h`](firmware/ScaleFirmware/Calibration.h) · [`CalibrationNvs.h`](firmware/ScaleFirmware/CalibrationNvs.h)）**：每步先延时 500 ms 再采集连续 20 个样本，校验采样跨度（≤ 512 码）与两点码差（≥ 4096 码），仅在 NVS 写入成功后切换生效并递增修订号；实板与模拟模式使用独立 NVS 命名空间（`scale-cal` / `scale-sim-cal`），互不污染。
* **BLE GATT 服务（[`ScaleBleService.cpp`](firmware/ScaleFirmware/ScaleBleService.cpp) · [`BleSession.h`](firmware/ScaleFirmware/BleSession.h)）**：广播 `Scale-XXXX`（模拟模式 `Scale-Sim-XXXX`），以 100 ms 周期调度重量 Notify（丢包跳帧不堆积），处理标定命令 Write-with-Response 与 Indicate 回执（含 3 s 确认超时断连保护）。
* **编译期自检**：支持一键运行 **91 条 `static_assert`**（协议 30 / 采样 16 / 称重 26 / 标定 11 / BLE 8），直接对照跨端协议测试向量。

### 3. Android 手机端（[`android/`](android/README.md)）

轻量级原生 Kotlin 应用（包名 `org.analogcircuit.scale`，当前 `v0.1.1`，支持 **Android 8.0–15 / API 26–35**），不依赖重型第三方 UI 或 BLE 封装库：

* **设备发现与连接管理（[`ScaleBleClient.kt`](android/app/src/main/java/org/analogcircuit/scale/ScaleBleClient.kt)）**：按主服务 UUID 筛选周边电子秤并由用户手动选择；连接后自动发现服务、订阅重量 Notify 与标定 Indicate 并读取标定快照；前台断连时立即清空旧重量（避免误读过期数值），并在 10 s 窗口内自动重连同一设备。
* **称重显示与两步标定界面（[`MainActivity.kt`](android/app/src/main/java/org/analogcircuit/scale/MainActivity.kt) · [`ScaleCalibration.kt`](android/app/src/main/java/org/analogcircuit/scale/ScaleCalibration.kt)）**：以 5 g 显示分度展示重量，明确区分真实采样与模拟采样来源，清晰提示“待标定 / 数据不可用 / 超出量程”；引导用户依次完成“采集空载”与“采集砝码并标定”并展示回执状态与修订号。
* **跨端协议校验（[`ScaleProtocol.kt`](android/app/src/main/java/org/analogcircuit/scale/ScaleProtocol.kt)）**：与固件复用同一份 [v1-vectors.txt](tests/protocol/v1-vectors.txt) 测试向量，附带 9 项 JVM 单元测试（6 项标定状态回归 + 3 项协议编解码校验）。

### 4. BLE 协议 v1（[`android/ble-protocol.md`](android/ble-protocol.md)）

* 单主服务（`76bdb85c-...`）下设 3 个特征值，全部采用小端序二进制帧，拒绝版本号或长度不匹配的报文：
  * **重量通知（Notify，8 字节）**：版本 + 状态（有效 / 待标定 / 不可用 / 超量程）+ 单位 + 数据来源（ADS1232 / 模拟）+ `u16` 采样序号 + `i16` 有符号克重（`−10000` 至 `10000`）。
  * **标定命令（Write with Response，6 字节）**：版本 + 操作码（采集空载 / 采集砝码 / 取消）+ `u16` 请求编号 + `u16` 砝码质量（g）。
  * **标定状态与回执（Read / Indicate，8 字节）**：版本 + 操作码 + 10 种细粒度结果码（正在采样 / 成功 / 未稳定 / 码差过小等）+ 状态标志位 + 请求编号 + `u16` 持久化修订号。

---

## 编译与测试

在仓库根目录使用 **PowerShell 7** 运行构建脚本，构建产物与工具链缓存默认位于本地 `.scale-build/`。环境路径覆盖参数详见 [firmware/README.md](firmware/README.md) 与 [android/README.md](android/README.md)。

### 1. ESP32 固件构建与编译期检查

需要 Arduino CLI、ESP32 开发板包 `3.3.12-cn` 及 Python 3：

```powershell
# 构建默认实板固件（ADS1232 采样）
pwsh -NoProfile -File ./firmware/build.ps1

# 构建软件模拟固件（无需秤板即可联调 Android App）
pwsh -NoProfile -File ./firmware/build.ps1 -Simulated

# 运行全部 5 个模块共 91 条编译期 static_assert 自检
pwsh -NoProfile -File ./firmware/build.ps1 -CheckProtocol -CheckSampling -CheckWeighing -CheckCalibration -CheckBle
```

### 2. Android 客户端构建与单元测试

需要 JDK 17、Gradle 8.10.2 及 Android SDK（API 35 / Build Tools 35.0.0）：

```powershell
# 构建调试 APK 并运行全部 JVM 单元测试
pwsh -NoProfile -File ./android/build.ps1

# 已有依赖缓存时离线构建 / 仅跑单元测试
pwsh -NoProfile -File ./android/build.ps1 -Offline
pwsh -NoProfile -File ./android/build.ps1 -Offline -UnitTestsOnly
```

### 3. 模拟前端电路仿真复跑（可选）

将便携版 `ngspice 41` 与 TI `INA333` SPICE 模型放入 `simulation/.tools/` 后，在仓库根目录运行：

```powershell
python -B -X utf8 ./simulation/run.py --ngspice ./simulation/.tools/ngspice/bin/ngspice.exe --ina333 ./simulation/.tools/sbom310.zip
```

---

## 验证状态矩阵

| 验证维度 | 状态 | 关键证据与记录 |
| --- | --- | --- |
| PCB 规则与制造文件核对 | ✅ 已完成 | `V2.1` 严格 PCB DRC 连续两次 **0 项（`passed: true`）**，Gerber 四层铜皮/钻孔/天线净空区与飞针网表独立核对通过；见 [assembly.md](hardware/assembly.md) |
| 前端稳定性与外围仿真 | ✅ 已完成 | `ngspice 41` + TI `INA333` 模型验证 `100 Ω` 稳定通过，复现 `47 Ω` 振荡；见 [simulation/README.md](simulation/README.md) |
| 固件编译与协议/算法断言 | ✅ 已完成 | 实板与模拟固件均编译通过，91/91 `static_assert` 通过；见 [tests/README.md](tests/README.md) |
| Android 构建与单元测试 | ✅ 已完成 | `v0.1.1` APK 构建通过，9/9 JVM 单元测试通过；见 [module-6.md](tests/android/module-6.md) |
| 实机模拟联调（ESP32 + 手机） | ✅ 核心通过 | ESP32-D0WD-V3（`Scale-Sim-DC85`）+ 手机实测两步标定、±10 kg 边界、断电保存、自动重连，发包与显示刷新均达 **10.0 Hz**；见 [module-7.md](tests/integration/module-7.md) |
| 实板 SMT 回板与实物称重验收 | ⏳ 进行中 | `V2.1` 4 层经济型 SMT 制板包已就绪；待下单贴片、手焊 6 颗接插件、逐级上电核对测试点与标准砝码实测验收 |

---

## 路线图（Roadmap）

* **已完成（软件 v0.1 / 硬件 V2.1）**：
  * [x] 100 × 80 mm **4 层**模拟前端 + 单节锂电池充放电自动切换（`TP4056 + Power-Path + TPS7A2030 3.0 V + GPIO35 电量采样 + MT3608`）PCB 及经济型 SMT 文件
  * [x] ESP32 ADS1232 采样驱动 + 软件模拟采样源
  * [x] 3 点中值滤波、双向 10 kg 量程换算与两步标定 NVS 持久化
  * [x] BLE 协议 v1（10 Hz Notify + Indicate 回执）及跨端共用测试向量
  * [x] 原生 Kotlin Android 客户端（扫描选秤、5 g 显示、无线两步标定、10 s 自动重连）
* **后续迭代规划**：
  * [ ] `V2.1` 贴片回板、手焊 6 颗插件、测试点上电核对与标准砝码实测验收（数据归档至 `tests/`）
  * [ ] 固件补齐外设与算法：`SW1/D1/J4` 驱动、开机自动归零/去皮、复合滤波+5 g 迟滞、26-SCLK 自校准、`GPIO35` 电量采样与 5 分钟空闲休眠
  * [ ] Android 端补齐：`g / kg` 切换、无线去皮、标定入口保护、上次设备记忆重连、SQLite 历史记录与 CSV 导出
  * [ ] 课程加分功能：三步分步配料状态机与声光提示（`recipe_alert`：LED + 蜂鸣器）、多点分段标定与误差修正

---

## 仓库目录

```text
.
├── hardware/           # 当前 V2.1 嘉立创 EDA 工程、4 层 Gerber、BOM、坐标表、对位图与版本记录
├── simulation/         # ngspice 可复跑网表、运行脚本与稳定性/外围波形数据
├── firmware/           # ESP32 固件源码（ScaleFirmware/）与 PowerShell 构建/断言脚本
├── android/            # 原生 Kotlin Android 工程、构建脚本与 BLE 协议 v1 规范
├── tests/              # 跨端共用协议测试向量、模块 1–7 验收记录与实测数据存放目录
├── references/         # ESP32 开发板排针对照、烧录工具与公共参考资料
└── docs/               # 课程任务书、课程 PPT 原件与三周团队实施计划
```

---

## 安全提示与文档索引

* **供电、锂电池与烧录安全**：
  * `J_BAT`（PH2.0-2P）须接**自带保护板的单节 3.7 V 锂聚合物电池**；市售 PH2.0 电池插头红黑线序不统一，**插前务必用万用表核对正负极与板面 `+ / -` 丝印一致**。
  * **免拔板 USB 烧录**：将板边硬总开关 **`SW_PWR` 拨至 OFF** 后直接插 ESP32 USB 线烧录即可（`D5` 阻断 5 V 倒灌、`J3.19` 悬空、`R22–R24` 1 kΩ 串阻限流保护 ADC）；若需 `SW_PWR = ON` 同时插电脑抓串口，先用万用表确认手中 ESP32 开发板 USB `VBUS` 与 `V5` 排针之间确实装有防倒灌二极管。
* **复刻核对**：打样或装配前请先用 100% 比例打印 [ESP32 直插对位图](hardware/ESP32_Alignment.pdf) 核对实际开发板排距与方向，并核对称重传感器线序（`J_SENSOR` XH2.54-4P 由方形焊盘向上依次为 `E+、E−、S−、S+`）。
* **详细文档入口**：
  * 硬件接线与上电检查：[hardware/README.md](hardware/README.md) · [hardware/assembly.md](hardware/assembly.md) · [hardware/CHANGELOG.md](hardware/CHANGELOG.md)
  * 电路仿真说明：[simulation/README.md](simulation/README.md)
  * 固件与手机端说明：[firmware/README.md](firmware/README.md) · [android/README.md](android/README.md) · [android/ble-protocol.md](android/ble-protocol.md)
  * 课程计划与测试记录：[docs/project-plan.md](docs/project-plan.md) · [tests/README.md](tests/README.md) · [tests/integration/module-7.md](tests/integration/module-7.md)
