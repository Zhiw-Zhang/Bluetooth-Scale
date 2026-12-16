# 模电课程项目 · 蓝牙电子秤

[English](README.en.md) · [打板与接线](hardware/README.md) · [编译与测试](#编译与测试)

蓝牙电子秤，10 kg 量程 / 5 g 分度（设计目标，未经实物测量验证）。方案为全桥称重传感器 + INA333 仪表放大 + ADS1232 24 位 ADC + 外接 ESP32 开发板。首版 Android App 的交付目标为 BLE 实时重量显示与两步标定。

## 版本对照

当前硬件为 **V1.5.1 打样版**，采用 USB-C 供电，R4、R5 为 100 Ω。打板前核对 ESP32 实物排距和方向。V1.3 的制造文件保存在提交 `28c8a5b`。

| 文件 | 内容 |
| --- | --- |
| [V1.5.1 嘉立创工程](hardware/V1.5.1/BLE_Scale_V1.5.1.eprj2) | 原理图和 100 × 80 mm 双层 PCB |
| [V1.5.1 制板文件](hardware/V1.5.1/fabrication/BLE_Scale_V1.5.1_Gerber.zip) | 板面丝印 BLE SCALE V1.5.1 |
| [硬件与接线](hardware/README.md) | 直插对位、跳帽和测试点 |
| [功能仿真](simulation/README.md) | 可复跑网表、模型和结果 |

## 目录地图

| 目录 | 职责 |
| --- | --- |
| [hardware/](hardware/README.md) | V1.5.1 打样工程、直插对位、接线与上电核对 |
| [课程任务书](docs/course/蓝牙电子秤.docx)、[课程 PPT](docs/course/7蓝牙电子秤.pptx) | 老师下发的课程任务书与课程 PPT，保持原件不改名 |
| [docs/project-plan.md](docs/project-plan.md) | 三人团队的三周排期、模块划分、验收指标 |
| [firmware/](firmware/README.md) | ESP32 工程和构建入口 |
| [android/](android/README.md) | Android 工程、构建入口和 BLE 协议 |
| [tests/](tests/README.md) | 标定原始码值、逐点误差、重复性与稳定性数据 |
| [references/](references/README.md) | 跨项目共用的设备资料；`esp32/` 是开发板接线对照与烧录入口 |
| `归档/` | Git 忽略目录（`.gitignore` 第 1 行），仅本机可见，不随仓库分发，内有 `归档/README.md` 说明各子目录来历 |

## 编译与测试

在仓库根目录用 PowerShell 7 运行。ESP32 开发板包、Arduino CLI 和 Android 工具链的路径见[固件说明](firmware/README.md)与[手机端说明](android/README.md)。构建产物和缓存放在本机的 `.scale-build/` 下。

```powershell
pwsh -NoProfile -File ./firmware/build.ps1
pwsh -NoProfile -File ./firmware/build.ps1 -Simulated
pwsh -NoProfile -File ./firmware/build.ps1 -CheckProtocol -CheckSampling -CheckWeighing -CheckCalibration -CheckBle
pwsh -NoProfile -File ./android/build.ps1
```

两端共用[报文样例](tests/protocol/v1-vectors.txt)。Android 依赖已缓存时可加 `-Offline`。模拟固件通过软件生成原始码，调试时请核对数据来源。实板测试与日志要求见[验收记录](tests/README.md)。

## 当前状态

- V1.5.1 为 100 × 80 mm 双层板，45 个器件、20 个过孔。PCB 严格 DRC 通过，原理图仅有 U5-4 悬空警告。 [装配与检查记录](hardware/V1.5.1/assembly.md)
- **截至文档更新，尚未采购，也未打板下单。**
- ngspice 已复跑称重、供电和外围功能工况。V1.4 前端模型中 47 Ω 未通过，100 Ω 对照通过。V1.5.1 整机性能待实测。 [仿真验收记录](simulation/README.md)
- ESP32 和 Android 基础工程已建立，报文共用 [BLE 协议 v1](android/ble-protocol.md)。ADC 采样、称重换算和 5 g 显示数据已通过软件检查，实物称重和误差待验。[采样验收记录](tests/sampling/module-2.md) · [称重验收记录](tests/weighing/module-3.md)
- 两步标定状态机和保存接口已通过固件编译与模拟存储检查，实体 ESP32 断电保存待验。[标定验收记录](tests/calibration/module-4.md)
- ESP32 BLE 服务与发包调度已通过编译期验证，手机实测收包频率、断线恢复和无线标定待验。[BLE 验收记录](tests/ble/module-5.md)
- Android 首版的选秤、实时显示、两步标定和重连已完成软件验收，整体刷机和实测进度见 [模块 7 联调记录](tests/integration/module-7.md)。

## 下一步

1. 核对实物：开发板型号与 USB 转串口芯片、传感器灵敏度与桥阻。见 [ESP32 资料索引](references/esp32/README.md)。
2. 确认 ESP32 实物对位后，使用 V1.5.1 制板文件打样。按[三周实施计划](docs/project-plan.md)准备砝码。
3. 焊接后按[打板与接线说明](hardware/README.md)的测试点上电自检。
4. 先用模拟固件联调 Android App，再切换 ADS1232 固件做实物标定，数据存 `tests/`。
