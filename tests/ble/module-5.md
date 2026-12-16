# 模块 5 验收记录

验证日期为 2026-12-02。目标板为 `ESP32 Dev Module`。软件复核覆盖连接状态、调度、命令队列和回执。空口测试待 USB 开发板和手机就绪后进行。

| 检查 | 实际结果 |
| --- | --- |
| ADS1232 固件 | 编译成功，程序占用 1,099,207 字节，占默认应用分区约 83%。 |
| 模拟固件 | 编译成功，程序占用 1,098,763 字节，占默认应用分区约 83%。 |
| BLE 传输编译期验证 | 成功求值 8 条断言，覆盖订阅、串行回执、确认超时、队列溢出、重连隔离、100 ms 调度和序号回绕。 |
| 其他固件检查 | 成功求值 30 条协议、16 条采样、26 条称重和 11 条标定断言。新标定断言验证提交前丢失连接时沿用原参数。 |

## 接口行为

固件以 `Scale-XXXX` 或 `Scale-Sim-XXXX` 广播主服务，接纳一个活动连接。手机订阅后启用相应的 Notify 或 Indicate。重连后的有效重量来自这次连接建立后的新样本。

重量通知按 100 ms 调度，拥塞时跳过过期的发送。标定回执逐条提交给蓝牙栈，等待确认的阶段仍可继续轮询 ADC。确认超时 3 秒时断开连接。GATT 回调只处理协议数据与连接状态，主循环执行标定及 NVS 写入。 [Espressif GATT Server API](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/bluetooth/esp_gatts.html)

## 复核命令

```powershell
pwsh -NoProfile -File './firmware/build.ps1'
pwsh -NoProfile -File './firmware/build.ps1' -Simulated
pwsh -NoProfile -File './firmware/build.ps1' -CheckBle -CheckCalibration -CheckWeighing -CheckSampling -CheckProtocol
```

检查源码见 [BleSessionChecks.cpp](BleSessionChecks.cpp)，本机日志和两种应用镜像位于 `.scale-build/review/ble/`。

## 待实板联调

1. 将模拟构建烧录到 ESP32。用 Android BLE 调试工具发现 `Scale-Sim-XXXX`，核对 [协议 UUID](../../android/ble-protocol.md)。启用重量 Notify 和标定结果 Indicate，读取一次标定状态。
2. 通过串口输入 `raw 32`，用写入并应答发送十六进制 `01 01 01 00 00 00`。核对请求 `1` 的采样中和空载成功回执。输入 `raw 120032`，发送 `01 02 02 00 E8 03`，核对请求 `2` 的成功回执和已保存状态。
3. 输入 `raw 60032`。在手机核对模拟来源、有效状态和重量字段 `F4 01`（`500 g`），连续记录至少 10 秒的收包时间。固件的 `# BLE notify` 日志用于对照提交时刻，手机接收间隔用于判断是否达到 10 Hz。
4. 在标定中途断连，确认设备重新广播。重连后重新订阅并读取快照，核对已保存修订号与清除后的暂存零点。观察首笔有效重量和期间的 ADC 超时或 `missed_ready`。

## 2026-12-03 复核补记

软件验收已确认。补充了连接、拒绝第二连接、断连原因、拥塞切换、回执发送和确认异常，以及主动断开原因的串口日志。连接时清零的是服务端描述符缓冲，通知和回执仍由客户端写入 CCCD 后按本次连接启用。

含诊断日志的 ADS1232 固件占 1,099,995 字节，模拟固件占 1,099,463 字节。重新编译通过原有 8 条 BLE 断言与 83 条回归断言。应用镜像和日志保存在 `.scale-build/review/ble-recheck/`。默认分区表有两个 1,310,720 字节的 OTA 应用槽，ADS1232 构建距单槽上限还有 210,725 字节。

CCCD 写入、特征句柄匹配、写入响应及 Indicate 确认要在实板上核对。联调时同时记录 `missed_ready`、标定结果和 `# BLE closing`。ADC 就绪观察门限为 20 ms，采样故障会结束当前标定步骤。若砝码步骤失败且连接仍在，固件保留本次空载结果，可重试砝码步骤。3 秒确认超时从发起 Indicate 后独立计时。
