param(
    [switch]$Offline,
    [switch]$UnitTestsOnly,
    [ValidatePattern('^[a-zA-Z0-9-]+$')]
    [string]$OutputName
)

$ErrorActionPreference = 'Stop'
$projectRoot = (Get-Item -LiteralPath $PSScriptRoot).Parent.FullName
$buildRoot = Join-Path $projectRoot '.scale-build'
$env:ANDROID_HOME = Join-Path $buildRoot 'android-sdk'
$env:JAVA_HOME = (Get-ChildItem -LiteralPath (Join-Path $buildRoot 'jdk') -Directory |
    Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'bin/javac.exe') } |
    Select-Object -First 1).FullName
$env:GRADLE_USER_HOME = Join-Path $buildRoot 'gradle-user'
$env:ANDROID_USER_HOME = Join-Path $buildRoot 'android-user'
$env:TEMP = Join-Path $buildRoot 'tmp'
$env:TMP = $env:TEMP
New-Item -ItemType Directory -Force -Path $env:TEMP,$env:GRADLE_USER_HOME,$env:ANDROID_USER_HOME | Out-Null
$env:JAVA_TOOL_OPTIONS = '"-Duser.home=' + $env:ANDROID_USER_HOME + '" "-Djava.io.tmpdir=' + $env:TEMP + '"'

# Stage the build under an ASCII path for the Windows Android toolchain.
$stageId = [guid]::NewGuid().ToString('N').Substring(0, 8)
$stage = Join-Path $buildRoot "android-project-$stageId"
$stageApp = Join-Path $stage 'app'
$stageFixtures = Join-Path $stage 'protocol-fixtures'
New-Item -ItemType Directory -Path $stage,$stageApp,$stageFixtures | Out-Null
foreach ($name in @('settings.gradle.kts','build.gradle.kts','gradle.properties')) {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination $stage
}
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'app/build.gradle.kts') -Destination $stageApp
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'app/src') -Destination $stageApp -Recurse
$fixtures = Join-Path (Split-Path $PSScriptRoot) 'tests/protocol/v1-vectors.txt'
Copy-Item -LiteralPath $fixtures -Destination $stageFixtures

$gradle = Join-Path $buildRoot 'gradle/gradle-8.10.2/bin/gradle.bat'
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
