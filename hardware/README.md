# 电子秤硬件与接线

当前制板版本为 **V2.0（2026-12-20，4 层板 + 锂电池充放电自动切换 + 嘉立创经济型 SMT 优化版）**。前端保留 `R4/R5 = 100 Ω` 与全比率测量架构，新增 `C23/C24 (1 nF)` 共模 EMI 滤波、XH2.54 防反接接插件、`TP4056 + Power-Path` 充放电管理及 `MT3608` 升压数字电源，并支持关总开关免拔板 USB 烧录。详细装配、SMT 清单与检查记录见 [V2.0 装配与检查记录](assembly.md)。

**V2.0 免拔板 USB 烧录方法**：将板边硬总开关 **`SW_PWR` 拨至 OFF**，直接用 USB 线连接 ESP32 开发板烧录；烧录完成后拔掉 ESP32 USB，再将 `SW_PWR` 拨回 ON 即可正常称重。

## 制板与贴片文件

送板使用 [V2.0 Gerber ZIP](fabrication/BLE_Scale_V2.0_Gerber.zip)（SHA-256 `177a4f87...`）。请核对预览中的顶层丝印为 `BLE SCALE V2.0 / INA333 + ADS1232 (SMT + LI-ION)`，四层铜皮均完整挖空 ESP32 天线区。配套文件包括：

- EDA 工程：[BLE_Scale.eprj2](BLE_Scale.eprj2)
- 完整 BOM（Excel）：[BLE_Scale_BOM.xlsx](BLE_Scale_BOM.xlsx)
- 嘉立创直传 BOM（UTF-8 CSV，含基础库/扩展库/手焊标注）：[BLE_Scale_V2.0_BOM_JLC.csv](fabrication/BLE_Scale_V2.0_BOM_JLC.csv)
- 嘉立创直传坐标（UTF-8 CSV）：[BLE_Scale_V2.0_PickPlace_JLC.csv](fabrication/BLE_Scale_V2.0_PickPlace_JLC.csv)（原生导出备份：[BLE_Scale_V2.0_PickPlace.csv](fabrication/BLE_Scale_V2.0_PickPlace.csv)）

历史制板文件按 [Git 标签及版本记录](CHANGELOG.md) 取回。工作区保留一套当前版本文件。

[ESP32 直插对位图](ESP32_Alignment.pdf)沿用 V1.4 的排母位置（`J3/J5` 坐标与排距未变），按 100% 打印。详见[装配与检查记录](assembly.md#实物对位)。

板上 BOM 覆盖装在主板上的 74 颗器件。ESP32 开发板、带保护板 3.7 V 锂聚合物电池（PH2.0-2P）、称重传感器、外接 5 V 有源蜂鸣器和 M3 安装五金另行核对。

## 嘉立创 4 层板 + 经济型 SMT 建议选项

- **PCB 工艺**：4 层板、绿色阻焊、1.6 mm 板厚、默认层压 `JLC04161H-7628`、1 oz 铜厚（`100 × 80 mm`，满足嘉立创下单助手 1–4 层免费打样券条件）。
- **SMT 工艺**：经济型 SMT、单面顶层贴片（全板贴片器件均在 Top 层），建议贴 2 片（余板留作备用）。
- **直插插件（6 颗）**：在 SMT 确认页取消勾选 `J3`、`J5`、`J_SENSOR`、`J_BAT`、`J4`、`SW_PWR`，收板后手工焊接（省去插件费）；`R3`（`C110774` 0805 1 kΩ 0.1%）可按页面实时扩展费自行决定代贴或手焊。

## 供电、充电与接口

- `J1`（USB-C）接入 5 V 充电器/适配器（建议 ≥ 1 A），经 `U5 (TP4056)` 以约 **545 mA**（`R14 = 2.2 kΩ`）给单节 3.7 V 锂电池充电；`D_CHG` 红灯表示充电中，`D_FULL` 绿灯表示充满。
- `J_BAT`（PH2.0-2P）接**自带保护板的 3.7 V 单节锂聚合物电池**。**插前务必用万用表核对电池插头正负极与板面 `+ / -` 丝印一致。**
- `Q2 (SI2301)` + `D3 (SS34)` 实现 Power-Path 自动切换：插 USB 时自动由 USB 供负载并独立充电，拔 USB 时无缝切换电池供电。
- `SW_PWR` 总开关合上后：`U4 (TPS7A2033)` 直接从升压前的 `VSYS_SW` 降压输出低噪声 `3V3_A`（模拟链路专用）；`U6 (MT3608)` 升压至约 `5.31 V`（`5V_SYS`），供蜂鸣器 `J4`、数字 LDO `U7 (AMS1117-3.3 → 3V3_D)` 及经防倒灌二极管 `D5 (SS34)` 输出 `ESP_V5 (≈ 5.0 V)` 给 ESP32。
- `J4`（XH2.54-2P）接额定电流不超过 20 mA 的外接 5 V 有源蜂鸣器。`SW1` 是去皮键，按下时 `GPIO33` 为低。[完整针序与对位检查](assembly.md#esp32-直插接口)

## 传感器和上电检查

`J_SENSOR`（XH2.54-4P）从 1 到 4 脚依次接 `E+`、`E−`、`S−`、`S+`。按传感器厂家资料核对线序、桥阻、灵敏度和允许激励。设计目标为 0–10 kg 单量程、5 g 分度，待样机验证。

首板上电前先目检贴片方向、手焊插件无连锡，并核对电池极性。先在不插开发板及传感器时插 USB 或接电池、拨开 `SW_PWR = ON`，逐级测量 `TP2`、`TP3`、`TP4`、`TP6`；全部正常后断电插入 ESP32 与传感器，再检查 `TP5` 及 ADC 原始码。

| 测试点 | 网络 | 预期 |
| --- | --- | --- |
| `TP1` | `GND` | 仪表公共参考地 |
| `TP2` | `5V_SYS` | 约 5.31 V（`MT3608` 升压输出，经 `D5` 后 `ESP_V5 ≈ 5.0 V`） |
| `TP3` | `3V3_A` | 约 3.30 V（`U4` 低噪声模拟供电，取自升压前 `VSYS_SW`） |
| `TP4` | `VBIAS` | 约 1.25 V（`REF3012` 偏置基准） |
| `TP5` | `AMP_OUT` | 理想空载约 1.25 V，受实际传感器零点偏移影响 |
| `TP6` | `3V3_D` | 约 3.30 V（板上 `U7 AMS1117-3.3` 独立产生，不依赖 ESP32 回送） |

ADC 使用通道 1、增益 1、10 SPS 和内部时钟。样机检查包括 PDWN 启动、DRDY/DOUT 就绪、每次转换的 SCLK 和大阶跃后的读数建立。[采样时序参考](https://www.ti.com/lit/ds/symlink/ads1232.pdf)
