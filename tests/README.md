# 测试

## 2026-12-16 路径迁移复核

| 检查 | 结果 |
| --- | --- |
| ESP32 Dev Module，开发板包 3.3.12-cn | 默认 ADS1232 和模拟构建均通过，程序分别占 1,099,995 和 1,099,463 字节 |
| 固件编译期检查 | 协议 30、采样 16、称重 26、标定 11、BLE 8，共 91 条断言通过 |
| Android 调试构建 | 离线生成 APK，6 项标定测试及 3 项协议测试通过，无跳过 |
| [联调日志分析脚本](integration/measure-refresh.ps1) | 用 10 秒合成日志自检，三路统计均为 10 Hz。实际测量见[联调记录](integration/module-7.md) |
| [V1.4 模型](../simulation/README.md) | 使用 ngspice 41 和 TI INA333 模型复跑，6 个 CSV 与迁移前逐字节一致。47 Ω 的振荡仍能复现，100 Ω 对照通过 |

[编译命令](../README.md#编译与测试)从仓库根目录运行。本轮未烧录设备、连接手机或实测秤板。

## 模块与数据

工程与接口模块使用 [共用报文样例](protocol/v1-vectors.txt)，构建及协议检查结果见 [模块 1 验收记录](protocol/module-1.md)。

ADS1232 驱动、模拟采样和待实物检查项目见 [模块 2 验收记录](sampling/module-2.md)。

重量换算、5 g 显示数据和边界验证见 [模块 3 验收记录](weighing/module-3.md)。

两步标定、参数保存和模拟存储复核见 [模块 4 验收记录](calibration/module-4.md)。

固件 BLE 调度、连接状态和手机调试工具的复核步骤见 [模块 5 验收记录](ble/module-5.md)。

Android App 构建、状态回归和真机联调步骤见 [模块 6 验收记录](android/module-6.md)。

首版刷机包、模拟与实板联调、频率统计见 [模块 7 验收记录](integration/module-7.md)。

对应 [三周实施计划](../docs/project-plan.md) 第 8 节要求保留的证据。

| 证据 | 存放 |
| --- | --- |
| 原始码值（零点、至少三个非零校准点及一个不参与校准的独立验证点） | `calibration/` |
| 逐点误差表 | `data/`，一次测量一个文件 |
| 重复性与卸载读数 | `data/` |
| 长时间稳定性漂移 | `data/` |
| 偏载（同一砝码置于中心及四角，记录未取整数据） | `data/` |
| BLE 断连、重连及恢复刷新记录 | `data/` |
| 10 Hz 带时间戳抓包或通知日志及发包频率统计 | `data/` |
| ≥ 5 Hz 手机显示刷新记录 | `data/` |
| 手机操作录像（含连接、连续显示与重连） | `data/` |
| 重启后校准参数保持记录 | `calibration/` |
| 供电与温升实测（5 V、3.3 V、偏置及温升） | `data/` |
| 三步配料记录（每步差值、进度、去皮及声光提示） | `data/` |

命名：`YYYYMMDD_condition_description.csv`，例如 `20261205_500g_repeatability.csv`。非 CSV 原始数据可沿用 `YYYYMMDD_condition_description` 作为文件名主体，并使用实际文件扩展名。

实物数据目录等样机装好后再填。
