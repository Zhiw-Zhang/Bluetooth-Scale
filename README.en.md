# Bluetooth Scale

[中文](README.md) · [Hardware](hardware/README.md) · [Firmware](firmware/README.md) · [Android](android/README.md) · [Tests](tests/README.md)

A four-wire load cell feeds an INA333 instrumentation amplifier and an ADS1232 ADC. An ESP32 development board sends weight readings over Bluetooth Low Energy to a Kotlin Android app. The design targets a 10 kg range with 5 g display increments. Physical accuracy, repeatability and drift still need bench measurements.

## Hardware V1.5.1

[Revision history and Git tags](hardware/CHANGELOG.md) · [ESP32 alignment template](hardware/ESP32_Alignment.pdf)

The 100 × 80 mm two-layer board uses 5 V USB-C power, 100 Ω resistors at R4 and R5, and two 19-pin sockets for the ESP32. Check the actual board against the 25.40 mm row spacing and pin orientation before ordering. The optional J2 input expects a regulated 5 V module. The board has no battery charger.

- [EasyEDA Pro project](hardware/BLE_Scale.eprj2) and [Gerber archive](hardware/fabrication/BLE_Scale_V1.5.1_Gerber.zip)
- [Bill of materials](hardware/BLE_Scale_BOM.xlsx) and [pick-and-place coordinates](hardware/fabrication/BLE_Scale_V1.5.1_PickPlace.xlsx)
- [Assembly notes and test points](hardware/assembly.md) and [ESP32 references](references/esp32/README.md)

With the component side facing you and the main USB-C port at the bottom, read J_SENSOR from the square pad upward as E+, E−, S−, S+. Check the sensor's excitation rating and lead labels. For flashing, disconnect both board supplies and USB, remove JP2 and take out the ESP32. Unplug USB before reinstalling the module and jumper.

## Build and test

Run these commands from the repository root in PowerShell 7 on Windows. The firmware uses Arduino CLI, ESP32 core `3.3.12-cn`, and Python 3 for protocol checks. Override the machine-specific defaults with `-ArduinoCli` and `-InstalledArduinoData` if needed.

```powershell
pwsh -NoProfile -File ./firmware/build.ps1
pwsh -NoProfile -File ./firmware/build.ps1 -Simulated
pwsh -NoProfile -File ./firmware/build.ps1 -CheckProtocol -CheckSampling -CheckWeighing -CheckCalibration -CheckBle
```

The default build reads the ADC. The simulated build generates samples for app and calibration tests. Both sides use the same [BLE protocol](android/ble-protocol.md) and [test vectors](tests/protocol/v1-vectors.txt).

The Android script expects a JDK 17 folder under `.scale-build/jdk/`, Gradle under `.scale-build/gradle/gradle-8.10.2/` and an SDK with API 35 and Build Tools 35.0.0 under `.scale-build/android-sdk/`. The first run needs network access for uncached dependencies.

```powershell
pwsh -NoProfile -File ./android/build.ps1
```

This builds the debug APK and runs JVM unit tests. Find the APK and XML reports under `.scale-build/android-output/`. Add `-Offline` to use cached dependencies or `-UnitTestsOnly` to skip the APK.

## Project records

The [simulation guide](simulation/README.md) covers the earlier V1.4 ngspice comparison of 47 Ω and 100 Ω. See [integration records](tests/integration/module-7.md) for the distinction between simulated inputs and physical measurements. The [project plan](docs/project-plan.md), [original coursework](docs/course/), and detailed engineering notes remain in Chinese.
