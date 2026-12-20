# 手机端

采用原生 Kotlin Android App（最低 API 26，目标 API 35）。支持以下功能：

- **连接与稳定性**：按服务 UUID 搜索选秤、记忆上次连接设备（`SharedPreferences` 一键重连）、Android 8–11（API 26–30）扫描前自动检查系统定位开关并引导开启、优雅断开释放 `BluetoothGatt` 规避 `status=133`、前台断连立即清空读数并在 10 秒内自动重连，以及完整 `configChanges` 配置防旋转/切深色模式断连。
- **三档量程与实时称重**：支持 **自动多量程**（`0–3 kg @ 1 g`，`3–10 kg @ 5 g` 带迟滞）、**精密 `1 g`** 与 **标准 `5 g`** 三档切换；提供无线 **去皮 / 清皮**、**`g / kg` 单位切换**，以及实时电池电量/电压徽标（兼容无遥测特征值的首版固件）。
- **受保护多点标定**：标定面板默认折叠并带口令锁（`1234` 或长按解锁），支持先完成两点基础标定（采集空载 → 采集砝码），再继续 **追加分段标定点（最多 5 点）** 修正非线性。
- **三步智能配料助手（`recipe_alert`）**：内置烘焙 / 手冲咖啡 / 实验三步配方预设并支持自定义 1–5 步，展示进度条、剩余克数与色标状态，点击“去皮进入下一步”自动联动板载蜂鸣器与 LED 声光提示（[ScaleRecipe.kt](app/src/main/java/org/analogcircuit/scale/ScaleRecipe.kt)）。
- **实时滤波波形与硬件 ADC 诊断**：纯原生 `Canvas` 绘制近 30 秒重量波形（含配料目标虚线参考）与峰/谷/均值/抖动 P-P 统计（[WeightChartView.kt](app/src/main/java/org/analogcircuit/scale/WeightChartView.kt)）；可展开查看固件原始 ADC 码、噪声峰峰值（codes）及温漂零点追踪补偿量（mg）。
- **称重历史与 CSV 导出**：内置本地 SQLite（[ScaleHistoryStore.kt](app/src/main/java/org/analogcircuit/scale/ScaleHistoryStore.kt)）保存称重记录（含时间戳、克重、档位、去皮标记与来源），并支持一键导出/分享 CSV 文件。

固件与 App 共用 [BLE 协议 v1](ble-protocol.md) 和 [报文样例](../tests/protocol/v1-vectors.txt)。

## 构建与测试

Android 工程当前以 API 35 构建，最低 API 26。真机兼容性在 App 联调阶段核对。构建脚本使用项目内的 JDK 17、Gradle 8.10.2、Android SDK API 35 和 Build Tools 35.0.0，路径依次为 `.scale-build/jdk/`、`.scale-build/gradle/` 和 `.scale-build/android-sdk/`。

从项目根目录生成调试 APK，并运行协议及 App 状态测试。首次构建下载 Gradle 依赖，缓存位于 `.scale-build/gradle-user/`。

```powershell
pwsh -NoProfile -File './android/build.ps1'
```

已有依赖缓存时可以带 `-Offline`。Windows 构建在项目内的纯英文临时路径执行，APK 和单元测试 XML 复制到 `.scale-build/android-output/`。

只运行单元测试时使用 `-Offline -UnitTestsOnly`，测试 XML 输出到 `.scale-build/android-test-output/`。可以用 `-OutputName android-module6` 将产物保存到 `.scale-build/android-module6/`。

## 通信验证记录

BLE 抓包与通信日志作为通信验证记录，单独存放在 [测试数据目录](../tests/data/)。

安装、模拟标定和带时间戳复核步骤见 [模块 6 验收记录](../tests/android/module-6.md)。非 CSV 原始数据的命名规则见[测试 README](../tests/README.md)。
