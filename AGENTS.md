# 项目工作约定

- 仿真和其他任务所需的临时工具、依赖、缓存及中间输出放在当前项目目录内。任务完成后，先确认项目所需的源码、配置和有保留价值的结果已经保存，再清理可重建的临时文件。

# 工程事实卡 · 蓝牙电子秤

## 器件与平台

- 称重传感器 → INA333 仪表放大（R3 = 1 kΩ、0.1%，G ≈ 101）→ ADS1232（通道 1，增益 1，10 SPS，内部时钟）→ 外接现有 ESP32 开发板（实物型号、USB 转串口芯片待插板确认；参考板型 GOOUUU-ESP32（CP2102）/ CH340C）
- V1.5.1 打样板 100 × 80 mm，2 层，45 个器件、32 个已连接网络、20 个过孔。
- 设计指标：10 kg 量程 / 5 g 分度（尚未经实物测量验证）

## 供电与跳线

- J1 = 适配器 5V 输入；J2 = 预留电池模块 5V 输入；J4 = 外接 5V 有源蜂鸣器（≤ 20 mA）
- JP1 三针电源选择：适配器供电时短接 1–2；改用电池模块时断电后移到 2–3
- JP2 用于断开秤板到 ESP32 的 5 V。装上用于正常称重。断开 J1、J2 和开发板 USB 后拔下 JP2，取下开发板单独烧录。
- 板上无充电电路、无自动切源
- 测试点：TP1 GND、TP2 5V_SYS、TP3 3V3_A、TP4 VBIAS（≈1.25 V）、TP5 AMP_OUT、TP6 3V3_D

## J3 与 J5 直插

- J3 对应 GOOUUU 参考板的 P2 信号排，J5 对应 P1 支撑排且全排悬空。两排均为 1×19、2.54 mm，排距 25.40 mm。
- J3 的 1 脚为 ESP_V5、6 脚 GND、19 脚为 3V3_D。控制和数据脚见 `hardware/assembly.md`。先做 1:1 实物对位。

## 关键文件

- 工程：`hardware/BLE_Scale.eprj2`（嘉立创 EDA 专业版 4.1.126）
- 仿真与结果：`simulation/README.md`
- 打板与接线说明：`hardware/README.md`
- 开发板接线对照：`references/esp32/README.md`
- 编译 / 烧录：Arduino IDE 2.3.10 CLI + ESP32 开发板包 `3.3.12-cn`，目标板 `ESP32 Dev Module`，曾编译通过 BLE → Notify 示例。本机记录，无命令/日志留存；细节见 `references/esp32/README.md`。Arduino CLI：`D:\ZZW\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe`；FQBN：`esp32:esp32:esp32`；BLE Notify 示例：`%LOCALAPPDATA%\Arduino15\packages\esp32\hardware\esp32\3.3.12-cn\libraries\BLE\examples\Notify\Notify.ino`。完整编译命令和实物烧录仍待验证。

## 雷区

- V1.5.1 的 R4、R5 使用 100 Ω，已通过 V1.4 前端模型对照。ESP32 对位和实物稳定性待测。历史工程及制造文件可按 `hardware/CHANGELOG.md` 中的 Git 标签取回。
- `归档/` 是 Git 忽略的单份本地存档，不是可清理的缓存
- `归档/电子秤/电子秤_INA333_ADS1232_V1.eprj2` 是早期 V1 工程；已删除的精确 V1.1 工程可从提交 `90655fd` 取回
- 仅拔 JP2 仍可能经 J3-19 给 ADC 数字侧供电，推荐断电取下开发板单独烧录。
- 板上模拟 3.3 V 与开发板 3.3 V 没有直接并联，只共地

## 挂起事项

- 教师是否接受首版"适配器供电 + 蓝牙仅 BLE 4.2"：TODO(待确认)
- 课程任务书要求锂电池为主、适配器充电。
- 教师是否接受首版延期实现充电：TODO(待确认)
- 首版 PCB 已按 Git 标签 `v1.5`（2026-12-07 11:15，SHA-256 `01fbe49c...`）打板下单；工作区 `V1.5.1` 为 12-16 过孔与 `3V3_D` 修订版（未重打），器件采购与焊接进度待同步
- 实物开发板型号、USB 转串口芯片待插板确认
- 传感器灵敏度、桥阻、允许激励待实物到货核对
