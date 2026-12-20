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

默认构建从 V2.1 秤板上的 ADS1232 采样，`J3` 的数据、时钟和启停分别接 ESP32 的 `GPIO34`、`GPIO25`、`GPIO26`（此外 V2.1 硬件已在 `J3` 接通 `GPIO33` 去皮键、`GPIO32` LED、`GPIO27` 蜂鸣器与 `GPIO35` 电池分压采样，待后续固件版本接入）。`-Simulated` 构建每约 100 ms 输出一个模拟样本，依次循环输出 `32`、`120032`、`−59968` 三组原始码，每组 20 个样本。

串口使用 115200 波特率。注释行以 `#` 开头，CSV 列为 `ms,source,status,raw_code,weight_status,filtered_mg,weight_g`。来源字段为 `ads1232` 或 `simulation`。有效样本标为 `ready`，超时、错过就绪或数据线异常分别标为 `timeout`、`missed_ready`、`data_line_fault`，异常行的原始码留空。

## 重量换算

[称重逻辑](ScaleFirmware/Weighing.h)接收空载码、砝码码和砝码克数，支持正、反两种接线极性。最近三个有效原始码取中间值，窗口未满时按最新有效样本换算。采样故障、ADC 饱和和更换标定后会清空窗口。

`filtered_mg` 以毫克保留滤波后的换算结果，`weight_g` 用于蓝牙的整数克重量字段。取整前重量的绝对值超过 `10000 g` 时报告超量程，串口保留诊断字段 `filtered_mg`，`weight_g` 留空。启动时读取本机保存的标定，取得有效样本但尚无标定时报告 `needs_calibration`。

## 两步标定

[标定控制器](ScaleFirmware/Calibration.h)接收采集空载、采集砝码和取消指令。每步先等待 500 ms，再采集连续 20 个有效原始码，采样跨度初值为 512 码，两点码差下限初值为 4096 码。等待上限为 10 秒。阈值需结合首板噪声复核。

砝码点验证成功后通过 [NVS](ScaleFirmware/CalibrationNvs.h) 保存完整记录，成功写入才切换重量换算。取消或断连时清除正在采集的点和未提交的空载点。真实和模拟标定使用各自的 NVS 命名空间。

模拟构建可在 115200 波特、带换行符的串口中输入 `raw <code>` 固定模拟原始码。取得 BLE 连接后，通过蓝牙执行标定，串口仍可使用 `raw` 和 `status`。未连接时可用串口命令 `zero`、`ref <grams>` 和 `cancel` 复核。标定日志以 `# calibration` 开头，状态码见 [BLE 协议](../android/ble-protocol.md)。

## BLE 通信

固件广播电子秤服务 UUID。设备名为 `Scale-XXXX` 或 `Scale-Sim-XXXX`，后缀取开发板 MAC 的末两字节。手机订阅重量 Notify 和标定结果 Indicate 后，可读取标定快照并发起标定。

重量通知目标间隔为 100 ms，丢失的调度周期跳过。日志 `# BLE notify` 中的 `ms`、`seq`、`status` 和 `queued` 分别表示提交时刻、采样序号、重量状态和蓝牙栈是否接受提交。空口频率用手机端时间戳复核。

[三周实施计划](../docs/project-plan.md)第 6 节记录了课程项目的模块划分。

- [ADC 采样](ScaleFirmware/AdcSampling.h)负责 ADS1232 时序、有符号 24 位原始码、失败重试和模拟采样。
- [称重换算](ScaleFirmware/Weighing.h)负责基础两点换算、滤波和量程状态。
- [两步标定](ScaleFirmware/Calibration.h)负责采样稳定判定和首版参数保存。多点分段修正属于后续课程功能。
- [BLE GATT 服务](ScaleFirmware/ScaleBleService.cpp)通过 Notify 推送重量，并回执两步标定命令。去皮属于后续课程功能。
- `recipe_alert` — 三步配料状态机，接近或达到目标时触发提示（蜂鸣器 + LED，避免重复提示）。手机端通过 `ble_service` 下发各步目标和每步去皮指令，固件回报当前步骤、进度及接近或达标状态。手机端显示每步目标、当前重量、剩余重量和进度。步骤切换方式及命令和状态字段 TODO(待确认)。

应用源码在 [ScaleFirmware/](ScaleFirmware/)，编译期检查和共用报文样例在 [tests/](../tests/README.md)。

烧录与开发板型号确认见 [ESP32 资料索引](../references/esp32/README.md)。
