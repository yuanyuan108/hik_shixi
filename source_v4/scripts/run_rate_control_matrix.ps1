param(
    [Parameter(Mandatory=$true)]
    [string]$InputFile,
    [string]$OutputRoot = (Join-Path (Split-Path -Parent $PSScriptRoot) "results\rate_control"),
    [string]$Detector = "centerface",
    [string]$Model = (Join-Path (Split-Path -Parent $PSScriptRoot) "third_party\models\centerface.onnx"),
    [string]$DetectorSize = "640x480",
    [string]$ScoreThreshold = "0.35",
    [string]$Roi = ""
)

$ErrorActionPreference = "Stop"
$projectRoot = Split-Path -Parent $PSScriptRoot
$transcoder = Join-Path $projectRoot "build-msvc\Release\smart_transcoder.exe"
$ffprobe = Join-Path $projectRoot "third_party\ffmpeg\bin\ffprobe.exe"
if (-not (Test-Path -LiteralPath $ffprobe)) {
    $ffprobe = Join-Path $projectRoot "ffprobe.exe"
}
if (-not (Test-Path -LiteralPath $transcoder)) { throw "Build the project first." }
New-Item -ItemType Directory -Force -Path $OutputRoot | Out-Null

$runs = @(
    [PSCustomObject]@{ Name="reference_20m"; Stage="detect"; Extra=@("--high-bitrate","20M") },
    [PSCustomObject]@{ Name="fixed_1_5m"; Stage="detect"; Extra=@("--high-bitrate","1.5M") },
    [PSCustomObject]@{ Name="fixed_3m"; Stage="detect"; Extra=@("--high-bitrate","3M") },
    [PSCustomObject]@{ Name="roi_1_5m"; Stage="roi"; Extra=@("--fixed-bitrate","1.5M","--roi-qoffset","-0.10","--roi-padding","0.15") },
    [PSCustomObject]@{ Name="dynamic_1_5_3m"; Stage="dynamic"; Extra=@("--low-bitrate","1.5M","--high-bitrate","3M") },
    [PSCustomObject]@{ Name="hybrid_1_5_3m_roi_strict"; Stage="hybrid"; Extra=@(
        "--low-bitrate","1.5M","--high-bitrate","3M",
        "--roi-qoffset","-0.10","--roi-padding","0.15","--roi-alignment","16",
        "--enter-hits","1","--enter-window","1","--exit-misses","1") }
)

foreach ($run in $runs) {
    $video = Join-Path $OutputRoot "$($run.Name).mp4"
    $metrics = Join-Path $OutputRoot "$($run.Name)_metrics.csv"
    $arguments = @(
        "--stage", $run.Stage, "--input", $InputFile, "--output", $video,
        "--detector", $Detector, "--model", $Model,
        "--detector-size", $DetectorSize, "--score-threshold", $ScoreThreshold,
        "--metrics", $metrics
    ) + $run.Extra
    & $transcoder @arguments
    if ($LASTEXITCODE -ne 0) { throw "Transcode failed: $($run.Name)" }
    & (Join-Path $PSScriptRoot "analyze_bitrate.ps1") `
        -InputFile $video `
        -OutputCsv (Join-Path $OutputRoot "$($run.Name)_bitrate_1s.csv") `
        -Ffprobe $ffprobe
}

$detectedRows = @(Import-Csv (Join-Path $OutputRoot "reference_20m_metrics.csv") |
    Where-Object boxes_xywh)
if (-not $Roi) {
    $first = $detectedRows | Select-Object -First 1
    if ($first) {
        $parts = (($first.boxes_xywh -split '\|')[0] -split ':')
        $Roi = "$($parts[0]):$($parts[1]):$($parts[2]):$($parts[3])"
    }
}
$roiStart = if ($detectedRows.Count) { [double]$detectedRows[0].pts_seconds } else { 0.0 }
$roiEnd = if ($detectedRows.Count) { [double]$detectedRows[-1].pts_seconds + 0.04 } else { 0.0 }

& (Join-Path $PSScriptRoot "compare_video_quality.ps1") `
    -Reference (Join-Path $OutputRoot "reference_20m.mp4") `
    -Candidates @(
        (Join-Path $OutputRoot "fixed_1_5m.mp4"),
        (Join-Path $OutputRoot "roi_1_5m.mp4"),
        (Join-Path $OutputRoot "fixed_3m.mp4"),
        (Join-Path $OutputRoot "dynamic_1_5_3m.mp4"),
        (Join-Path $OutputRoot "hybrid_1_5_3m_roi_strict.mp4")) `
    -Roi $Roi `
    -RoiStartSeconds $roiStart `
    -RoiEndSeconds $roiEnd `
    -OutputCsv (Join-Path $OutputRoot "video_quality_summary.csv")

& (Join-Path $PSScriptRoot "analyze_rate_control.ps1") `
    -MetricsCsv (Join-Path $OutputRoot "dynamic_1_5_3m_metrics.csv") `
    -BitrateCsv (Join-Path $OutputRoot "dynamic_1_5_3m_bitrate_1s.csv") `
    -OutputCsv (Join-Path $OutputRoot "dynamic_rate_control_windows.csv") `
    -ReportPath (Join-Path $OutputRoot "dynamic_rate_control_report.md")

& (Join-Path $PSScriptRoot "analyze_rate_control.ps1") `
    -MetricsCsv (Join-Path $OutputRoot "hybrid_1_5_3m_roi_strict_metrics.csv") `
    -BitrateCsv (Join-Path $OutputRoot "hybrid_1_5_3m_roi_strict_bitrate_1s.csv") `
    -OutputCsv (Join-Path $OutputRoot "hybrid_rate_control_windows.csv") `
    -ReportPath (Join-Path $OutputRoot "hybrid_rate_control_report.md")

Write-Output "Rate-control matrix complete: $OutputRoot"
