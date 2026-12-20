# 项目工作约定

- 仿真和其他任务所需的临时工具、依赖、缓存及中间输出放在当前项目目录内。任务完成后，先确认项目所需的源码、配置和有保留价值的结果已经保存，再清理可重建的临时文件。

# 工程事实卡 · 蓝牙电子秤

## 器件与平台

- 称重传感器 → EMI 共模电容 `C23/C24 (1 nF)` + `INA333` 仪表放大（`R3 = 1 kΩ`、0.1%，`G ≈ 101`）→ `ADS1232`（通道 1，增益 1，10 SPS，内部时钟）→ 外接现有 ESP32 开发板（实物型号、USB 转串口芯片待插板确认；参考板型 GOOUUU-ESP32（CP2102）/ CH340C）
- 当前工作区版本：**V2.0（4 层板 + 锂电池充放电自动切换 + 嘉立创经济型 SMT 优化版）**，`100 × 80 mm`，4 层（`Top` / `Inner1 完整 GND` / `Inner2 电源+GND` / `Bottom`），74 个器件、44 个已连接网络、90 个过孔（147 个唯一钻孔）。
- 设计指标：10 kg 量程 / 5 g 分度（尚未经实物测量验证）

## 供电、充电与烧录

- `J1` = USB-C 5 V 充电与供电输入；`J_BAT` = PH2.0-2P 防反接单节 3.7 V 锂电池座（须配带保护板锂电池）；`J4` = XH2.54-2P 外接 5 V 有源蜂鸣器（≤ 20 mA）
- `U5 (TP4056)` + `R14 (2.2 kΩ)` 提供约 545 mA 恒流充电，配 `D_CHG`（红）/ `D_FULL`（绿）指示灯
- `Q2 (SI2301)` + `D3 (SS34)` 构成 Power-Path 电源路径自动切换：插 USB 时自动由 USB 供负载并独立给电池充电，拔 USB 无缝切换电池供电
- `SW_PWR (SS-12D00-G3)` 硬总开关控制 `VSYS → VSYS_SW`，后分两路：
  - 模拟 LDO `U4 (TPS7A2033)` 直接取自升压前纯净 `VSYS_SW` 输出 `3V3_A`（零开关纹波）
  - 升压 `U6 (MT3608)` + `L1 (4.7 µH)` + `D4 (SS34)` 升至约 5.31 V（`5V_SYS`），供 `J4` 蜂鸣器、数字 LDO `U7 (AMS1117-3.3 → 3V3_D)` 及经防倒灌 `D5 (SS34)` 输出 `ESP_V5 (≈ 5.0 V)` 给 ESP32
- **免拔板 USB 烧录**：`J3.19` 悬空、`D5 (SS34)` 阻断 5 V 倒灌、`R22/R23/R24 (1 kΩ)` 保护 ADC 数字线；烧录时仅需将 `SW_PWR` 拨至 `OFF`，直接插 ESP32 USB 即可烧录
- 测试点：`TP1 GND`、`TP2 5V_SYS (≈ 5.31 V)`、`TP3 3V3_A (≈ 3.3 V)`、`TP4 VBIAS (≈ 1.25 V)`、`TP5 AMP_OUT`、`TP6 3V3_D (≈ 3.3 V)`

## J3 与 J5 直插

- `J3` 对应 GOOUUU 参考板的 P2 信号排，`J5` 对应 P1 支撑排且全排悬空。两排均为 1×19、2.54 mm，排距 25.40 mm。
- `J3` 的 1 脚为 `ESP_V5`、6 脚为 `GND`、19 脚悬空（`3V3_D` 由板上 `U7` 独立产生）。控制和数据脚见 `hardware/assembly.md`。四层铜皮均完整挖空 ESP32 天线区。先做 1:1 实物对位。

## 关键文件

- 工程：`hardware/BLE_Scale.eprj2`（嘉立创 EDA 专业版 4.1.128）
- 仿真与结果：`simulation/README.md`
- 打板、SMT 与接线说明：`hardware/README.md`、`hardware/assembly.md`
- 开发板接线对照：`references/esp32/README.md`
- 编译 / 烧录：Arduino IDE 2.3.10 CLI + ESP32 开发板包 `3.3.12-cn`，目标板 `ESP32 Dev Module`，曾编译通过 BLE → Notify 示例。本机记录，无命令/日志留存；细节见 `references/esp32/README.md`。Arduino CLI：`D:\ZZW\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe`；FQBN：`esp32:esp32:esp32`；BLE Notify 示例：`%LOCALAPPDATA%\Arduino15\packages\esp32\hardware\esp32\3.3.12-cn\libraries\BLE\examples\Notify\Notify.ino`。完整编译命令和实物烧录仍待验证。

## 雷区

- V2.0 的 `R4/R5` 保持 100 Ω（已通过 V1.4 前端模型对照），新增 `C23/C24 (1 nF)` EMI 电容与 4 层完整参考地。ESP32 对位和实物稳定性待测。历史工程及制造文件可按 `hardware/CHANGELOG.md` 中的 Git 标签（`v1.3`–`v1.5.1`）取回。
- `归档/` 是 Git 忽略的单份本地存档，不是可清理的缓存
- `归档/电子秤/电子秤_INA333_ADS1232_V1.eprj2` 是早期 V1 工程；已删除的精确 V1.1 工程可从提交 `90655fd` 取回
- 市售 PH2.0-2P 锂电池插头正负极线序并不统一，接入 `J_BAT` 前务必用万用表核对与板面 `+ / -` 丝印一致
- 板上模拟 `3V3_A` 与数字 `3V3_D` 相互独立，未直接并联，仅单点/参考平面共地

## 挂起事项

- 教师是否接受首版"蓝牙仅 BLE 4.2"：TODO(待确认)（V2.0 已补齐单节锂电池为主 + USB-C 适配器自动充电切换）
- 历史 2 层首版 PCB 曾按 Git 标签 `v1.5`（2026-12-07 11:15，SHA-256 `01fbe49c...`）打板下单；因手工焊接难度高，已升级至 `V2.0` 4 层经济型 SMT 版，待下单贴片并手焊 6 颗直插接插件
- 实物开发板型号、USB 转串口芯片待插板确认
- 传感器灵敏度、桥阻、允许激励待实物到货核对
