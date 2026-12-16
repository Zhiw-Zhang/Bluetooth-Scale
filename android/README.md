# 手机端

首版采用原生 Kotlin Android App。可以搜索并手动选择电子秤，以 5 g 分度显示重量，以及通过“采集空载”和“采集砝码并标定”提交两点标定。App 在前台断连后清空显示，并在 10 秒内自动尝试重连同一设备。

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
