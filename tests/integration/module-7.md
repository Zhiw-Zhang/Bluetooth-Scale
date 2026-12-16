# 模块 7 联调与验收

2026-12-03。第 6 模块的软件验收已确认。首版实测覆盖实时称重、两步标定、断连恢复及标定保存。

## 本机状态

接入开发板后，Windows 新增 Silicon Labs CP210x 串口 `COM15`。esptool 已识别芯片为 ESP32-D0WD-V3（v3.1），检测到 4 MB Flash，与联调包的烧录目标一致。设备识别和真机串口日志保存在 `.scale-build/review/module7/bench-com15/`。

Windows 上的 ADB 已能启动。Mate 70 Pro 通过 USB 只枚举出文件传输接口，卓易通中的 Android 实例未出现在 ADB 设备列表。手机端启动和操作结果由用户现场反馈，BLE 和标定回执同时由 ESP32 串口记录。

ADS1232 和模拟固件均已重新编译，程序占用分别为 1,099,995 和 1,099,463 字节。已经按包内 `flash_args` 离线合并两套烧录文件，结果分别与 Arduino 输出一致。压缩包内 13 个有效载荷已逐个核对 SHA-256。构建日志和清单位于 `.scale-build/review/module7/`。

COM15 已烧录模拟固件，四个写入区域均通过 esptool 校验。高速整段读取原闪存时中断，改用分段读取，保留了四个受烧录影响的完整扇区范围及其 SHA-256。串口确认协议 v1、广播名 `Scale-Sim-DC85`、初始未标定。已用 `raw 32` 固定空载，并观察到连续有效模拟样本。

## Android 启动问题

Mate 70 Pro（HarmonyOS 7.0.0.111 SP12）通过卓易通运行 Android APK。0.1 版从桌面和卓易通应用列表打开均立即退出。诊断包在手机上捕获的调用栈为 `MainActivity.onCreate → applySystemBarColors → PhoneWindow.getInsetsController`。当时系统的 `DecorView` 还未创建，读取控制器触发 `NullPointerException`。

0.1.1 版在应用主题中声明系统栏样式。Android 9 项单元测试通过，APK 签名与 0.1 一致。用户已在同一台 Mate 70 Pro 上确认能打开主界面。构建和故障资料位于 `.scale-build/review/module7/android-crash/`。BLE 和两步标定继续在下表记录。

## 刷机与安装

本机联调包为 `.scale-build/module7/scale-first-release.zip`，包含 Android 调试 APK 0.1.1、模拟和 ADS1232 两套烧录文件，以及文件校验值。每套固件含引导程序、分区表、OTA 启动记录、应用镜像和该次构建生成的 `flash_args`。

1. V1.5.1 先断开 J1、J2 和开发板 USB，再拔下 JP2，取下开发板单独连接 USB 数据线。核对模组和 USB 转串口芯片丝印，确认插入后新出现的 USB COM 口。 [开发板资料](../../references/esp32/README.md)
2. 用包内 `simulation/` 起步，在该目录运行包内说明给出的命令，将 `COMx` 换成上一步确认的端口。镜像目标为经典 ESP32、4 MB Flash。已有开发板程序需要保留时先备份。两套烧录文件按各自目录使用，换版也用对应目录。
3. 安装 `app-debug.apk`（Android 8.0 及以上）。Android 12 及以上允许“附近设备”，Android 8 至 11 允许位置权限。串口以 115200 波特查看开机日志，手机搜索并选中相同后缀的 `Scale-Sim-XXXX`。

## 模拟联调

| 检查 | 操作与预期 | 结果 |
| --- | --- | --- |
| 烧录与启动 | 校验四个烧录区域；读取串口启动状态和模拟样本。 | 通过，广播提交成功 |
| 连接与首次数据 | 搜索并手动选秤。确认出现“模拟采样”，串口打印连接，手机收到标定快照和新重量。首次安装且设备未标定时提示“请先标定”。 | 通过。Mate 70 Pro 显示已连接 `Scale-Sim-DC85`、模拟采样及请先标定，ESP32 记录 Notify 提交成功。 |
| 两步标定 | 串口固定 `raw 32`，在 App 采集空载。成功后改用 `raw 120032`，录入 1000 g 并提交标定。保存成功后 `raw 60032` 应显示 500 g，`raw -59968` 应显示 −500 g。 | 通过。手机显示标定完成、500 g 和 −500 g。ESP32 快照为 `saved=1 revision=1`。 |
| 双向量程 | 按上述参数，用 `raw 1200032`、`raw -1199968` 核对 ±10,000 g。用 `raw 1200152`、`raw -1200088` 核对超出两端 1 g 时报告超量程。 | 通过。录屏确认两个边界均显示数值，超出任一端 1 g 时均清空数值并显示“超出量程”，最后回到 500 g。 |
| 断连与重连 | 分别在显示重量及标定第二步时断连。核对旧重量消失、10 秒窗口内重连同一台秤、窗口耗尽后出现手动入口。重连后标定从空载重新开始，已保存的修订号仍可查询。 | 称重中重启后自动重连通过。ESP32 启动约 5.4 秒后记录连接，用户确认手机自行恢复并显示 500 g。重连窗口耗尽和标定中断待实测。 |
| 取消与参数保持 | 第一步成功后取消，重新进入时砝码按钮需等待重新采集空载。重启后输入 `raw 60032`，查看 500 g 和原修订号。 | 重启保持通过。ESP32 读回修订号 1，手机再次显示 500 g。取消标定待实测。 |
| 发包和显示频率 | 连续记录至少 10 秒。固件目标 10 Hz 发包，手机数字变化目标至少 5 Hz。用日志统计，并在手机本机录屏核对界面。 | 通过。ESP32 向蓝牙栈提交速率为 10.0 Hz。Mate 70 Pro 录屏连续 12 秒观察到 120 次数字变化，实测 10.0 Hz，最长相邻更新间隔为 120 ms。 |

### 频率取证

完成模拟标定后，让输入单向变化，每个样本改变 10 g。按本表标定参数，起始输入 `raw 48032`，每收到一行 `simulation,ready` 样本后，把码值增加 1200 并发送下一条 `raw`，连续运行至少 12 秒。串口命令要以换行符结束。记录串口和 Android 日志各自一段连续、已连接且在重量页的同次试验，保留原始日志。

关闭其他正在占用该 COM 口的串口工具。在另一个 PowerShell 窗口开始记录手机日志，然后替换下面的 `COMx` 并运行。

```powershell
$port = [IO.Ports.SerialPort]::new('COMx', 115200)
$port.ReadTimeout = 3000
$port.WriteTimeout = 3000
$code = 48032
try {
    $port.Open()
    $port.WriteLine("raw $code")
    $clock = [Diagnostics.Stopwatch]::StartNew()
    & {
        while ($clock.Elapsed.TotalSeconds -lt 15) {
            $line = $port.ReadLine()
            if ($line -match ',simulation,ready,') {
                $code += 1200
                $port.WriteLine("raw $code")
            }
            $line
        }
    } | Tee-Object -FilePath './esp32.log'
} finally {
    $port.Dispose()
}
```

在 ADB 已可使用、且连接安卓手机的电脑记录 `adb logcat -v brief -s ScaleBLE:D '*:S'`。从项目根目录调用统计脚本，将文件名替换为实际日志。

```powershell
pwsh -NoProfile -File './tests/integration/measure-refresh.ps1' -FirmwareLog './esp32.log' -AndroidLog './android.log'
```

输出分别是 ESP32 向 BLE 栈成功提交的速率、Android 收到的速率和前台数字变化速率。手机速率依据手机自己的单调时钟，前台数字变化只计实际更新的有效数字。ESP32 提交成功表示蓝牙栈接纳该包，结合手机接收日志核对传输情况。

统计脚本已用合成日志验证速率、失败提交过滤、空读数过滤、观察不足 10 秒及时间戳重置处理。此次手机环境使用原录屏逐帧验收显示刷新率。

本次 500 g 的 ESP32 串口记录为 `.scale-build/review/module7/bench-com15/android-011-midpoint-20261203-213411.log`，提交频率统计为同目录的 `android-011-midpoint-notify-rate.json`。双向量程和重启记录分别为 `android-011-weight-limits-20261203-213740.log`、`android-011-reboot-20261203-214125.log`。

录屏联调用 16 秒递增重量验证数值更新，再各保持 3 秒测试正负量程边界和两次超量程，最后回到 500 g。ESP32 在递增阶段记录 160 个不同重量，成功向蓝牙栈提交 160 包。串口原始证据为同目录的 `android-011-display-video-20261203-215216.log`。

原录屏 `mate70pro-android-011-display.mp4` 保存在同目录，已记录 SHA-256。以视频第 6.0–18.0 秒为统计窗，按原始帧时间戳比较重量数字区域，136 个录制帧内识别到 120 次数字变化。三个像素差阈值均得出同一结果。逐帧数据为 `mate70pro-android-011-display-frames.csv`，汇总为 `mate70pro-android-011-display-rate.json`，边界画面为 `mate70pro-android-011-weight-limits.png`。

## V1.5.1 实板联调

| 检查 | 操作与证据 | 结果 |
| --- | --- | --- |
| 上电与 ADC | 核对传感器线序、J3、跳帽和测试点。确认空载及加卸载的原始码和 AMP_OUT，记录 `timeout`、`missed_ready`、`data_line_fault` 及恢复时刻。 | 待实测 |
| 两步标定与恢复 | 用可信砝码完成 App 两步标定。记录每步耗时、标定回执、确认超时和 NVS 保存前后的 ADC 间隔。重启后重复测量，核对修订号。 | 待实测 |
| 称重与误差 | 记录零点与量程内逐点加卸载的 `raw_code`、`filtered_mg` 和手机显示值，按课程计划核对误差、重复性及偏载，保留实测值。 | 待实测 |

V1.5.1 按 [打板与接线说明](../../hardware/README.md) 的上电步骤操作。ADC 就绪观察门限为 20 ms，关联固件 `missed_ready`、`# calibration` 和 `# BLE closing` 的时间线复核。实测日志与录像按 [测试目录规则](../README.md) 保存。
