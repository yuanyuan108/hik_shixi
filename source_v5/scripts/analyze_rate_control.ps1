param(
    [Parameter(Mandatory=$true)]
    [string]$MetricsCsv,
    [Parameter(Mandatory=$true)]
    [string]$BitrateCsv,
    [string]$OutputCsv = "rate_control_windows.csv",
    [string]$ReportPath = "rate_control_report.md"
)

$ErrorActionPreference = "Stop"
$metrics = Import-Csv -LiteralPath $MetricsCsv
$actual = @{}
foreach ($row in Import-Csv -LiteralPath $BitrateCsv) {
    $actual[[int]$row.second] = [int64]$row.bitrate_bps
}

$groups = $metrics | Group-Object { [Math]::Floor([double]$_.pts_seconds) }
$windows = foreach ($group in $groups) {
    $second = [int]$group.Name
    $meanTarget = ($group.Group | Measure-Object -Property target_bitrate_bps -Average).Average
    $highFrames = @($group.Group | Where-Object bitrate_state -eq "high").Count
    $detectedFrames = @($group.Group | Where-Object { [int]$_.detection_count -gt 0 }).Count
    $actualBitrate = if ($actual.ContainsKey($second)) { $actual[$second] } else { 0 }
    [PSCustomObject]@{
        second = $second
        frames = $group.Count
        detected_fraction = [Math]::Round($detectedFrames / [double]$group.Count, 4)
        high_state_fraction = [Math]::Round($highFrames / [double]$group.Count, 4)
        mean_target_bitrate_bps = [int64][Math]::Round($meanTarget)
        actual_packet_bitrate_bps = $actualBitrate
        actual_minus_target_percent = if ($meanTarget -gt 0) { [Math]::Round(100.0 * ($actualBitrate - $meanTarget) / $meanTarget, 2) } else { 0.0 }
    }
}
$windows | Export-Csv -LiteralPath $OutputCsv -NoTypeInformation -Encoding UTF8

$switches = @($metrics | Where-Object { $_.state_changed -eq "1" }).Count
$detected = @($metrics | Where-Object { [int]$_.detection_count -gt 0 }).Count
$detectedHigh = @($metrics | Where-Object { [int]$_.detection_count -gt 0 -and $_.bitrate_state -eq "high" }).Count
$high = @($metrics | Where-Object bitrate_state -eq "high").Count
$meanTargetAll = ($metrics | Measure-Object -Property target_bitrate_bps -Average).Average
$meanActual = ($windows | Measure-Object -Property actual_packet_bitrate_bps -Average).Average
$duration = if ($metrics.Count -gt 1) { [double]$metrics[-1].pts_seconds - [double]$metrics[0].pts_seconds } else { 0.0 }

$writer = [System.IO.StreamWriter]::new($ReportPath, $false, [System.Text.UTF8Encoding]::new($false))
try {
    $writer.WriteLine("# Rate-control verification")
    $writer.WriteLine("")
    $writer.WriteLine("| Metric | Value |")
    $writer.WriteLine("|---|---:|")
    $writer.WriteLine("| Frames | $($metrics.Count) |")
    $writer.WriteLine("| Detected frames | $detected |")
    $writer.WriteLine("| High-state frames | $high |")
    $writer.WriteLine(("| Detection-to-high recall | {0:P2} |" -f $(if ($detected) { $detectedHigh / [double]$detected } else { 0 })))
    $writer.WriteLine("| State switches | $switches |")
    $writer.WriteLine(("| Switches/minute | {0:F3} |" -f $(if ($duration) { 60.0 * $switches / $duration } else { 0 })))
    $writer.WriteLine(("| Mean target bitrate/bps | {0:F0} |" -f $meanTargetAll))
    $writer.WriteLine(("| Mean actual packet bitrate/bps | {0:F0} |" -f $meanActual))
    $writer.WriteLine("")
    $writer.WriteLine("The target is a VBV window target, not an exact per-frame byte quota. Static content can undershoot when filler is disabled; GOP and forced keyframes can overshoot short windows.")
} finally {
    $writer.Dispose()
}
Write-Output "Rate-control windows: $OutputCsv"
Write-Output "Rate-control report: $ReportPath"
