param(
    [Parameter(Mandatory=$true)]
    [string]$InputFile,
    [Parameter(Mandatory=$true)]
    [string]$OutputFile,
    [string]$ReportPath = "timestamp_diagnosis.md",
    [string]$TimelineCsv = "timestamp_timeline.csv",
    [string]$Ffprobe = (Join-Path (Split-Path -Parent $PSScriptRoot) "third_party\ffmpeg\bin\ffprobe.exe")
)

$ErrorActionPreference = "Stop"
if (-not (Test-Path -LiteralPath $Ffprobe)) {
    $portableProbe = Join-Path (Split-Path -Parent $PSScriptRoot) "ffprobe.exe"
    if (Test-Path -LiteralPath $portableProbe) { $Ffprobe = $portableProbe }
}

function Invoke-FfprobeJson {
    param([string[]]$Arguments)
    $json = & $Ffprobe @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "ffprobe failed: $($Arguments -join ' ')"
    }
    return ($json -join "`n") | ConvertFrom-Json
}

function Convert-Rational {
    param([string]$Value)
    $parts = $Value -split '/'
    if ($parts.Count -ne 2 -or [double]$parts[1] -eq 0) { return 0.0 }
    return [double]$parts[0] / [double]$parts[1]
}

function Get-Percentile {
    param([double[]]$Values, [double]$Quantile)
    if (-not $Values -or $Values.Count -eq 0) { return 0.0 }
    $sorted = $Values | Sort-Object
    $position = $Quantile * ($sorted.Count - 1)
    $lower = [int][Math]::Floor($position)
    $upper = [int][Math]::Ceiling($position)
    $fraction = $position - $lower
    return [double]$sorted[$lower] * (1.0 - $fraction) + [double]$sorted[$upper] * $fraction
}

function Get-TimingAnalysis {
    param([string]$Path, [string]$Label)

    $probe = Invoke-FfprobeJson -Arguments @(
        "-v", "error", "-select_streams", "v:0",
        "-show_entries", "stream=codec_name,width,height,r_frame_rate,avg_frame_rate,time_base,duration,nb_frames:frame=best_effort_timestamp_time,pkt_duration_time",
        "-show_frames", "-of", "json", $Path
    )
    $stream = $probe.streams[0]
    $pts = [System.Collections.Generic.List[double]]::new()
    foreach ($frame in $probe.frames) {
        if ($null -ne $frame.best_effort_timestamp_time) {
            $pts.Add([double]$frame.best_effort_timestamp_time)
        }
    }
    $deltas = [System.Collections.Generic.List[double]]::new()
    for ($index = 1; $index -lt $pts.Count; $index++) {
        $deltas.Add($pts[$index] - $pts[$index - 1])
    }
    $positive = @($deltas | Where-Object { $_ -gt 0 })
    $median = Get-Percentile -Values $positive -Quantile 0.5
    $gapCount = if ($median -gt 0) {
        @($deltas | Where-Object { $_ -gt 1.5 * $median }).Count
    } else { 0 }
    $duplicateCount = if ($median -gt 0) {
        @($deltas | Where-Object { $_ -ge 0 -and $_ -lt 0.5 * $median }).Count
    } else { 0 }
    $nonMonotonicCount = @($deltas | Where-Object { $_ -le 0 }).Count
    $duration = if ($pts.Count -gt 1) {
        $pts[$pts.Count - 1] - $pts[0] + $median
    } else { [double]$stream.duration }

    return [PSCustomObject]@{
        Label = $Label
        Path = (Resolve-Path -LiteralPath $Path).Path
        Codec = [string]$stream.codec_name
        Width = [int]$stream.width
        Height = [int]$stream.height
        AverageFps = Convert-Rational ([string]$stream.avg_frame_rate)
        RealFps = Convert-Rational ([string]$stream.r_frame_rate)
        TimeBase = [string]$stream.time_base
        Frames = $pts.Count
        DurationSeconds = $duration
        MedianDeltaMs = 1000.0 * $median
        P95DeltaMs = 1000.0 * (Get-Percentile -Values $positive -Quantile 0.95)
        MinDeltaMs = if ($positive.Count) { 1000.0 * ($positive | Measure-Object -Minimum).Minimum } else { 0.0 }
        MaxDeltaMs = if ($positive.Count) { 1000.0 * ($positive | Measure-Object -Maximum).Maximum } else { 0.0 }
        GapCount = $gapCount
        DuplicateCount = $duplicateCount
        NonMonotonicCount = $nonMonotonicCount
        Pts = $pts
        Deltas = $deltas
    }
}

$input = Get-TimingAnalysis -Path $InputFile -Label "input"
$output = Get-TimingAnalysis -Path $OutputFile -Label "output"
$maximumFrames = [Math]::Max($input.Frames, $output.Frames)
$timeline = for ($index = 0; $index -lt $maximumFrames; $index++) {
    [PSCustomObject]@{
        frame_index = $index
        input_pts_seconds = if ($index -lt $input.Pts.Count) { $input.Pts[$index] } else { $null }
        output_pts_seconds = if ($index -lt $output.Pts.Count) { $output.Pts[$index] } else { $null }
        input_delta_ms = if ($index -gt 0 -and $index - 1 -lt $input.Deltas.Count) { 1000.0 * $input.Deltas[$index - 1] } else { $null }
        output_delta_ms = if ($index -gt 0 -and $index - 1 -lt $output.Deltas.Count) { 1000.0 * $output.Deltas[$index - 1] } else { $null }
    }
}
$timeline | Export-Csv -LiteralPath $TimelineCsv -NoTypeInformation -Encoding UTF8

$durationErrorMs = 1000.0 * [Math]::Abs($output.DurationSeconds - $input.DurationSeconds)
$frameDifference = $output.Frames - $input.Frames
$verdict = if (
    $frameDifference -eq 0 -and
    $output.NonMonotonicCount -eq 0 -and
    $durationErrorMs -le [Math]::Max(50.0, 1.5 * $input.MedianDeltaMs)
) { "PASS: frame count, monotonic PTS and duration match." }
else { "CHECK: frame count, PTS or duration differs; inspect the timeline CSV." }

$writer = [System.IO.StreamWriter]::new(
    $ReportPath,
    $false,
    [System.Text.UTF8Encoding]::new($false))
try {
    $writer.WriteLine("# Video cadence and timestamp diagnosis")
    $writer.WriteLine("")
    $writer.WriteLine("Verdict: $verdict")
    $writer.WriteLine("")
    $writer.WriteLine("| Item | Input | Output |")
    $writer.WriteLine("|---|---:|---:|")
    $writer.WriteLine("| Resolution | $($input.Width)x$($input.Height) | $($output.Width)x$($output.Height) |")
    $writer.WriteLine("| Frames | $($input.Frames) | $($output.Frames) |")
    $writer.WriteLine(("| Duration/s | {0:F6} | {1:F6} |" -f $input.DurationSeconds, $output.DurationSeconds))
    $writer.WriteLine(("| avg FPS | {0:F6} | {1:F6} |" -f $input.AverageFps, $output.AverageFps))
    $writer.WriteLine("| time_base | $($input.TimeBase) | $($output.TimeBase) |")
    $writer.WriteLine(("| Median PTS delta/ms | {0:F3} | {1:F3} |" -f $input.MedianDeltaMs, $output.MedianDeltaMs))
    $writer.WriteLine(("| P95 PTS delta/ms | {0:F3} | {1:F3} |" -f $input.P95DeltaMs, $output.P95DeltaMs))
    $writer.WriteLine("| Large gaps | $($input.GapCount) | $($output.GapCount) |")
    $writer.WriteLine("| Near-duplicate timestamps | $($input.DuplicateCount) | $($output.DuplicateCount) |")
    $writer.WriteLine("| Non-monotonic timestamps | $($input.NonMonotonicCount) | $($output.NonMonotonicCount) |")
    $writer.WriteLine("")
    $writer.WriteLine("Slow processing changes wall-clock transcode time, not offline playback cadence. For a choppy output file, inspect PTS deltas, frame count and duration. For a choppy live preview, compare stage latency with the per-frame budget.")
} finally {
    $writer.Dispose()
}

Write-Output $verdict
Write-Output "Report: $ReportPath"
Write-Output "Timeline: $TimelineCsv"
