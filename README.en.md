# Bluetooth Scale (BLE Scale)

[中文](README.md) · [Hardware](hardware/README.md) · [Simulation](simulation/README.md) · [ESP32 Firmware](firmware/README.md) · [Android App](android/README.md) · [BLE Protocol](android/ble-protocol.md) · [Tests](tests/README.md)

![Hardware](https://img.shields.io/badge/Hardware-PCB%20V1.5.1%20%282--Layer%20100%C3%9780mm%29-2ea44f)
![Frontend](https://img.shields.io/badge/Frontend-INA333%20%2B%20ADS1232%2024--bit-0969da)
![Firmware](https://img.shields.io/badge/Firmware-ESP32%20%28Arduino%203.3.12--cn%29-E7352C)
![Android](https://img.shields.io/badge/Android-Kotlin%20v0.1.1%20%28API%2026--35%29-3DDC84)
![Protocol](https://img.shields.io/badge/BLE%20Protocol-v1%20%2810%20Hz%20Notify%29-6f42c1)

A full-stack **Bluetooth digital scale** built as an analog electronics coursework project and documented for reproducible builds. The repository includes the **2-layer EasyEDA Pro PCB**, **ngspice front-end stability simulations**, **ESP32 firmware**, a **native Kotlin Android app**, and a shared **binary BLE protocol with cross-platform test vectors**.

The design targets a **0–10 kg range with 5 g display increments** (physical accuracy, repeatability, and drift are pending bench verification on assembled hardware), prioritizing an inspectable discrete analog front end, hand-solderable packages, and end-to-end software-simulated bring-up before hardware assembly.

---

## Design Targets

| Metric | Target | Current Verification Status |
| --- | --- | --- |
| Range / Display Increment | `0–10 kg` / `5 g` (`1 g` protocol resolution, `1 mg` internal filter resolution) | Conversion & simulated integration passed; physical bench tests pending |
| Accuracy / Repeatability / Eccentricity | Error `±5 g` (±1d), repeatability `≤ 2.5 g`, corner load `≤ 10 g` | Pending calibration and test-weight sweep on assembled PCB |
| Wireless Update Rate | `10 Hz` BLE notifications / `≥ 5 Hz` phone display refresh | Measured **`10.0 Hz`** on both ESP32 notify and Android screen capture (simulated) |
| Continuous Stability | `≥ 30 min` continuous operation | Pending physical prototype measurement |

---

## System Architecture

The measurement path is **ratiometric**: load-cell excitation and the `ADS1232` reference voltage share the same regulated analog `3.3 V` rail (`3V3_A`), canceling slow supply drift. Analog `3V3_A` and the ESP32 digital `3.3 V` (`3V3_D`) remain isolated and share ground only.

```mermaid
flowchart LR
    subgraph Power["Power & Protection"]
        J1["J1 USB-C 5V"] --> U5["U5 TPS2553D (Current Limit / Rev Protection)"]
        J2["J2 Optional 5V Battery"] --> JP1["JP1 Power Select"]
        U5 --> JP1
        JP1 -->|"5V_SYS"| U4["U4 TPS7A2033 (Analog LDO 3V3_A)"]
        JP1 -->|"JP2 Jumper"| ESP5V["ESP32 5V Input"]
    end

    subgraph Analog["Ratiometric Analog Front End"]
        LC["4-Wire Full-Bridge Load Cell (E+ / E- / S- / S+)"] -->|"R1/R2 100Ω + C1"| INA["U1 INA333 (R3=1kΩ 0.1%, G≈101)"]
        REF["U3 REF3012 (VBIAS ≈ 1.25V)"] --> INA
        INA -->|"R4/R5 100Ω + C2 100nF"| ADC["U2 ADS1232 24-bit ADC (CH1 / G=1 / 10 SPS)"]
    end

    subgraph Digital["MCU, Peripherals & Mobile App"]
        ADC <-->|"GPIO34 DOUT / GPIO25 SCLK / GPIO26 PDWN"| ESP["Plug-in ESP32 Dev Board (J3/J5 + 3V3_D Return)"]
        IO["SW1 Tare · D1 LED · J4 5V Buzzer Driver"] <--> ESP
        ESP <-->|"BLE 4.2 GATT v1 (10Hz Notify + Indicate)"| APP["Native Kotlin Android App (Live Weight · 2-Step Cal · Reconnect)"]
    end

    U4 -.->|"3V3_A Excitation & REFP"| LC
    U4 -.->|"3V3_A"| ADC
```

---

## Module Overview

### 1. Hardware PCB & Circuit Simulation ([`hardware/`](hardware/README.md) · [`simulation/`](simulation/README.md))

* **PCB Summary**: `100 × 80 mm` 2-layer board (within standard free-prototype dimensions), 45 populated parts, 20 tented vias, 79 distinct drilled features. All ICs use leaded packages (no QFN/DFN/BGA) and passives are predominantly 0805 for hand assembly.
* **Signal Chain & Testability**:
  * `INA333` instrumentation amplifier (`R3 = 1 kΩ ±0.1%`, `G ≈ 101`) biased at `~1.25 V` by `REF3012`, followed by `R4/R5 = 100 Ω ±0.1%` and `C2 = 100 nF` RC filtering into `ADS1232` (internal oscillator, channel 1, gain 1, 10 SPS).
  * Dual `1×19` (`2.54 mm` pitch, `25.40 mm` row spacing) sockets for an external ESP32 dev board with a dual-sided copper keep-out under the RF antenna, plus six test points (`TP1 GND`, `TP2 5V_SYS`, `TP3 3V3_A`, `TP4 VBIAS`, `TP5 AMP_OUT`, `TP6 3V3_D`).
* **Revision Tracking**:
  * **Fabricated First Prototype (Git tag `v1.5`)**: `2026-12-07 11:15` Gerber package (`SW1` contact fix included, SHA-256 `01fbe49c...`), ordered for fabrication.
  * **Current Workspace (`V1.5.1`)**: Incorporates the `2026-12-16` ground-via clearance moves, `3V3_D` return-path reroute, and unified silkscreen. Passes strict PCB DRC with 0 violations (only the expected floating `U5.4` open-drain `FAULT` schematic warning). Earlier snapshots are archived via Git tags (`v1.3`–`v1.5.1`); see [hardware/CHANGELOG.md](hardware/CHANGELOG.md).
* **ngspice Verification**: Standalone `ngspice 41` runs with the TI `INA333` SPICE model reproduced sustained oscillation with `47 Ω` at `R4/R5` and confirmed stability with `100 Ω` (adopted in V1.5+), alongside power-switching, buzzer, LED, and tare-button checks.

### 2. ESP32 Firmware ([`firmware/`](firmware/README.md))

Built with Arduino CLI and ESP32 Arduino core `3.3.12-cn` (`esp32:esp32:esp32`), organized as dependency-free C++ headers centered around [ScaleFirmware.ino](firmware/ScaleFirmware/ScaleFirmware.ino):

* **Dual Sample Sources ([`AdcSampling.h`](firmware/ScaleFirmware/AdcSampling.h) · [`Esp32Ads1232Pins.h`](firmware/ScaleFirmware/Esp32Ads1232Pins.h))**:
  * Default builds drive the `ADS1232` (`GPIO34 DOUT`, `GPIO25 SCLK`, `GPIO26 PDWN`), decoding signed 24-bit codes with `timeout`, `missed_ready`, and `data_line_fault` diagnostics.
  * `-Simulated` builds emit deterministic synthetic samples every ~100 ms and expose a 115200-baud serial console (`raw <code>`, `zero`, `ref <grams>`, `cancel`, `status`) for hardware-free app bring-up.
* **Filtering & Weight Conversion ([`Weighing.h`](firmware/ScaleFirmware/Weighing.h))**: 3-sample median filter supporting both load-cell polarities, internal milligram retention (`filtered_mg`), bidirectional `±10,000 g` over-range detection, and automatic filter reset on faults or recalibration.
* **Two-Step Calibration & NVS Persistence ([`Calibration.h`](firmware/ScaleFirmware/Calibration.h) · [`CalibrationNvs.h`](firmware/ScaleFirmware/CalibrationNvs.h))**: Enforces a 500 ms settling wait plus 20-sample stability (`≤ 512` code span) and minimum span (`≥ 4096` codes) checks before committing to ESP32 NVS with an incrementing revision counter. Real and simulated modes use separate NVS namespaces (`scale-cal` / `scale-sim-cal`).
* **BLE GATT Service ([`ScaleBleService.cpp`](firmware/ScaleFirmware/ScaleBleService.cpp) · [`BleSession.h`](firmware/ScaleFirmware/BleSession.h))**: Advertises `Scale-XXXX` (`Scale-Sim-XXXX` in simulation), schedules 100 ms weight notifications without backlog queuing, and handles calibration writes and Indicate acknowledgments (with a 3 s confirmation timeout).
* **Compile-Time Verification**: Includes **91 `static_assert` checks** across protocol (30), sampling (16), weighing (26), calibration (11), and BLE (8) modules against shared test vectors.

### 3. Android App ([`android/`](android/README.md))

A lightweight native Kotlin application (`org.analogcircuit.scale`, `v0.1.1`, **Android 8.0–15 / API 26–35**) using only the standard Android SDK and JUnit 4:

* **Discovery & Session Lifecycle ([`ScaleBleClient.kt`](android/app/src/main/java/org/analogcircuit/scale/ScaleBleClient.kt))**: Filters BLE scans by the primary service UUID for manual scale selection, auto-subscribes to weight notifications and calibration indications, clears stale readings immediately on disconnect, and retries reconnecting to the same device within a 10 s foreground window.
* **Live Display & Two-Step Calibration UI ([`MainActivity.kt`](android/app/src/main/java/org/analogcircuit/scale/MainActivity.kt) · [`ScaleCalibration.kt`](android/app/src/main/java/org/analogcircuit/scale/ScaleCalibration.kt))**: Renders weights rounded to 5 g increments, clearly tags simulated sources and abnormal states (uncalibrated / unavailable / over-range), and drives zero-capture and reference-weight calibration with live revision feedback.
* **Shared Protocol Tests ([`ScaleProtocol.kt`](android/app/src/main/java/org/analogcircuit/scale/ScaleProtocol.kt))**: Parses and encodes frames validated by 9 JVM unit tests (6 calibration state tests + 3 fixture tests loaded from [tests/protocol/v1-vectors.txt](tests/protocol/v1-vectors.txt)).

### 4. BLE Protocol v1 ([`android/ble-protocol.md`](android/ble-protocol.md))

* One primary GATT service (`76bdb85c-...`) with three little-endian binary characteristics, rejecting frames with unexpected version or length:
  * **Weight (Notify, 8 bytes)**: version, status (`valid` / `needs_calibration` / `unavailable` / `over_range`), unit, source (`ADS1232` / `simulation`), `u16` sequence number, and `i16` signed grams (`−10000`..`10000`).
  * **Calibration Command (Write with Response, 6 bytes)**: version, operation (`capture_zero` / `capture_reference` / `cancel`), `u16` request ID, and `u16` reference mass (g).
  * **Calibration Status & Ack (Read / Indicate, 8 bytes)**: version, echoed operation, 10 status codes, state flags, echoed request ID, and `u16` persisted revision.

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

# Run all 91 compile-time static_assert checks across 5 modules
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
| PCB DRC & Gerber Audit | ✅ Verified | 0 strict PCB DRC errors; `v1.5` and `V1.5.1` Gerbers independently verified for 0 opens/shorts and full mask/keep-out compliance ([assembly.md](hardware/assembly.md)) |
| Front-End SPICE Simulation | ✅ Verified | `ngspice 41` + TI `INA333` model confirmed `100 Ω` stability vs. `47 Ω` oscillation ([simulation/README.md](simulation/README.md)) |
| Firmware Build & Static Checks | ✅ Verified | Both ADS1232 and simulated builds compile cleanly; 91/91 `static_assert` checks pass ([tests/README.md](tests/README.md)) |
| Android Build & Unit Tests | ✅ Verified | `v0.1.1` debug APK builds cleanly; 9/9 JVM unit tests pass ([module-6.md](tests/android/module-6.md)) |
| Simulated End-to-End Bench | ✅ Core Passed | Physical ESP32-D0WD-V3 (`Scale-Sim-DC85`) + Android phone verified two-step calibration, ±10 kg range/over-range, NVS persistence, auto-reconnect, and **10.0 Hz** TX/display rates ([module-7.md](tests/integration/module-7.md)) |
| Physical PCB Assembly & Weighing | ⏳ In Progress | First prototype (`v1.5`) ordered; soldering, test-point bring-up, test-weight accuracy/repeatability/eccentricity, and 30-min drift tests pending |

---

## Roadmap

* **First Release (Implemented — v0.1 / Hardware V1.5–V1.5.1)**:
  * [x] 100 × 80 mm 2-layer analog front-end + USB-C PCB and ngspice stability verification
  * [x] ESP32 ADS1232 driver and software-simulated ADC mode
  * [x] 3-point median filter, bidirectional ±10 kg conversion, and NVS-backed two-step calibration
  * [x] BLE Protocol v1 (10 Hz Notify + Indicate acknowledgments) with shared cross-platform test vectors
  * [x] Native Kotlin Android app (scan/select, 5 g display, wireless two-step calibration, 10 s reconnect)
* **Planned Extensions**:
  * [ ] `v1.5` board soldering, rail bring-up, and physical test-weight characterization (logged under `tests/`)
  * [ ] Remaining edge-case tests (reconnect timeout exhaustion, mid-calibration cancel)
  * [ ] Hardware (`SW1`) & wireless tare, unit switching, and weighing history log
  * [ ] Multi-step recipe weighing state machine with LED/buzzer alerts (`recipe_alert`) and multi-point piecewise calibration
  * [ ] Optional battery charging and automatic power-path switching evaluation

---

## Repository Structure

```text
.
├── hardware/           # Current V1.5.1 EasyEDA Pro project, Gerbers, BOM, pick-and-place, alignment template, changelog
├── simulation/         # Reproducible ngspice netlists, runner script, and waveform/sweep outputs
├── firmware/           # ESP32 firmware sources (ScaleFirmware/) and PowerShell build/assertion script
├── android/            # Native Kotlin Android app, Gradle build script, and BLE Protocol v1 spec
├── tests/              # Shared protocol test vectors, module 1–7 test records, and bench data folders
├── references/         # ESP32 dev-board pinout references and flashing notes
└── docs/               # Course assignment documents (Chinese) and three-week engineering plan
```

---

## Safety Notes & Documentation Index

* **Power & Flashing Safety**: The board has **no onboard battery charger and no automatic power-path switch**. Power down before moving `JP1` (1–2 for USB-C `J1`, 2–3 for an external regulated 5 V battery module at `J2`). Before flashing the ESP32 over USB, **disconnect all power and USB cables, remove `JP2`, and unplug the ESP32 board to flash it standalone** (removing `JP2` alone still allows USB power to back-feed `ADS1232` digital `3V3_D` via `J3-19`).
* **Replication Checks**: Print [hardware/ESP32_Alignment.pdf](hardware/ESP32_Alignment.pdf) at 100% scale to verify your ESP32 board's 25.40 mm header pitch and orientation, and confirm your load cell's wiring order (`J_SENSOR` from the square pad upward: `E+`, `E−`, `S−`, `S+`).
* **Detailed Documentation** *(most engineering logs are in Chinese)*:
  * Hardware & bring-up: [hardware/README.md](hardware/README.md) · [hardware/assembly.md](hardware/assembly.md) · [hardware/CHANGELOG.md](hardware/CHANGELOG.md)
  * Simulation: [simulation/README.md](simulation/README.md)
  * Firmware & Android: [firmware/README.md](firmware/README.md) · [android/README.md](android/README.md) · [android/ble-protocol.md](android/ble-protocol.md)
  * Planning & test records: [docs/project-plan.md](docs/project-plan.md) · [tests/README.md](tests/README.md) · [tests/integration/module-7.md](tests/integration/module-7.md)
