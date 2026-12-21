# 固件

首版 ESP32 工程入口为 [ScaleFirmware.ino](ScaleFirmware/ScaleFirmware.ino)，目标板为 `esp32:esp32:esp32`，使用已安装的 ESP32 开发板包 `3.3.12-cn`。报文定义见 [BLE 协议](../android/ble-protocol.md)。

从项目根目录构建。使用 PowerShell 7 和 Python 3。构建脚本会自动探测 `PATH`、`$env:ARDUINO_CLI` / 常见安装目录下的 `arduino-cli`，以及 `$env:ARDUINO_DIRECTORIES_DATA` / `%LOCALAPPDATA%\Arduino15` 目录，也可用 `-ArduinoCli` 与 `-InstalledArduinoData` 显式覆盖；默认直接复用本机已安装的 Arduino 板卡包（不再整份复制数 GB 文件，如需隔离到项目内可加 `-CopyPackages`），编译产物与缓存位于 `.scale-build/arduino/`。

```powershell
pwsh -NoProfile -File './firmware/build.ps1'
pwsh -NoProfile -File './firmware/build.ps1' -Simulated
pwsh -NoProfile -File './firmware/build.ps1' -CheckBle -CheckCalibration -CheckWeighing -CheckSampling -CheckProtocol
```

带检查选项的构建会在编译成功后输出各模块的 `static_assert` 数量。断言在编译期间求值。

## ADC 原始码

默认构建从 V2.2 秤板上的 ADS1232 采样，`J3` 的数据、时钟和启停分别接 ESP32 的 `GPIO34`、`GPIO25`、`GPIO26`。上电或唤醒后的首帧采样采用 **26 个 SCLK 脉冲触发 ADS1232 内部零点自校准（Offset Calibration）**，后续连续读数使用标准 25 个 SCLK 脉冲。`-Simulated` 构建每约 100 ms 输出一个模拟样本，依次循环输出 `32`、`120032`、`−59968` 三组原始码，每组 20 个样本。

串口使用 115200 波特率。注释行以 `#` 开头，CSV 列为 `ms,source,status,raw_code,weight_status,filtered_mg,weight_g`。来源字段为 `ads1232` 或 `simulation`。有效样本标为 `ready`，超时、错过就绪或数据线异常分别标为 `timeout`、`missed_ready`、`data_line_fault`，异常行的原始码留空。

## 重量换算、三档量程与滤波

[称重逻辑](ScaleFirmware/Weighing.h)支持 **2–5 点分段线性标定** 与正/反接线极性，内置三档可切换分度模式：

- **自动多量程（默认，`AutoMultiInterval`）**：`0–3 kg` 自动采用 `1 g` 精密分度、`3–10 kg` 自动切换 `5 g` 标准分度，切换门限带迟滞（上切 `3050 g`、回落 `2950 g`），参照 GB/T 7722 多分度衡器规范。
- **精密 `1 g` 档（`Precision1g`）**：全量程 `1 g` 显示分度，启用 8 点深度平滑 + `±0.4 g` 施密特显示迟滞。
- **标准 `5 g` 档（`Standard5g`）**：全量程 `5 g` 显示分度，启用 4 点快速平滑 + `±1.5 g` 施密特显示迟滞。

滤波管线采用 **3 点中值滤波 + 自适应 4/8 点滑动平均**，当检测到负载阶跃超过 `15 g` 时立即清空滑动窗口以保持快速响应；采样故障、ADC 饱和和更换标定后会清空滤波窗。实板模式下开机稳定后自动执行 **±10% F.S（±1000 g）开机归零**，并内置 **GB/T 7722 温漂自动零点追踪（Zero-Tracking）**：空载稳态下对 `±0.45 g` 以内的缓慢漂移每秒步进 `≤ 0.15 g`（累计限幅 `±2 g`）追回零点，放入 `≥ 1 g` 物体时立刻停止追踪、不吞轻物。用户去皮/清皮在毫克空间独立叠加，不影响分段标定查表。

`filtered_mg` 以毫克保留滤波后的换算结果，`weight_g` 用于蓝牙的整数克重量字段。取整前重量的绝对值超过 `10000 g` 时报告超量程，串口保留诊断字段 `filtered_mg`，`weight_g` 留空。启动时读取本机保存的标定，取得有效样本但尚无标定时报告 `needs_calibration`。

## 多点分段标定

[标定控制器](ScaleFirmware/Calibration.h)接收采集空载（`1`）、采集砝码（`2`）、取消（`3`）、去皮/清皮（`4`）、切换档位（`5`）及追加分段标定点（`6`，最多 5 点）指令。每步先等待 500 ms，再采集连续 20 个有效原始码，采样跨度初值为 512 码，两点码差下限初值为 4096 码。等待上限为 10 秒。阈值需结合首板噪声复核。

标定点验证成功后通过 [NVS](ScaleFirmware/CalibrationNvs.h) 保存 v2 分段表记录（同时兼容写入 v1 遗留键），成功写入才切换重量换算。取消或断连时清除正在采集的点和未提交的空载点。真实和模拟标定使用各自的 NVS 命名空间。

模拟构建可在 115200 波特、带换行符的串口中输入 `raw <code>` 固定模拟原始码，并支持 `zero`、`ref <grams>`、`addref <grams>`、`tare`、`untare`、`mode <0|1|2>`、`recipe <grams>`、`cancel`、`status` 命令复核。标定日志以 `# calibration` 开头，状态码见 [BLE 协议](../android/ble-protocol.md)。

## 板载外设与低功耗（V2.2）

[外设驱动](ScaleFirmware/ScalePeripherals.h)已接入 V2.2 秤板 `J3` 全部交互、高侧电源自锁与双通道电源监测引脚：

- `POWER_HOLD (GPIO13 / J3-5)`：实板模式 `setup()` 首行即拉高自锁 `Q4/Q3`；关机时先等待 `SW1` 松开，再拉低 `GPIO13` 彻底断开 `VSYS_SW`（电池软关机待机 `~1.8 µA`；若板载 ESP32 正由电脑 USB 供电调试，则自动回退到 Deep Sleep）。
- `SW1 (GPIO33 / J3-12)`：消抖多功能键（经 `D6 BAV70` 隔离复用于硬件唤醒）：
  - **短按（`< 1.2 s` 松手）**：去皮 / 空载清皮；
  - **中长按（`1.2–4.0 s` 松手）**：循环切换三档量程；
  - **长按（`≥ 4.0 s` 鸣响后松手）**：触发硬关机切断 `Q3`（再次短按 `SW1` 立即开机）。
- `D1 (GPIO32 / J3-13)`：状态指示灯（配料告警优先；常规为广播慢闪、已连接常亮、低电量双闪）。
- `J4 (GPIO27 / J3-9)`：非阻塞有源蜂鸣器提示音（按键确认、标定成功、配料提示、超量程警示与关机确认）。
- `BAT_ADC (GPIO35 / J3-14)` & `USB_ADC (GPIO39 / J3-16)`：双通道 16 次均值采样（各 1:1 分压乘 2）；`GPIO35` 经 `Q5/Q6` 直采真实 `VBAT`（插 USB 充电时同样上报电芯真实电压与电量百分比），`GPIO39` 独立带迟滞检测 `USB_VBUS` 插拔状态（`≥ 4.0 V` 置位 / `< 3.7 V` 释放），通过 BLE 遥测特征值上报。
- **空闲硬关机**：实板模式下未插 USB、未连接 BLE 且重量变化平稳持续 5 分钟后，拉低 `ADS1232 PDWN` 并释放 `GPIO13 POWER_HOLD` 彻底切断整板电源，按 `SW1` 立即重新开机。

## BLE 通信

固件广播电子秤服务 UUID。设备名为 `Scale-XXXX` 或 `Scale-Sim-XXXX`，后缀取开发板 MAC 的末两字节。手机订阅重量 Notify、标定结果 Indicate 与可选遥测 Notify（`76bdb860-...`）后，可读取标定与遥测快照并发起去皮、换挡及多点标定。

重量通知目标间隔为 100 ms，丢失的调度周期跳过。日志 `# BLE notify` 中的 `ms`、`seq`、`status` 和 `queued` 分别表示提交时刻、采样序号、重量状态和蓝牙栈是否接受提交。空口频率用手机端时间戳复核。

[三周实施计划](../docs/project-plan.md)第 6 节记录了课程项目的模块划分。

- [ADC 采样](ScaleFirmware/AdcSampling.h)负责 ADS1232 时序（含上电 26-SCLK 自校准）、有符号 24 位原始码、失败重试和模拟采样。
- [称重换算](ScaleFirmware/Weighing.h)负责 2–5 点分段换算、三档量程切换、中值+自适应均值+施密特迟滞滤波、开机归零与去皮。
- [多点标定](ScaleFirmware/Calibration.h)负责采样稳定判定、2–5 点分段标定与 NVS 持久化，同时处理去皮与换挡命令。
- [外设与电源自锁](ScaleFirmware/ScalePeripherals.h)负责 `GPIO13` 高侧硬断电自锁、`SW1/D1/J4`、`GPIO35/39` 真实电量与 USB 监测及 5 分钟空闲硬关机。
- [BLE GATT 服务](ScaleFirmware/ScaleBleService.cpp)通过 Notify 推送重量、设备遥测与原始 ADC/零漂诊断，并回执标定/去皮/换挡/配料目标命令。
- [三步配料告警](ScaleFirmware/RecipeAlert.h)实现边沿防重触发状态机（`Below / Approaching / Reached / OverTarget`），联动板载 `J4` 蜂鸣器与 `D1` LED 声光提示。

应用源码在 [ScaleFirmware/](ScaleFirmware/)，编译期检查和共用报文样例在 [tests/](../tests/README.md)。

烧录与开发板型号确认见 [ESP32 资料索引](../references/esp32/README.md)。
