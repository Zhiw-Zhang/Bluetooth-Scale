# 电子秤 V1.4 电路仿真

2026-12-06 按 V1.4 评审工程复跑。量程为 0–10 kg，装配值 R4、R5 均为 47 Ω，C2 为 100 nF。47 Ω 稳定性验收未通过，100 Ω 为对照组。称重链路和外围模型的引脚与同版工程核对。

## 工具与复跑

本次结果来自项目内运行的独立 ngspice 41（Windows 便携版）。网表、CSV 结果和 PSpice 兼容设置保存在本目录。嘉立创 EDA 专业版的 NGspice 引擎通过仿真图页安装和启动，复跑使用的是独立版。

1. 从官方渠道下载 [ngspice 41 Windows 便携包](https://ngspice.sourceforge.io/eagle-upgrade/ngspice-Fusion360-Update.7z) 和 [TI INA333 TINA-TI SPICE 模型 ZIP](https://www.ti.com/lit/zip/sbom310)。把模型 ZIP 和解包后的 ngspice 都放在项目目录内，如 `simulation/.tools/`。
2. 从仓库根目录运行下面的命令。将示例路径换成实际解包位置。运行过程在本目录使用临时子目录，并在退出时清理。

```powershell
python -B -X utf8 'simulation/run.py' --ngspice 'simulation/.tools/ngspice/bin/ngspice.exe' --ina333 'simulation/.tools/sbom310.zip'
```

脚本先运行两只 1 kΩ 电阻串联的 5 V 分压自检，中点实测为 2.5 V，再运行称重和供电工况。在嘉立创 GUI 中可通过项目文件树的 **新建仿真 → NGspice** 建立对应仿真页。TI 行为模型带 PSpice 扩展，移植时先检查模型解析日志和采样波形。 [嘉立创仿真快速上手](https://prodocs.lceda.cn/cn/simulation/quick-start/)

## 模型与引脚

| 对象 | 连接与假设 |
| --- | --- |
| 传感器电桥 | 350 Ω 全桥、3.3 V 激励、10 kg 灵敏度 2 mV/V。重量由 `VLoad` 数值表示。 |
| INA333 | 等效模型取 101 倍增益及典型带宽。TI 模型 `XU1` 按子电路引脚顺序连接 `IN+、IN−、V+、V−、OUT、REF、RG+、RG−`。实体封装脚号依次为 3、2、7、4、6、5、1、8。R3 为 1 kΩ。 |
| ADS1232 | 通道 1，增益 1。AINP1 接 `adc_p`，AINN1 接 `adc_n`。以 1 GΩ 差分负载观察 ADC 引脚间电压，另用一阶网络近似 PGA 旁路。参考电压取 3.3 V，标称差分满量程 ±1.65 V。 |
| 供电与蜂鸣器 | J1、J2 用独立的稳压 5 V 等效源和 0.1 Ω 供电阻抗，JP1、JP2 用压控开关，开发板用 100 Ω 负载。蜂鸣器用 250 Ω、MMBT3904 用 NPN 等效模型。模拟和数字 3.3 V、1.25 V 均用等效源。 |
| LED 与去皮键 | GPIO32 高电平经 R8（1 kΩ）点亮等效绿色 LED。SW1 按下将 GPIO33 拉低，释放经 R9（10 kΩ）与 C12（100 nF）回到高电平。 |

模型来源见 [INA333 产品页](https://www.ti.com/product/INA333) 和 [ADS1232 数据手册](https://www.ti.com/lit/ds/symlink/ads1232.pdf)。

## 验收记录

| 工况 | 结果 |
| --- | --- |
| 等效模型，0–10 kg 直流扫描 | 2,001 个扫描点严格单调。桥差分 0→6.6 mV，TP5 1.2500→1.9166 V，ADC 输入差分约 0→0.6666 V。 |
| 等效模型，0→10→0 kg | 满载保持段 ADC 差分 0.6666 V，低于 1.65 V。卸载段回到空载附近。 |
| TI 模型，47 Ω、C2 100 nF | **未通过。** 2 µs 和 0.2 µs 最大时间步长都复现持续振荡。0.2 µs 工况的满载 TP5 约 3.068 Vpp，ADC 差分约 2.918 Vpp，正峰值约 1.815 V，高于 ADC 差分满量程。卸载后仍持续振荡。 |
| TI 模型，100 Ω、C2 100 nF | 对照通过。0.2 µs 工况的满载 TP5 约 1.9176 V、ADC 差分约 0.6676 V。卸载 ADC 差分回到约 1.046 mV 的空载模型偏置。 |
| JP1 选择 J1 或 J2，JP2 装上 | J1 供电时开发板 5 V 节点约 4.993 V。J2 供电时约 5.013 V，未选的 J1 和 USB 支路电流接近零。 |
| JP2 拔下，USB 接入 | J1 仍接入时，秤板侧约 4.999 V、开发板侧约 5.149 V。断开 J1 后，秤板侧约 15 µV，开发板侧仍约 5.149 V，USB 单独供给约 51.5 mA。 |
| 蜂鸣器、LED 与去皮键 | 蜂鸣器导通约 19.73 mA，LED 导通约 1.25 mA，关断电流接近零。SW1 按下时输入约 3.3 µV，释放 2.4 ms 后回到约 3.00 V，稳态约 3.30 V。 |

瞬态结果中的满载采样窗口为 10.0–11.8 ms，卸载窗口为 18.0–19.8 ms。结果目录保存扫描、波形抽样和区间极值。V1.5.1 采用 100 Ω。本目录保留 V1.4 的对照模型和数据。ADC 读数时序、实际噪声和 5 g 分度、USB 烧录和 BLE 连接留到实物验证。 [前端稳定性波形](results/frontend-stability.svg) · [供电与外围数据](results/power-buzzer.csv)
