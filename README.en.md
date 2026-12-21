# Bluetooth Scale (BLE Scale)

[中文](README.md) · [Hardware](hardware/README.md) · [Simulation](simulation/README.md) · [ESP32 Firmware](firmware/README.md) · [Android App](android/README.md) · [BLE Protocol](android/ble-protocol.md) · [Tests](tests/README.md)

![Hardware](https://img.shields.io/badge/Hardware-PCB%20V2.2%20%284--Layer%20SMT%20%2B%20%E2%89%A410uA%20Latch%29-2ea44f)
![Frontend](https://img.shields.io/badge/Frontend-INA333%20%2B%20ADS1232%2024--bit-0969da)
![Firmware](https://img.shields.io/badge/Firmware-ESP32%20%28Arduino%203.3.12--cn%29-E7352C)
![Android](https://img.shields.io/badge/Android-Kotlin%20v0.2%20%28API%2026--35%29-3DDC84)
![Protocol](https://img.shields.io/badge/BLE%20Protocol-v1%20%2810%20Hz%20Notify%29-6f42c1)

A full-stack **Bluetooth digital scale** built as an analog electronics coursework project and documented for reproducible builds. The repository includes the **4-layer EasyEDA Pro PCB (Li-ion rechargeable + JLCPCB Economic SMT)**, **ngspice front-end stability simulations**, **ESP32 firmware**, a **native Kotlin Android app**, and a shared **binary BLE protocol with cross-platform test vectors**.

The design targets a **0–10 kg range with 5 g display increments** (physical accuracy, repeatability, and drift are pending bench verification on assembled V2.2 hardware), prioritizing an inspectable discrete analog front end, low-noise analog/digital supply separation, and end-to-end software-simulated bring-up before hardware assembly.

---

## Design Targets

| Metric | Target | Current Verification Status |
| --- | --- | --- |
| Range / Display Increment | `0–10 kg` / 3 selectable modes (Auto Multi-Interval `0–3 kg @ 1 g`, `3–10 kg @ 5 g` / Precision `1 g` / Standard `5 g`; `1 mg` internal filter resolution) | Conversion, hysteresis & piecewise calibration checks passed; physical bench pending |
| Accuracy / Repeatability / Eccentricity | Error `±5 g` (±1d), repeatability `≤ 2.5 g`, corner load `≤ 10 g` | Pending calibration and test-weight sweep on assembled PCB |
| Wireless Update Rate | `10 Hz` BLE notifications / `≥ 5 Hz` phone display refresh | Measured **`10.0 Hz`** on both ESP32 notify and Android screen capture (simulated) |
| Continuous Stability | `≥ 30 min` continuous operation | Pending physical prototype measurement |

---

## System Architecture

The measurement path is **ratiometric**: load-cell excitation and the `ADS1232` reference voltage share the same low-noise regulated analog `3.0 V` rail (`3V0_A`, staying in full regulation down to `3.05 V` across single-cell Li-ion discharge) tapped ahead of the boost stage to avoid switching ripple, while an independent digital `3.3 V` rail (`3V3_D`) powers the ADC digital side over a solid `Inner1` ground reference plane.

```mermaid
flowchart LR
    subgraph Power["Li-ion Charging, ≤10µA Power Latch & Supply Separation"]
        J1["J1 USB-C 5V"] --> U5["U5 TP4056 (~545 mA Charge)"]
        U5 <--> JBAT["J_BAT PH2.0 3.7V Li-ion"]
        J1 --> PP["Power-Path Auto-Switch (Q2 SI2301 + D3 M7 + R17 10kΩ)"]
        J1 -->|"R30/R31 100kΩ"| USBADC["USB_ADC → J3-16 (GPIO39)"]
        JBAT --> PP
        PP --> SW["SW_PWR → Q3/Q4 High-Side Latch (GPIO13 + SW1/D6 Wake)"]
        SW -->|"VSYS_SW (Clean Pre-Boost)"| U4["U4 TPS7A2030 (Analog LDO 3V0_A)"]
        JBAT -->|"Q5/Q6 Gated + R25/R26"| VBATADC["BAT_ADC → J3-14 (GPIO35 True Cell)"]
        SW --> U6["U6 MT3608 Boost (5V_SYS ~5.31V)"]
        U6 --> U7["U7 AMS1117-3.3 (Isolated Digital 3V3_D)"]
        U6 -->|"D5 SS34 Anti-Backfeed"| ESP5V["ESP32 5V Input (~5.0V)"]
    end

    subgraph Analog["Ratiometric Analog Front End"]
        LC["4-Wire Full-Bridge Load Cell (XH2.54-4P)"] -->|"R1/R2 100Ω + C1 + C23/C24 1nF"| INA["U1 INA333 (R3=1kΩ 0.1%, G≈101)"]
        REF["U3 REF3012 (VBIAS ≈ 1.25V, R7=10kΩ)"] --> INA
        INA -->|"R4/R5 100Ω + C2 100nF"| ADC["U2 ADS1232 24-bit ADC (CH1 / G=1 / 10 SPS)"]
    end

    subgraph Digital["MCU, Peripherals & Mobile App"]
        ADC <-->|"R22–R24 1kΩ · GPIO34/25/26"| ESP["Plug-in ESP32 Dev Board (J3/J5 · Flash w/ SW_PWR OFF)"]
        IO["SW1 Tare · D1 LED · J4 5V Buzzer Driver"] <--> ESP
        ESP <-->|"BLE 4.2 GATT v1 (10Hz Notify + Indicate)"| APP["Native Kotlin Android App (Live Weight · 2-Step Cal · Reconnect)"]
    end

    U4 -.->|"3V0_A Excitation & REFP"| LC
    U4 -.->|"3V0_A"| ADC
    U7 -.->|"3V3_D"| ADC
    VBATADC -.->|"ADC1 Battery Sense"| ESP
```

---

## Module Overview

### 1. Hardware PCB & Circuit Simulation ([`hardware/`](hardware/README.md) · [`simulation/`](simulation/README.md))

* **PCB Summary (V2.2)**: `100 × 80 mm` **4-layer board** (within free 1–4 layer prototype dimensions), 89 populated parts (plus 1 optional unpopulated `J_START` header), 53 connected nets, 114 vias, and 177 distinct drilled features (22,125 holes/m²). All 83 SMD parts are **100% top-side only** (no bottom paste layer) and optimized for **JLCPCB Economic SMT** (74 Basic Parts across 22 lines + 9 Extended Parts across 8+1 lines — **zero additional Extended feeder fees vs. V2.1**), leaving only 6 keyed/header THT connectors for hand soldering.
* **Power, Signal Chain & Testability**:
  * **Charging, ≤10 µA Latch & Dual Battery/USB Sensing**: `TP4056` (~545 mA charge) + `SI2301/M7(low-leakage silicon diode)/R17(10 kΩ)` Power-Path auto-switch + `SW_PWR` master switch + `Q3/Q4 (SI2301/AO3400A)` high-side self-hold latch (`J3-5 GPIO13 POWER_HOLD`, single-button `SW1` wake/tare/gear/4 s power-off via `D6 BAV70`, cutting soft-off battery standby to `~1.8 µA` typ / `< 9.1 µA` max). Low-noise **`TPS7A2030` (`3.0 V` / `3V0_A`)** taps clean pre-boost `VSYS_SW` (regulated down to `3.05 V`); `Q5/Q6` gates direct true-cell `VBAT` into `R25/R26 + C25 → J3-14 (GPIO35)` (accurate battery SOC even while USB charging, 0 µA off-drain), while `R30/R31` feeds `USB_VBUS / 2` into `J3-16 (GPIO39)` with zero battery drain. `MT3608` (`5.31 V`) supplies the digital side (`AMS1117-3.3` `3V3_D`, anti-backfeed `D5 SS34` `ESP_V5`, and `J4` buzzer). Disconnected `J3.19` + `R22–R24 (1 kΩ)` enable no-unplug USB flashing by simply flipping `SW_PWR = OFF`.
  * **Analog Front End**: `C23/C24 (1 nF)` EMI capacitors + `INA333` (`R3 = 1 kΩ ±0.1%`, `G ≈ 101`) biased at `~1.25 V` by `REF3012` (`R7 = 10 kΩ` sink preload), followed by `R4/R5 = 100 Ω` and `C2 = 100 nF` RC filtering into `ADS1232` (internal oscillator, channel 1, gain 1, 10 SPS).
  * **Interfaces**: Dual `1×19` (`2.54 mm` pitch, `25.40 mm` row spacing) sockets for an external ESP32 dev board with 4-layer zero-copper RF keep-out, keyed XH2.54/PH2.0 connectors, plus six test points (`TP1 GND`, `TP2 5V_SYS`, `TP3 3V0_A`, `TP4 VBIAS`, `TP5 AMP_OUT`, `TP6 3V3_D`).
* **Revision Tracking**:
  * **Current Workspace (`V2.2`, 2026-12-21)**: 4-layer Li-ion rechargeable + `≤ 10 µA` high-side power latch + true `VBAT` & dedicated `USB_ADC` sensing + single-button `SW1` reuse + 100% Top-side Economic SMT edition (Gerber SHA-256 `81bb722f...`). Verified with 0 schematic ERC errors, **0 strict PCB DRC errors across two consecutive runs (`passed: true`)**, and 100% matched Excel/CSV BOMs & CPL.
  * **Earlier Snapshots (`v1.3`–`v2.1`)**: Legacy 2-layer revisions (including fabricated prototype `v1.5`) and earlier 4-layer `v2.0/v2.1` remain archived via Git tags; see [hardware/CHANGELOG.md](hardware/CHANGELOG.md).
* **ngspice Verification**: Standalone `ngspice 41` runs with the TI `INA333` SPICE model reproduced sustained oscillation with `47 Ω` at `R4/R5` and confirmed stability with `100 Ω` (adopted in V1.5+), alongside power-switching, buzzer, LED, and tare-button checks.

### 2. ESP32 Firmware ([`firmware/`](firmware/README.md))

Built with Arduino CLI and ESP32 Arduino core `3.3.12-cn` (`esp32:esp32:esp32`), organized as dependency-free C++ headers centered around [ScaleFirmware.ino](firmware/ScaleFirmware/ScaleFirmware.ino):

* **Dual Sample Sources ([`AdcSampling.h`](firmware/ScaleFirmware/AdcSampling.h) · [`Esp32Ads1232Pins.h`](firmware/ScaleFirmware/Esp32Ads1232Pins.h))**:
  * Default builds drive the `ADS1232` (`GPIO34 DOUT`, `GPIO25 SCLK`, `GPIO26 PDWN`) with **26-SCLK startup self-offset calibration**, 25-SCLK continuous signed 24-bit reads, and `timeout`, `missed_ready`, and `data_line_fault` diagnostics.
  * `-Simulated` builds emit deterministic synthetic samples every ~100 ms and expose a 115200-baud serial console (`raw <code>`, `zero`, `ref <grams>`, `addref <grams>`, `tare`, `untare`, `mode <0|1|2>`, `cancel`, `status`) for hardware-free app bring-up.
* **Three-Mode Range Switching, Composite Filtering & Zero-Tracking ([`Weighing.h`](firmware/ScaleFirmware/Weighing.h))**: Supports **Auto Multi-Interval** (`0–3 kg @ 1 g`, `3–10 kg @ 5 g` with `3050 g / 2950 g` hysteresis), **Precision `1 g`**, and **Standard `5 g`** modes; pairs a 3-sample median filter with adaptive 4/8-point moving averaging (`>15 g` step-reset bypass), Schmitt display hysteresis, `±10% F.S` boot auto-zero, GB/T 7722 slow thermal zero-tracking (`±0.45 g` band, preserving real `≥ 1 g` objects), and milligram-space container tare.
* **2–5 Point Piecewise Calibration & NVS Persistence ([`Calibration.h`](firmware/ScaleFirmware/Calibration.h) · [`CalibrationNvs.h`](firmware/ScaleFirmware/CalibrationNvs.h))**: Starts with two-step zero + reference calibration (500 ms settle + 20-sample stability checks) and supports adding up to 5 piecewise calibration points to correct full-scale non-linearity, persisted in separate NVS namespaces (`scale-cal` / `scale-sim-cal`).
* **Recipe Alert & On-Board V2.2 Peripherals ([`RecipeAlert.h`](firmware/ScaleFirmware/RecipeAlert.h) · [`ScalePeripherals.h`](firmware/ScaleFirmware/ScalePeripherals.h))**: Implements an edge-triggered, non-repeating recipe dosing alert state machine (`Below / Approaching / Reached / OverTarget`) driving `J4 (GPIO27)` buzzer and `D1 (GPIO32)` LED patterns, plus `GPIO13 POWER_HOLD` high-side latch, `SW1 (GPIO33)` wake/tare/gear/4 s power-off, dual `GPIO35 BAT_ADC` (true cell) + `GPIO39 USB_ADC` sensing, and 5-minute idle hard power-off.
* **BLE GATT Service ([`ScaleBleService.cpp`](firmware/ScaleFirmware/ScaleBleService.cpp) · [`BleSession.h`](firmware/ScaleFirmware/BleSession.h))**: Advertises `Scale-XXXX` (`Scale-Sim-XXXX` in simulation), schedules 100 ms weight notifications without backlog queuing, adds optional **Telemetry (`76bdb860-...`)** and **Diagnostics (`76bdb861-...`)** characteristics, and handles calibration, tare, range-mode, and recipe-target commands (with a 3 s confirmation timeout).
* **Compile-Time Verification**: Includes **118 `static_assert` checks** across protocol (49), sampling (16), weighing & recipe alert (32), calibration (13), and BLE (8) modules against shared test vectors.

### 3. Android App ([`android/`](android/README.md))

A lightweight native Kotlin application (`org.analogcircuit.scale`, **Android 8.0–15 / API 26–35**) using only the standard Android SDK and JUnit 4:

* **Discovery & Connection Reliability ([`ScaleBleClient.kt`](android/app/src/main/java/org/analogcircuit/scale/ScaleBleClient.kt))**: Filters BLE scans by primary service UUID, remembers the last connected scale for quick reconnect, checks Location/GPS on Android 8–11 before scanning, closes `BluetoothGatt` gracefully to avoid `status=133`, handles configuration changes cleanly without disconnecting, clears stale readings immediately on disconnect, and retries reconnecting within a 10 s foreground window.
* **Three-Gear Display, Live Chart, Recipe Assistant & ADC Diagnostics ([`MainActivity.kt`](android/app/src/main/java/org/analogcircuit/scale/MainActivity.kt) · [`WeightChartView.kt`](android/app/src/main/java/org/analogcircuit/scale/WeightChartView.kt) · [`ScaleRecipe.kt`](android/app/src/main/java/org/analogcircuit/scale/ScaleRecipe.kt))**: Switches between Auto / 1 g / 5 g modes and `g / kg` units, sends wireless tare/clear-tare, shows live battery voltage/% badges, renders a native `Canvas` 30-second waveform chart with min/max/avg/P-P jitter stats, drives a 3-step recipe assistant with on-board buzzer/LED cues, exposes collapsible raw ADC / noise P-P / zero-track diagnostics, and gates 2–5 point calibration behind a PIN (`1234` or long-press).
* **History & CSV Export ([`ScaleHistoryStore.kt`](android/app/src/main/java/org/analogcircuit/scale/ScaleHistoryStore.kt))**: Persists timestamped weighing records in native SQLite and exports/shares CSV files directly from the app.
* **Shared Protocol Tests ([`ScaleProtocol.kt`](android/app/src/main/java/org/analogcircuit/scale/ScaleProtocol.kt))**: Parses and encodes frames validated by **13 JVM unit tests** (7 calibration/control state tests + 6 protocol/gear/recipe/stats/CSV fixture tests loaded from [tests/protocol/v1-vectors.txt](tests/protocol/v1-vectors.txt)).

### 4. BLE Protocol v1 ([`android/ble-protocol.md`](android/ble-protocol.md))

* One primary GATT service (`76bdb85c-...`) with five little-endian binary characteristics (Telemetry & Diagnostics are backward-compatible optional extensions):
  * **Weight (Notify, 8 bytes)**: version, status (`valid` / `needs_calibration` / `unavailable` / `over_range`), unit, source (`ADS1232` / `simulation`), `u16` sequence number, and `i16` signed grams (`−10000`..`10000`).
  * **Calibration & Control Command (Write with Response, 6 bytes)**: version, operation (`1` zero / `2` reference / `3` cancel / `4` tare / `5` range mode / `6` add piecewise point / `7` set recipe target), `u16` request ID, and `u16` argument.
  * **Calibration Status & Ack (Read / Indicate, 8 bytes)**: version, echoed operation, 10 status codes, state flags, echoed request ID, and `u16` persisted revision.
  * **Device Telemetry (Read / Notify, 8 bytes, optional)**: version, battery %, battery mV, range mode, active step (`1`/`5` g), status flags (tare/low-battery/USB/stable), and calibration point count.
  * **Hardware Diagnostics & Recipe State (Read / Notify, 12 bytes, optional)**: version, flags, window noise peak-to-peak codes, signed raw ADC code, zero-tracking compensation (mg), and on-board recipe alert state.

---

## Build and Test

Run all commands from the repository root in **PowerShell 7** on Windows. Build outputs and cached toolchains live under `.scale-build/`. See [firmware/README.md](firmware/README.md) and [android/README.md](android/README.md) for machine-specific path flags.

### 1. ESP32 Firmware

Requires Arduino CLI, ESP32 core `3.3.12-cn`, and Python 3:

```powershell
# Default hardware build (ADS1232)
pwsh -NoProfile -File ./firmware/build.ps1

# Simulated build (no scale PCB required for Android app bring-up)
pwsh -NoProfile -File ./firmware/build.ps1 -Simulated

# Run all 118 compile-time static_assert checks across 5 modules
pwsh -NoProfile -File ./firmware/build.ps1 -CheckProtocol -CheckSampling -CheckWeighing -CheckCalibration -CheckBle
```

### 2. Android App

Requires JDK 17, Gradle 8.10.2, and Android SDK (API 35 / Build Tools 35.0.0):

```powershell
# Build debug APK and execute JVM unit tests
pwsh -NoProfile -File ./android/build.ps1

# Use cached dependencies offline / run unit tests only
pwsh -NoProfile -File ./android/build.ps1 -Offline
pwsh -NoProfile -File ./android/build.ps1 -Offline -UnitTestsOnly
```

### 3. Circuit Simulation (Optional)

Place portable `ngspice 41` and the TI `INA333` SPICE model ZIP under `simulation/.tools/`, then run:

```powershell
python -B -X utf8 ./simulation/run.py --ngspice ./simulation/.tools/ngspice/bin/ngspice.exe --ina333 ./simulation/.tools/sbom310.zip
```

---

## Verification Status

| Area | Status | Evidence |
| --- | --- | --- |
| PCB DRC & Gerber Audit | ✅ Verified | `V2.2` passes two consecutive strict PCB DRC runs with **0 errors (`passed: true`)**; 4-layer Gerbers, top-only paste, drills, antenna keep-out, and BOM/CPL independently verified ([assembly.md](hardware/assembly.md)) |
| Front-End SPICE Simulation | ✅ Verified | `ngspice 41` + TI `INA333` model confirmed `100 Ω` stability vs. `47 Ω` oscillation ([simulation/README.md](simulation/README.md)) |
| Firmware Build & Static Checks | ✅ Verified | Both ADS1232 and simulated builds compile cleanly; 118/118 `static_assert` checks pass ([tests/README.md](tests/README.md)) |
| Android Build & Unit Tests | ✅ Verified | Debug APK builds cleanly; 13/13 JVM unit tests pass ([module-6.md](tests/android/module-6.md)) |
| Simulated End-to-End Bench | ✅ Core Passed | Physical ESP32-D0WD-V3 (`Scale-Sim-DC85`) + Android phone verified two-step calibration, ±10 kg range/over-range, NVS persistence, auto-reconnect, and **10.0 Hz** TX/display rates ([module-7.md](tests/integration/module-7.md)) |
| Physical SMT & Weighing Bench | ⏳ In Progress | `V2.2` 4-layer Economic SMT fabrication pack ready; SMT ordering, 6-connector THT hand soldering, rail bring-up, and test-weight characterization pending |

---

## Roadmap

* **Implemented (Software v0.2 / Hardware V2.2)**:
  * [x] 100 × 80 mm **4-layer** analog front-end + Li-ion charging/Power-Path + `≤ 10 µA` high-side power latch + true `VBAT`/USB dual sensing + `SW1` reuse PCB and 100% top-side Economic SMT package
  * [x] ESP32 ADS1232 driver (with 26-SCLK startup self-offset calibration) and software-simulated ADC mode
  * [x] Three-mode range switching (Auto Multi-Interval / Precision 1 g / Standard 5 g), 3-point median + adaptive 4/8-point moving average + Schmitt display hysteresis, boot auto-zero, tare, and 2–5 point piecewise NVS calibration
  * [x] Full V2.2 peripheral support: `GPIO13` power latch, `SW1/D1/J4`, dual `GPIO35/39` true battery & USB sensing, and 5-minute idle hard power-off
  * [x] BLE Protocol v1 + Telemetry/Control extensions (10 Hz Notify + Indicate + optional Telemetry) with shared cross-platform test vectors
  * [x] Native Kotlin Android app (scan/select, remembered reconnect, 3-gear switching, `g/kg`, wireless tare, live battery & USB charging badge, live 30 s waveform chart & jitter stats, 3-step recipe assistant with audio/LED alerts, raw ADC & zero-track diagnostics, PIN-guarded multi-point calibration, SQLite history & CSV export)
* **Planned Extensions**:
  * [ ] `V2.2` SMT assembly, 6-part THT soldering, rail bring-up, and physical test-weight characterization (logged under `tests/`)

---

## Repository Structure

```text
.
├── hardware/           # Current V2.2 EasyEDA Pro project, 4-layer Gerbers, BOM, pick-and-place, alignment template, changelog
├── simulation/         # Reproducible ngspice netlists, runner script, and waveform/sweep outputs
├── firmware/           # ESP32 firmware sources (ScaleFirmware/) and portable PowerShell build/assertion script
├── android/            # Native Kotlin Android app, portable Gradle build script, and BLE Protocol v1 spec
├── tests/              # Shared protocol test vectors, module 1–7 test records, and bench data folders
├── references/         # ESP32 dev-board pinout references and flashing notes
└── docs/               # Course assignment documents (Chinese) and three-week engineering plan
```

---

## Safety Notes & Documentation Index

* **Power, Li-ion & Flashing Safety**:
  * `J_BAT` (PH2.0-2P) requires a **protected single-cell 3.7 V LiPo battery**. Polarity on off-the-shelf PH2.0 leads varies by vendor — **always verify `+ / -` with a multimeter against the board silkscreen before plugging in**.
  * **No-Unplug USB Flashing**: Flip the master switch **`SW_PWR` to OFF** and flash the ESP32 directly over its USB port (`D5` blocks 5 V back-feed, `J3.19` is NC, and `R22–R24` 1 kΩ limit ADC clamp current). Before plugging USB while `SW_PWR = ON` for serial logging, verify with a multimeter that your ESP32 board includes a blocking Schottky diode between USB `VBUS` and its `V5` pin.
* **Replication Checks**: Print [hardware/ESP32_Alignment.pdf](hardware/ESP32_Alignment.pdf) at 100% scale to verify your ESP32 board's 25.40 mm header pitch and orientation, and confirm your load cell's wiring order (`J_SENSOR` XH2.54-4P from the square pad upward: `E+`, `E−`, `S−`, `S+`).
* **Detailed Documentation** *(most engineering logs are in Chinese)*:
  * Hardware & bring-up: [hardware/README.md](hardware/README.md) · [hardware/assembly.md](hardware/assembly.md) · [hardware/CHANGELOG.md](hardware/CHANGELOG.md)
  * Simulation: [simulation/README.md](simulation/README.md)
  * Firmware & Android: [firmware/README.md](firmware/README.md) · [android/README.md](android/README.md) · [android/ble-protocol.md](android/ble-protocol.md)
  * Planning & test records: [docs/project-plan.md](docs/project-plan.md) · [tests/README.md](tests/README.md) · [tests/integration/module-7.md](tests/integration/module-7.md)
