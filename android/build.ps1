param(
    [switch]$Offline,
    [switch]$UnitTestsOnly,
    [ValidatePattern('^[a-zA-Z0-9-]+$')]
    [string]$OutputName,
    [string]$JavaHome = '',
    [string]$AndroidHome = '',
    [string]$GradleBin = ''
)

$ErrorActionPreference = 'Stop'
$projectRoot = (Get-Item -LiteralPath $PSScriptRoot).Parent.FullName
$buildRoot = Join-Path $projectRoot '.scale-build'

function Resolve-AndroidHome([string]$Explicit) {
    if ($Explicit) {
        if (!(Test-Path -LiteralPath $Explicit)) { throw "Specified -AndroidHome not found: $Explicit" }
        return $Explicit
    }
    $candidates = @(
        (Join-Path $buildRoot 'android-sdk'),
        $env:ANDROID_HOME,
        $env:ANDROID_SDK_ROOT,
        $(if ($env:LOCALAPPDATA) { Join-Path $env:LOCALAPPDATA 'Android/Sdk' }),
        (Join-Path $HOME 'Android/Sdk'),
        (Join-Path $HOME 'Library/Android/sdk')
    )
    foreach ($c in $candidates) {
        if ($c -and (Test-Path -LiteralPath $c)) { return $c }
    }
    throw 'Could not locate Android SDK. Set $env:ANDROID_HOME, place SDK under .scale-build/android-sdk, or pass -AndroidHome <path>.'
}

function Resolve-JavaHome([string]$Explicit) {
    if ($Explicit) {
        if (!(Test-Path -LiteralPath $Explicit)) { throw "Specified -JavaHome not found: $Explicit" }
        return $Explicit
    }
    $localJdkRoot = Join-Path $buildRoot 'jdk'
    if (Test-Path -LiteralPath $localJdkRoot) {
        $found = Get-ChildItem -LiteralPath $localJdkRoot -Directory |
            Where-Object { (Test-Path -LiteralPath (Join-Path $_.FullName 'bin/javac.exe')) -or (Test-Path -LiteralPath (Join-Path $_.FullName 'bin/javac')) } |
            Select-Object -First 1
        if ($found) { return $found.FullName }
    }
    if ($env:JAVA_HOME -and (Test-Path -LiteralPath $env:JAVA_HOME)) { return $env:JAVA_HOME }
    $javac = Get-Command 'javac' -ErrorAction SilentlyContinue
    if ($javac) { return (Get-Item -LiteralPath $javac.Source).Directory.Parent.FullName }
    throw 'Could not locate JDK 17+. Set $env:JAVA_HOME, place JDK under .scale-build/jdk, or pass -JavaHome <path>.'
}

function Resolve-GradleBin([string]$Explicit) {
    if ($Explicit) {
        if (!(Test-Path -LiteralPath $Explicit)) { throw "Specified -GradleBin not found: $Explicit" }
        return $Explicit
    }
    $localGradleRoot = Join-Path $buildRoot 'gradle'
    if (Test-Path -LiteralPath $localGradleRoot) {
        $bat = Get-ChildItem -LiteralPath $localGradleRoot -Directory |
            ForEach-Object { Join-Path $_.FullName 'bin/gradle.bat' } |
            Where-Object { Test-Path -LiteralPath $_ } |
            Select-Object -First 1
        if ($bat) { return $bat }
    }
    $cmd = Get-Command 'gradle' -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    throw 'Could not locate Gradle. Add gradle to PATH, place Gradle under .scale-build/gradle, or pass -GradleBin <path>.'
}

$env:ANDROID_HOME = Resolve-AndroidHome $AndroidHome
$env:JAVA_HOME = Resolve-JavaHome $JavaHome
$gradle = Resolve-GradleBin $GradleBin

$env:GRADLE_USER_HOME = Join-Path $buildRoot 'gradle-user'
$env:ANDROID_USER_HOME = Join-Path $buildRoot 'android-user'
$env:TEMP = Join-Path $buildRoot 'tmp'
$env:TMP = $env:TEMP
New-Item -ItemType Directory -Force -Path $env:TEMP,$env:GRADLE_USER_HOME,$env:ANDROID_USER_HOME | Out-Null
$env:JAVA_TOOL_OPTIONS = '"-Duser.home=' + $env:ANDROID_USER_HOME + '" "-Djava.io.tmpdir=' + $env:TEMP + '"'

# Stage the build under an ASCII path for the Windows Android toolchain, and always clean up on exit.
$stageId = [guid]::NewGuid().ToString('N').Substring(0, 8)
$stage = Join-Path $buildRoot "android-project-$stageId"
$stageApp = Join-Path $stage 'app'
$stageFixtures = Join-Path $stage 'protocol-fixtures'
New-Item -ItemType Directory -Path $stage,$stageApp,$stageFixtures | Out-Null

try {
    foreach ($name in @('settings.gradle.kts','build.gradle.kts','gradle.properties')) {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination $stage
    }
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'app/build.gradle.kts') -Destination $stageApp
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'app/src') -Destination $stageApp -Recurse
    $fixtures = Join-Path (Split-Path $PSScriptRoot) 'tests/protocol/v1-vectors.txt'
    Copy-Item -LiteralPath $fixtures -Destination $stageFixtures

    $gradleArgs = @('--no-daemon', '--console=plain', '--stacktrace', '--project-dir', $stage,
        '-PscaleProtocolFixtures=../protocol-fixtures')
    if ($Offline) { $gradleArgs += '--offline' }
    $tasks = @(':app:testDebugUnitTest')
    if (!$UnitTestsOnly) { $tasks = @(':app:assembleDebug') + $tasks }
    & $gradle @gradleArgs @tasks
    if ($LASTEXITCODE) { exit $LASTEXITCODE }

    if (!$OutputName) {
        $OutputName = if ($UnitTestsOnly) { 'android-test-output' } else { 'android-output' }
    }
    $output = Join-Path $buildRoot $OutputName
    New-Item -ItemType Directory -Force -Path $output | Out-Null
    if (!$UnitTestsOnly) {
        Copy-Item -LiteralPath (Join-Path $stageApp 'build/outputs/apk/debug/app-debug.apk') -Destination $output -Force
    }
    Get-ChildItem -LiteralPath (Join-Path $stageApp 'build/test-results/testDebugUnitTest') -Filter 'TEST-*.xml' |
        Copy-Item -Destination $output -Force
    Write-Output "Android build results: $output"
} finally {
    if (Test-Path -LiteralPath $stage) {
        Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue
    }
}
