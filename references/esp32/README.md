# ESP32 开发板接线与资料索引

电子秤 V2.2 沿用 V1.4 的排针布局，按 GOOUUU-ESP32 参考板做双排直插。两张原理图均为 38 针板。插板前按实物核对模组丝印、排距、针序、USB 口和串口芯片。

## 开发板接线

| 板级资料 | 对应版本 | 用途 |
| --- | --- | --- |
| [GOOUUU-ESP32 原理图](GOOUUU-ESP32-CP2102-schematic.pdf) | CP2102，P2 | 电源、GPIO、自动下载和 USB 转串口 |
| [ESP32 核心板原理图](ESP32-CH340-schematic.pdf) | CH340C，P4 | 电源、GPIO、自动下载和 USB 转串口 |

V2.2 主板 `J3` 对应 GOOUUU 的 P2 信号排（含 `J3-5 GPIO13` 高侧电源自锁、`J3-14 GPIO35` 真实电芯电压采样、`J3-16 GPIO39` USB 检测，`J3-19` 悬空不回送 `3V3_D`），`J5` 对应 P1 支撑排且全排悬空。完整针序和 1:1 对位图见 [硬件与接线](../../hardware/README.md) 与 [装配检查](../../hardware/assembly.md)。

**V2.2 免拔板 USB 烧录**：主板 `D5 (SS34)` 阻断 `ESP_V5` 倒灌、`J3-19` 悬空且 `R22–R24 (1 kΩ)` 保护 ADC 数字线。烧录时只需将板边 **`SW_PWR` 拨至 OFF**，直接插 ESP32 USB 线烧录即可（若需 `SW_PWR = ON` 带电插电脑抓串口，先用万用表确认手中开发板 USB `VBUS` 到 `V5` 排针间确实装有防倒灌肖特基二极管）。日常称重时开发板 USB 口留空。

## 固件与烧录资料

本机已用 Arduino IDE 2.3.10 的 CLI 和 ESP32 开发板包 `3.3.12-cn` 为 `ESP32 Dev Module` 编译通过 **BLE → Notify** 示例。以当前安装包里的示例为代码基准，编译、发现 USB COM、烧录和手机连上 BLE 是四个独立检查点。

- 开发板包和 BOOT/EN 下载排障。[Arduino-ESP32 安装指南](https://docs.espressif.com/projects/arduino-esp32/en/latest/installing.html) · [esptool 启动模式](https://docs.espressif.com/projects/esptool/en/latest/esp32/advanced-topics/boot-mode-selection.html)
- Windows 插板后如没有新增的 USB 串口，先核对数据线和板上的串口芯片，再根据需要安装对应驱动。[Silicon Labs CP210x 驱动](https://www.silabs.com/software-and-tools/usb-to-uart-bridge-vcp-drivers) · [沁恒 CH340/CH341 驱动](https://www.wch.cn/downloads/CH341SER_EXE.html)
- 手机端通过 BLE GATT 通知收取重量，校准参数可用 Arduino Preferences 保存。在线 BLE 文档随开发板包升级，代码以项目锁定版本的示例为准。[BLE API](https://docs.espressif.com/projects/arduino-esp32/en/latest/api/ble.html) · [Preferences 教程](https://docs.espressif.com/projects/arduino-esp32/en/latest/tutorials/preferences.html)
- ADS1232 的上电复位、数据就绪、24 位读数与数字滤波时间以数据手册为准。[TI ADS1232 数据手册](https://www.ti.com/lit/ds/symlink/ads1232.pdf)

[固件](../../firmware/README.md)和 [Android 应用](../../android/README.md)共用 [BLE 协议](../../android/ble-protocol.md)。开发板识别与模拟固件联调见[模块 7 记录](../../tests/integration/module-7.md)。仍需核对开发板与秤板的实际对位、传感器规格和线序。若课程将 BLE 5.0/5.3 作为硬指标，经典 ESP32-WROOM-32 的 BLE 4.2 无法满足，需要另选支持该版本的开发板并重核引脚。[ESP32-WROOM-32 规格书](https://documentation.espressif.com/esp32-wroom-32_datasheet_en.html)

芯片与模组手册、开发板外形文件及 AT 笔记保存在本机 `归档/ESP32/`。[乐鑫技术资料目录](https://www.espressif.com/en/support/documents/technical-documents/esp32-)
