param(
    [string]$ArduinoCli = '',
    [string]$InstalledArduinoData = '',
    [switch]$CopyPackages,
    [switch]$CheckProtocol,
    [switch]$CheckSampling,
    [switch]$CheckWeighing,
    [switch]$CheckCalibration,
    [switch]$CheckBle,
    [switch]$Simulated
)

$ErrorActionPreference = 'Stop'
$projectRoot = (Get-Item -LiteralPath $PSScriptRoot).Parent.FullName

function Resolve-ArduinoCli([string]$Explicit) {
    if ($Explicit) {
        if (!(Test-Path -LiteralPath $Explicit)) { throw "Specified -ArduinoCli not found: $Explicit" }
        return $Explicit
    }
    if ($env:ARDUINO_CLI -and (Test-Path -LiteralPath $env:ARDUINO_CLI)) { return $env:ARDUINO_CLI }
    $cmd = Get-Command 'arduino-cli' -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $candidates = @(
        'D:/ZZW/Arduino IDE/resources/app/lib/backend/resources/arduino-cli.exe',
        (Join-Path $env:LOCALAPPDATA 'Programs/Arduino IDE/resources/app/lib/backend/resources/arduino-cli.exe'),
        (Join-Path $env:ProgramFiles 'Arduino IDE/resources/app/lib/backend/resources/arduino-cli.exe'),
        '/usr/local/bin/arduino-cli',
        '/usr/bin/arduino-cli'
    )
    foreach ($c in $candidates) {
        if ($c -and (Test-Path -LiteralPath $c)) { return $c }
    }
    throw 'Could not locate arduino-cli. Add it to PATH, set $env:ARDUINO_CLI, or pass -ArduinoCli <path>.'
}

function Resolve-ArduinoData([string]$Explicit) {
    if ($Explicit) {
        if (!(Test-Path -LiteralPath $Explicit)) { throw "Specified -InstalledArduinoData not found: $Explicit" }
        return $Explicit
    }
    $candidates = @(
        $env:ARDUINO_DIRECTORIES_DATA,
        $(if ($env:LOCALAPPDATA) { Join-Path $env:LOCALAPPDATA 'Arduino15' }),
        (Join-Path $HOME '.arduino15'),
        (Join-Path $HOME 'Library/Arduino15')
    )
    foreach ($c in $candidates) {
        if ($c -and (Test-Path -LiteralPath $c)) { return $c }
    }
    throw 'Could not locate Arduino15 data directory. Set $env:ARDUINO_DIRECTORIES_DATA or pass -InstalledArduinoData <path>.'
}

$ArduinoCli = Resolve-ArduinoCli $ArduinoCli
$InstalledArduinoData = Resolve-ArduinoData $InstalledArduinoData

$buildRoot = Join-Path $projectRoot '.scale-build/arduino'
$user = Join-Path $buildRoot 'user'
$downloads = Join-Path $buildRoot 'downloads'
$cache = Join-Path $buildRoot 'cache'
$env:TEMP = Join-Path $buildRoot 'tmp'
$env:TMP = $env:TEMP
New-Item -ItemType Directory -Force -Path $user,$downloads,$cache,$env:TEMP | Out-Null

# Reuse installed Arduino15 packages in place by default; pass -CopyPackages to isolate inside .scale-build.
$data = $InstalledArduinoData
if ($CopyPackages) {
    $data = Join-Path $buildRoot 'data'
    New-Item -ItemType Directory -Force -Path $data | Out-Null
    $copyMarker = Join-Path $data 'esp32-packages-copied'
    if (!(Test-Path -LiteralPath $copyMarker)) {
        Get-ChildItem -LiteralPath $InstalledArduinoData -File |
            Where-Object { $_.Name -match '^(package_.*index.*|library_index\.json(\.sig)?)$' } |
            Copy-Item -Destination $data
        foreach ($package in @('esp32', 'builtin')) {
            $installedPackage = Join-Path $InstalledArduinoData "packages/$package"
            $projectPackage = Join-Path $data "packages/$package"
            if (Test-Path -LiteralPath $installedPackage) {
                & robocopy.exe $installedPackage $projectPackage /E /MT:12 /R:1 /W:1 /NFL /NDL /NJH /NJS /NP
                if ($LASTEXITCODE -ge 8) { throw "Could not copy Arduino package $package ($LASTEXITCODE)" }
            }
        }
        New-Item -ItemType File -Path $copyMarker | Out-Null
    }
}

$configPath = Join-Path $buildRoot 'arduino-cli.yaml'
@{
    directories = @{ data = $data; user = $user; downloads = $downloads }
    build_cache = @{ path = $cache }
    metrics = @{ enabled = $false }
} | ConvertTo-Json -Depth 3 | Set-Content -Encoding utf8NoBOM -LiteralPath $configPath

$buildType = if ($CheckProtocol) { 'protocol' } else { 'firmware' }
if ($CheckSampling) { $buildType += '-sampling' }
if ($CheckWeighing) { $buildType += '-weighing' }
if ($CheckCalibration) { $buildType += '-calibration' }
if ($CheckBle) { $buildType += '-ble' }
if ($Simulated) { $buildType += '-simulation' }
$sketch = Join-Path $buildRoot "$buildType/ScaleFirmware"
$output = Join-Path $buildRoot "$buildType/output"
New-Item -ItemType Directory -Force -Path $sketch,$output | Out-Null
Copy-Item -Path (Join-Path $PSScriptRoot 'ScaleFirmware/*') -Destination $sketch -Recurse -Force

$compiledChecks = [ordered]@{}
if ($CheckProtocol) {
    $generate = Join-Path (Split-Path $PSScriptRoot) 'tests/protocol/generate_firmware_checks.py'
    $compiledChecks['protocol'] = Join-Path $sketch 'ProtocolVectors.cpp'
    & python -X utf8 $generate $compiledChecks['protocol']
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}

if ($CheckSampling) {
    $samplingChecks = Join-Path (Split-Path $PSScriptRoot) 'tests/sampling/AdcSamplingChecks.cpp'
    $compiledChecks['ADC sampling'] = Join-Path $sketch 'AdcSamplingChecks.cpp'
    Copy-Item -LiteralPath $samplingChecks -Destination $compiledChecks['ADC sampling'] -Force
}

if ($CheckWeighing) {
    $weighingChecks = Join-Path (Split-Path $PSScriptRoot) 'tests/weighing/WeighingChecks.cpp'
    $compiledChecks['weighing'] = Join-Path $sketch 'WeighingChecks.cpp'
    Copy-Item -LiteralPath $weighingChecks -Destination $compiledChecks['weighing'] -Force
}

if ($CheckCalibration) {
    $calibrationChecks = Join-Path (Split-Path $PSScriptRoot) 'tests/calibration/CalibrationChecks.cpp'
    $compiledChecks['calibration'] = Join-Path $sketch 'CalibrationChecks.cpp'
    Copy-Item -LiteralPath $calibrationChecks -Destination $compiledChecks['calibration'] -Force
}

if ($CheckBle) {
    $bleChecks = Join-Path (Split-Path $PSScriptRoot) 'tests/ble/BleSessionChecks.cpp'
    $compiledChecks['BLE transport'] = Join-Path $sketch 'BleSessionChecks.cpp'
    Copy-Item -LiteralPath $bleChecks -Destination $compiledChecks['BLE transport'] -Force
}

$compileArgs = @('--config-file', $configPath, 'compile', '--fqbn', 'esp32:esp32:esp32', '--build-path', $output)
if ($Simulated) { $compileArgs += @('--build-property', 'compiler.cpp.extra_flags=-DSCALE_SIMULATE_ADC=1') }
& $ArduinoCli @compileArgs $sketch
if ($LASTEXITCODE) { exit $LASTEXITCODE }

foreach ($module in $compiledChecks.Keys) {
    $count = @(Select-String -LiteralPath $compiledChecks[$module] -Pattern '^\s*static_assert\(').Count
    Write-Output "Compiled $count $module static_assert checks."
}
