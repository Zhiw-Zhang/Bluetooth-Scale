# 模块 6 验收记录

2026-12-03 完成 Android 软件构建与本机回归，用户已确认第 6 模块软件验收。ESP32 与 Android 真机空口和 V1.3 实物测量见 [模块 7 联调记录](../integration/module-7.md)。

## 软件核对

| 检查 | 软件结果 |
| --- | --- |
| 设备选择 | 只扫描广播中包含秤服务 UUID 的设备，按设备地址去重，由用户手动选择。连接后依次订阅重量 Notify、订阅标定 Indicate、读取标定状态。 |
| 重量显示 | 识别模拟来源，按 5 g 分度显示正负重量。待标定、数据不可用、超量程、断连和超过 1 秒未收到有效报文时显示状态或等待提示。 |
| 两步标定 | 先采集空载，再录入 1–10,000 g 的整数砝码质量。按请求号和步骤匹配回执，固件保存成功后提示完成。取消或断连会清掉本次未完成的步骤。 |
| 自动重连 | 前台断连后针对同一设备重试，共享 10 秒窗口。重连成功后重订阅、重读保存状态并等待新重量。窗口结束后可手动重连或换秤。 |
| 单元测试 | 3 个协议与换算测试、6 个标定与重连测试均通过，覆盖两步保存、旧回执、失败重试、取消、断连和重连时限。 |

源码见 [ScaleBleClient.kt](../../android/app/src/main/java/org/analogcircuit/scale/ScaleBleClient.kt)、[ScaleCalibration.kt](../../android/app/src/main/java/org/analogcircuit/scale/ScaleCalibration.kt) 和 [MainActivity.kt](../../android/app/src/main/java/org/analogcircuit/scale/MainActivity.kt)。

## 复核命令和产物

```powershell
pwsh -NoProfile -File './android/build.ps1' -Offline -OutputName android-module6
```

调试 APK 和两个单元测试 XML 位于 `.scale-build/android-module6/`。APK 为 868,605 字节，已通过 APK v2 签名校验。构建、签名和包信息日志位于 `.scale-build/review/android-app/`。最低 Android 8.0（API 26），目标 API 35。

## 真机联调

1. 将模拟固件烧录到 ESP32 并安装调试 APK。搜索并手动选择 `Scale-Sim-XXXX`。确认显示“模拟采样”，核对联调日志中的连接、订阅后读取的标定快照及新重量。Android 12 及以上授予“附近设备”权限，Android 8 至 11 授予位置权限。
2. 串口输入 `raw 32` 后点“采集空载”。显示空载已记录后输入 `raw 120032`，在 App 输入 `1000` 后点“采集砝码并标定”。确认 App 收到成功回执，再输入 `raw 60032`，显示应为 `500 g`。重启后重复输入 `raw 60032`，检查修订号及重量。
3. 分别在采集空载、等待砝码及砝码采集中拔电或断开蓝牙。确认重量清空，10 秒内恢复时重连同一设备并从空载重做，过期后出现手动重连入口。用此前的修订号核对已保存参数；成功回执丢失时也用快照核实提交结果。
4. 记录至少 10 秒的固件 `# BLE notify`、Android Logcat 标签 `ScaleBLE` 的 `weight_frame` 和 `weight_view`。以 `weight_frame` 时间戳统计接收频率，用持续变化且跨越 5 g 分度的输入统计 `weight_view changed=true` 的前台文本更新次数，并录屏核对。目标为 10 Hz 发包和至少 5 Hz 手机刷新。
5. 换 ADS1232 固件后记录正常称重及两步标定时的 `missed_ready`、标定回执和断连原因。CCCD、写入应答、Indicate 确认和第 5 模块提出的采样时序问题按实测验收。
