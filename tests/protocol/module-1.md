# 模块 1 验收记录

验证日期为 2026-12-02。目标板为 `ESP32 Dev Module`（`esp32:esp32:esp32`），硬件接线以 V1.3 工程为准。

| 检查 | 实际结果 |
| --- | --- |
| ESP32 常规编译 | 通过。Arduino CLI 1.5.1，ESP32 开发板包 3.3.12-cn。程序占用 268,992 字节。 |
| ESP32 协议检查 | 通过 29 项编译期断言，覆盖重量编码、标定命令解析、回执编码、非法命令和 UUID。 |
| Android 调试构建 | `assembleDebug` 通过。APK 为 835,221 字节，通过 `apksigner verify` 的 v2 签名校验。 |
| Android 协议检查 | `testDebugUnitTest` 通过 2 组测试，0 失败、0 错误。覆盖共用样例与非法标定参数。 |

APK SHA-256 为 `CA8CBEB8CF2D2E9375239E1FCBD8ADF6836017FC3C62BEE66D96B1810F18C325`。

## 复核入口

- [BLE 协议 v1](../../android/ble-protocol.md) 定义重量、命令、回执及各自的 UUID。首版采用 `1` 表示克，课程对单位标志的最终要求待教师确认。
- [共用报文样例](v1-vectors.txt) 覆盖 `0 g`、`503 g`、`−3 g`、待标定、数据不可用、超量程和标定回执。
- [固件构建说明](../../firmware/README.md) 和 [Android 构建说明](../../android/README.md) 记录复现命令。本机 APK 和测试 XML 位于项目内 `.scale-build/android-output/`，构建日志位于 `.scale-build/review/`。

本模块完成了编译、打包和报文验证。ESP32 烧录、Android 真机安装、实际 BLE 通信和 ADS1232 采样留待对应模块验收。
