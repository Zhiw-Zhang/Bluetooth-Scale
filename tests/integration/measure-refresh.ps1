param(
    [Parameter(Mandatory)]
    [string]$FirmwareLog,
    [Parameter(Mandatory)]
    [string]$AndroidLog
)

$ErrorActionPreference = 'Stop'

function Get-Timing([long[]]$Times, [string]$Stream) {
    if ($Times.Count -lt 2) { throw "$Stream has fewer than two data points." }
    $maxGap = 0
    for ($i = 1; $i -lt $Times.Count; $i++) {
        $gap = $Times[$i] - $Times[$i - 1]
        if ($gap -lt 0) { throw "$Stream timestamps went backward. Select one continuous run." }
        $maxGap = [Math]::Max($maxGap, $gap)
    }
    $seconds = ($Times[-1] - $Times[0]) / 1000.0
    if ($seconds -lt 10) { throw "$Stream observation must span at least 10 seconds." }
    [pscustomobject]@{
        Stream = $Stream
        Events = $Times.Count
        Seconds = $seconds
        RateHz = [Math]::Round(($Times.Count - 1) / $seconds, 3)
        MaxGapMs = $maxGap
    }
}

$queued = @(foreach ($line in Get-Content -LiteralPath $FirmwareLog) {
    if ($line -match '# BLE notify ms=(\d+) seq=\d+ status=\d+ queued=1\s*$') { [long]$Matches[1] }
})
$frames = [Collections.Generic.List[long]]::new()
$views = [Collections.Generic.List[long]]::new()
$changes = 0
foreach ($line in Get-Content -LiteralPath $AndroidLog) {
    if ($line -match '\bweight_frame ms=(\d+) seq=\d+ status=\d+\s*$') {
        $frames.Add([long]$Matches[1])
    } elseif ($line -match '\bweight_view ms=(\d+) seq=\d+ grams=(-?\d+|null) changed=(true|false)\s*$') {
        if ($views.Count -gt 0 -and $Matches[2] -ne 'null' -and $Matches[3] -eq 'true') { $changes++ }
        $views.Add([long]$Matches[1])
    }
}

$sent = Get-Timing $queued 'ESP32 queued'
$received = Get-Timing $frames.ToArray() 'Android received'
$display = Get-Timing $views.ToArray() 'Android foreground'
$sent
$received
[pscustomobject]@{
    Stream = 'Android numeric changes'
    Events = $changes
    Seconds = $display.Seconds
    RateHz = [Math]::Round($changes / $display.Seconds, 3)
    MaxGapMs = $null
}
