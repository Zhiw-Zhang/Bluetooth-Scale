# 模块 4 验收记录

验证日期为 2026-12-02。测试覆盖标定状态机、记录格式与模拟存储中的重启恢复。实体 ESP32 的 Flash 保存和断电恢复待测。

| 检查 | 实际结果 |
| --- | --- |
| ADS1232 固件 | 编译成功，程序占用 282,944 字节。 |
| 模拟固件 | 编译成功，程序占用 282,968 字节，包含模拟标定串口入口。 |
| 标定编译期验证 | 成功求值 10 条 `static_assert`，覆盖两步采集、报文回执、稳定超时、最小码差、ADC 故障、取消和断连。 |
| 保存与恢复 | 模拟存储验证成功保存、失败时继续使用上一组参数、重试、修订号回绕、新控制器重启加载和拒绝无效记录。 |
| 固件回归 | 成功求值 30 条协议、16 条采样、26 条称重断言。 |

## 初始采集规则

每步等待 500 ms 后，收集连续 20 个有效原始码。稳定窗口的最大码差为 512，窗口超限时从当前读数重新累计。两点平均码差至少 4096，采集等待上限为 10 秒。两个码值阈值需根据样机空载与加载噪声复核。

首次标定成功后修订号为 `1`。记录的 11 个字节包含格式版本、修订号、砝码克数和两个有符号 24 位码值。写入成功才更新重量换算。第二步失败可沿用本次空载点重试。取消和断连会丢弃暂存点，已保存记录仍可加载。真实和模拟构建各自使用 NVS 命名空间。 [Espressif Preferences API](https://docs.espressif.com/projects/arduino-esp32/en/latest/api/preferences.html)

## 复核命令

```powershell
pwsh -NoProfile -File './firmware/build.ps1' -CheckCalibration -CheckWeighing -CheckSampling -CheckProtocol
pwsh -NoProfile -File './firmware/build.ps1' -Simulated
```

有 ESP32 实板时，可以先用模拟构建独立验证 Flash 保存。串口以 115200 波特率、带换行符输入：

1. 输入 `raw 32`，再输入 `zero`，等到 `op=1 status=2`。
2. 输入 `raw 120032`，再输入 `ref 1000`，等到 `op=2 status=2 saved=1`。
3. 输入 `raw 60032`，确认输出约 `500 g`。复位或断电重新启动，确认启动状态仍为 `saved=1` 且修订号一致，再输入 `raw 60032` 复测。

实际秤板的稳定阈值、NVS 写入期间的采样间隔与复位恢复，及 BLE 端断连触发，需在联调时复核。检查源码见 [CalibrationChecks.cpp](CalibrationChecks.cpp)，本机构建日志与两种应用镜像位于 `.scale-build/review/calibration/`。
