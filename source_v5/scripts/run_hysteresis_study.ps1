param(
    [string]$ProjectRoot = (Split-Path -Parent $PSScriptRoot),
    [string]$ValidationRoot =
        (Join-Path $ProjectRoot "results\enhanced_validation_v5"),
    [string]$OutputRoot =
        (Join-Path $ProjectRoot "results\enhanced_validation_v5\state_hysteresis"),
    [switch]$Force
)

$ErrorActionPreference = "Stop"
$transcoder = Join-Path $ProjectRoot "build-msvc\Release\smart_transcoder.exe"
$models = Join-Path $ProjectRoot "third_party\models"
$videos = Join-Path $ProjectRoot "datasets\validation_videos"

$cases = @(
    [PSCustomObject]@{
        Name = "face_entry_720p"
        Input = (Join-Path $videos "face_entry_1280x720_12fps_12s.mp4")
        Detector = "centerface"
        Model = (Join-Path $models "centerface.onnx")
        DetectorSize = "640x480"
        Score = "0.35"
        Low = "1.5M"
        High = "3M"
        Gop = "12"
    },
    [PSCustomObject]@{
        Name = "ccpd_plate_720p"
        Input = (Join-Path $videos "ccpd_plate_sequence_1280x720_25fps_10s.mp4")
        Detector = "lpd_yunet"
        Model =
            (Join-Path $models "license_plate_detection_lpd_yunet_2023mar.onnx")
        DetectorSize = "320x240"
        Score = "0.35"
        Low = "1.5M"
        High = "3M"
        Gop = "25"
    })

$policies = @(
    [PSCustomObject]@{
        Name = "strict_1_1_1"; EnterHits = "1"; EnterWindow = "1"
        ExitMisses = "1"
    },
    [PSCustomObject]@{
        Name = "balanced_2_3_5"; EnterHits = "2"; EnterWindow = "3"
        ExitMisses = "5"
    },
    [PSCustomObject]@{
        Name = "stable_2_3_15"; EnterHits = "2"; EnterWindow = "3"
        ExitMisses = "15"
    })

function Test-CompleteOutput {
    param([string]$Video, [string]$Metrics)
    if (-not (Test-Path -LiteralPath $Video) -or
        -not (Test-Path -LiteralPath $Metrics) -or
        (Get-Item -LiteralPath $Video).Length -le 1024) {
        return $false
    }
    return @(Import-Csv -LiteralPath $Metrics).Count -gt 0
}

New-Item -ItemType Directory -Force -Path $OutputRoot | Out-Null
$rows = @()
foreach ($case in $cases) {
    $caseRoot = Join-Path $OutputRoot $case.Name
    New-Item -ItemType Directory -Force -Path $caseRoot | Out-Null
    foreach ($policy in $policies) {
        $video = Join-Path $caseRoot "$($policy.Name).mp4"
        $metrics = Join-Path $caseRoot "$($policy.Name)_metrics.csv"

        if ($policy.Name -eq "strict_1_1_1" -and -not $Force) {
            $existingVideo =
                Join-Path $ValidationRoot "$($case.Name)\hybrid.mp4"
            $existingMetrics =
                Join-Path $ValidationRoot "$($case.Name)\hybrid_metrics.csv"
            if ((Test-CompleteOutput $existingVideo $existingMetrics) -and
                -not (Test-CompleteOutput $video $metrics)) {
                Copy-Item -LiteralPath $existingVideo -Destination $video
                Copy-Item -LiteralPath $existingMetrics -Destination $metrics
            }
        }

        if ($Force -or -not (Test-CompleteOutput $video $metrics)) {
            & $transcoder `
                --stage hybrid `
                --input $case.Input `
                --output $video `
                --detector $case.Detector `
                --model $case.Model `
                --detector-size $case.DetectorSize `
                --score-threshold $case.Score `
                --low-bitrate $case.Low `
                --high-bitrate $case.High `
                --roi-qoffset -0.10 `
                --roi-padding 0.15 `
                --roi-alignment 16 `
                --enter-hits $policy.EnterHits `
                --enter-window $policy.EnterWindow `
                --exit-misses $policy.ExitMisses `
                --preset veryfast `
                --gop $case.Gop `
                --metrics $metrics
            if ($LASTEXITCODE -ne 0) {
                throw "Hysteresis run failed: $($case.Name)/$($policy.Name)"
            }
        }

        $frameRows = @(Import-Csv -LiteralPath $metrics)
        $detected = @($frameRows | Where-Object {
            [int]$_.detection_count -gt 0
        })
        $notDetected = @($frameRows | Where-Object {
            [int]$_.detection_count -eq 0
        })
        $high = @($frameRows | Where-Object bitrate_state -eq "high")
        $detectedHigh = @($detected | Where-Object bitrate_state -eq "high")
        $heldHigh = @($notDetected | Where-Object bitrate_state -eq "high")
        $switches = @($frameRows | Where-Object {
            [int]$_.state_changed -ne 0
        }).Count
        $lastPts = [double]$frameRows[-1].pts_seconds
        $frameDuration = if ($frameRows.Count -gt 1) {
            [double]$frameRows[1].pts_seconds -
                [double]$frameRows[0].pts_seconds
        } else {
            0.0
        }
        $duration = $lastPts + $frameDuration
        $rows += [PSCustomObject]@{
            case = $case.Name
            policy = $policy.Name
            frames = $frameRows.Count
            detected_frames = $detected.Count
            high_state_frames = $high.Count
            detected_high_frames = $detectedHigh.Count
            detected_to_high_recall = if ($detected.Count) {
                [Math]::Round($detectedHigh.Count / $detected.Count, 6)
            } else { $null }
            held_high_without_detection_frames = $heldHigh.Count
            no_detection_high_ratio = if ($notDetected.Count) {
                [Math]::Round($heldHigh.Count / $notDetected.Count, 6)
            } else { $null }
            state_switches = $switches
            switches_per_minute = if ($duration -gt 0) {
                [Math]::Round($switches * 60.0 / $duration, 3)
            } else { $null }
            bytes = (Get-Item -LiteralPath $video).Length
            average_bitrate_bps = if ($duration -gt 0) {
                [Math]::Round(
                    (Get-Item -LiteralPath $video).Length * 8.0 / $duration)
            } else { $null }
        }
    }
}

$summaryPath = Join-Path $OutputRoot "hysteresis_summary.csv"
$rows | Export-Csv -LiteralPath $summaryPath -NoTypeInformation -Encoding UTF8
$rows | Format-Table `
    case,policy,detected_to_high_recall,held_high_without_detection_frames,`
    state_switches,switches_per_minute,bytes -AutoSize
Write-Output "Hysteresis study complete: $summaryPath"
