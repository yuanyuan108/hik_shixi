param(
    [string]$ProjectRoot = (Split-Path -Parent $PSScriptRoot),
    [string]$OutputRoot = (Join-Path $ProjectRoot "results\enhanced_validation_v5"),
    [string[]]$Cases = @(
        "face_entry_720p",
        "classroom_multi_1080p",
        "classroom_lowlight_1080p",
        "ccpd_plate_720p",
        "classroom_4k_stress"),
    [switch]$Force
)

$ErrorActionPreference = "Stop"

$transcoder = Join-Path $ProjectRoot "build-msvc\Release\smart_transcoder.exe"
$qualityAnalyzer =
    Join-Path $ProjectRoot "build-msvc\Release\smart_quality_analyzer.exe"
$ffmpeg = Join-Path $ProjectRoot "third_party\ffmpeg\bin\ffmpeg.exe"
$ffprobe = Join-Path $ProjectRoot "third_party\ffmpeg\bin\ffprobe.exe"
$models = Join-Path $ProjectRoot "third_party\models"
$videos = Join-Path $ProjectRoot "datasets\validation_videos"

foreach ($required in @($transcoder, $qualityAnalyzer, $ffmpeg, $ffprobe)) {
    if (-not (Test-Path -LiteralPath $required)) {
        throw "Required executable is missing: $required"
    }
}

$caseCatalog = @{
    "face_entry_720p" = [PSCustomObject]@{
        Name = "face_entry_720p"
        Input = (Join-Path $videos "face_entry_1280x720_12fps_12s.mp4")
        Detector = "centerface"
        Model = (Join-Path $models "centerface.onnx")
        DetectorSize = "640x480"
        Score = "0.35"
        Low = "1.5M"
        High = "3M"
        Reference = "20M"
        Gop = "12"
        Nature = "public face video; spatial upscale from 768x432"
    }
    "classroom_multi_1080p" = [PSCustomObject]@{
        Name = "classroom_multi_1080p"
        Input = (Join-Path $videos "classroom_multi_1920x1080_30fps_8s.mp4")
        Detector = "centerface"
        Model = (Join-Path $models "centerface.onnx")
        DetectorSize = "640x480"
        Score = "0.35"
        Low = "4M"
        High = "8M"
        Reference = "30M"
        Gop = "30"
        Nature = "native 1080p public multi-face video"
    }
    "classroom_lowlight_1080p" = [PSCustomObject]@{
        Name = "classroom_lowlight_1080p"
        Input =
            (Join-Path $videos "classroom_lowlight_stress_1920x1080_30fps_8s.mp4")
        Detector = "centerface"
        Model = (Join-Path $models "centerface.onnx")
        DetectorSize = "640x480"
        Score = "0.35"
        Low = "4M"
        High = "8M"
        Reference = "30M"
        Gop = "30"
        Nature = "synthetic low-light/noise stress derived from public video"
    }
    "ccpd_plate_720p" = [PSCustomObject]@{
        Name = "ccpd_plate_720p"
        Input = (Join-Path $videos "ccpd_plate_sequence_1280x720_25fps_10s.mp4")
        Detector = "lpd_yunet"
        Model =
            (Join-Path $models "license_plate_detection_lpd_yunet_2023mar.onnx")
        DetectorSize = "320x240"
        Score = "0.35"
        Low = "1.5M"
        High = "3M"
        Reference = "20M"
        Gop = "25"
        Nature = "synthetic motion sequence from five labeled CCPD images"
    }
    "classroom_4k_stress" = [PSCustomObject]@{
        Name = "classroom_4k_stress"
        Input =
            (Join-Path $videos "classroom_upscale_stress_3840x2160_30fps_4s.mp4")
        Detector = "centerface"
        Model = (Join-Path $models "centerface.onnx")
        DetectorSize = "640x480"
        Score = "0.35"
        Low = "10M"
        High = "20M"
        Reference = "60M"
        Gop = "30"
        Nature = "4K spatial-upscale throughput stress; no new image detail"
    }
}

function Get-Percentile {
    param([double[]]$Values, [double]$Quantile)
    $valid = @($Values | Where-Object {
        -not [double]::IsNaN($_) -and -not [double]::IsInfinity($_)
    } | Sort-Object)
    if ($valid.Count -eq 0) { return $null }
    $position = $Quantile * ($valid.Count - 1)
    $lower = [Math]::Floor($position)
    $upper = [Math]::Ceiling($position)
    if ($lower -eq $upper) { return [double]$valid[$lower] }
    $fraction = $position - $lower
    return [double]$valid[$lower] * (1.0 - $fraction) +
        [double]$valid[$upper] * $fraction
}

function Invoke-TranscodeRun {
    param(
        [pscustomobject]$Case,
        [pscustomobject]$Run,
        [string]$CaseRoot)

    $video = Join-Path $CaseRoot "$($Run.Name).mp4"
    $metrics = Join-Path $CaseRoot "$($Run.Name)_metrics.csv"
    if (-not $Force -and
        (Test-Path -LiteralPath $video) -and
        (Test-Path -LiteralPath $metrics) -and
        (Get-Item -LiteralPath $video).Length -gt 1024) {
        $probeText = (& $ffprobe -v error -show_entries format=duration `
            -of "default=noprint_wrappers=1:nokey=1" $video 2>$null) -join ""
        $probeDuration = 0.0
        if ($LASTEXITCODE -eq 0 -and [double]::TryParse(
            $probeText,
            [Globalization.NumberStyles]::Float,
            [Globalization.CultureInfo]::InvariantCulture,
            [ref]$probeDuration)) {
            Write-Output "Reuse $($Case.Name)/$($Run.Name)"
            return
        }
        Write-Output "Discard incomplete output $($Case.Name)/$($Run.Name)"
    }

    $arguments = @(
        "--stage", $Run.Stage,
        "--input", $Case.Input,
        "--output", $video,
        "--detector", $Case.Detector,
        "--model", $Case.Model,
        "--detector-size", $Case.DetectorSize,
        "--score-threshold", $Case.Score,
        "--preset", "veryfast",
        "--gop", $Case.Gop,
        "--metrics", $metrics
    ) + $Run.Extra
    Write-Output "Run $($Case.Name)/$($Run.Name)"
    & $transcoder @arguments
    if ($LASTEXITCODE -ne 0) {
        throw "Transcode failed: $($Case.Name)/$($Run.Name)"
    }
}

function Invoke-Vmaf {
    param(
        [string]$Reference,
        [string]$Candidate,
        [string]$LogPath)

    $workingDirectory = Split-Path -Parent $LogPath
    $logName = Split-Path -Leaf $LogPath
    Push-Location $workingDirectory
    try {
        & $ffmpeg -hide_banner -loglevel error -y `
            -i $Candidate -i $Reference `
            -lavfi "[0:v][1:v]libvmaf=log_fmt=json:log_path=$logName`:n_threads=4" `
            -f null NUL
        if ($LASTEXITCODE -ne 0) {
            throw "VMAF failed: $Candidate"
        }
    } finally {
        Pop-Location
    }
    $vmaf = (Get-Content -LiteralPath $LogPath -Raw |
        ConvertFrom-Json).pooled_metrics.vmaf
    return [PSCustomObject]@{
        Mean = [double]$vmaf.mean
        Minimum = [double]$vmaf.min
        HarmonicMean = [double]$vmaf.harmonic_mean
    }
}

function New-ControlComparison {
    param([pscustomobject]$Case, [string]$CaseRoot)

    $referenceMetrics = Join-Path $CaseRoot "reference_metrics.csv"
    $detected = @(Import-Csv -LiteralPath $referenceMetrics |
        Where-Object boxes_xywh)
    if ($detected.Count -eq 0) {
        Write-Warning "No detections for visual comparison: $($Case.Name)"
        return
    }

    $comparison = Join-Path $CaseRoot "control_comparison_2x2.mp4"
    $inputs = @(
        (Join-Path $CaseRoot "fixed_low.mp4"),
        (Join-Path $CaseRoot "roi_low.mp4"),
        (Join-Path $CaseRoot "hybrid.mp4"),
        (Join-Path $CaseRoot "fixed_high.mp4"))
    $filter = @"
[0:v]scale=640:360:force_original_aspect_ratio=decrease,pad=640:360:(ow-iw)/2:(oh-ih)/2,drawtext=fontfile='C\:/Windows/Fonts/arial.ttf':text='Fixed low $($Case.Low)':x=18:y=18:fontsize=25:fontcolor=white:box=1:boxcolor=black@0.65[a];
[1:v]scale=640:360:force_original_aspect_ratio=decrease,pad=640:360:(ow-iw)/2:(oh-ih)/2,drawtext=fontfile='C\:/Windows/Fonts/arial.ttf':text='Fixed low + ROI-QP':x=18:y=18:fontsize=25:fontcolor=white:box=1:boxcolor=black@0.65[b];
[2:v]scale=640:360:force_original_aspect_ratio=decrease,pad=640:360:(ow-iw)/2:(oh-ih)/2,drawtext=fontfile='C\:/Windows/Fonts/arial.ttf':text='Dynamic + ROI-QP':x=18:y=18:fontsize=25:fontcolor=white:box=1:boxcolor=black@0.65[c];
[3:v]scale=640:360:force_original_aspect_ratio=decrease,pad=640:360:(ow-iw)/2:(oh-ih)/2,drawtext=fontfile='C\:/Windows/Fonts/arial.ttf':text='Fixed high $($Case.High)':x=18:y=18:fontsize=25:fontcolor=white:box=1:boxcolor=black@0.65[d];
[a][b][c][d]xstack=inputs=4:layout=0_0|640_0|0_360|640_360:shortest=1[out]
"@ -replace "`r?`n", ""
    & $ffmpeg -hide_banner -loglevel error -y `
        -i $inputs[0] -i $inputs[1] -i $inputs[2] -i $inputs[3] `
        -filter_complex $filter -map "[out]" -an `
        -c:v libx264 -preset veryfast -crf 18 -pix_fmt yuv420p $comparison
    if ($LASTEXITCODE -ne 0) {
        throw "Comparison video failed: $($Case.Name)"
    }

    $middle = $detected[[Math]::Floor($detected.Count / 2)]
    $box = (($middle.boxes_xywh -split '\|')[0] -split ':')
    $x = [int]$box[0]
    $y = [int]$box[1]
    $width = [int]$box[2]
    $height = [int]$box[3]
    $info = (& $ffprobe -v error -select_streams v:0 `
        -show_entries stream=width,height -of json $inputs[0] |
        ConvertFrom-Json).streams[0]
    $paddingX = [int][Math]::Round($width * 0.25)
    $paddingY = [int][Math]::Round($height * 0.25)
    $x = [Math]::Max(0, $x - $paddingX)
    $y = [Math]::Max(0, $y - $paddingY)
    $width = [Math]::Min([int]$info.width - $x, $width + 2 * $paddingX)
    $height = [Math]::Min([int]$info.height - $y, $height + 2 * $paddingY)
    $x -= $x % 2
    $y -= $y % 2
    $width -= $width % 2
    $height -= $height % 2
    $time = [double]$middle.pts_seconds
    $crop = "crop=$width`:$height`:$x`:$y"
    $still = Join-Path $CaseRoot "moving_roi_comparison.png"
    $stillFilter = @"
[0:v]$crop,scale=480:360:force_original_aspect_ratio=decrease,pad=480:360:(ow-iw)/2:(oh-ih)/2,drawtext=fontfile='C\:/Windows/Fonts/arial.ttf':text='Fixed low':x=14:y=14:fontsize=24:fontcolor=white:box=1:boxcolor=black@0.65[a];
[1:v]$crop,scale=480:360:force_original_aspect_ratio=decrease,pad=480:360:(ow-iw)/2:(oh-ih)/2,drawtext=fontfile='C\:/Windows/Fonts/arial.ttf':text='Low + ROI-QP':x=14:y=14:fontsize=24:fontcolor=white:box=1:boxcolor=black@0.65[b];
[2:v]$crop,scale=480:360:force_original_aspect_ratio=decrease,pad=480:360:(ow-iw)/2:(oh-ih)/2,drawtext=fontfile='C\:/Windows/Fonts/arial.ttf':text='Dynamic + ROI-QP':x=14:y=14:fontsize=24:fontcolor=white:box=1:boxcolor=black@0.65[c];
[3:v]$crop,scale=480:360:force_original_aspect_ratio=decrease,pad=480:360:(ow-iw)/2:(oh-ih)/2,drawtext=fontfile='C\:/Windows/Fonts/arial.ttf':text='Fixed high':x=14:y=14:fontsize=24:fontcolor=white:box=1:boxcolor=black@0.65[d];
[a][b][c][d]xstack=inputs=4:layout=0_0|480_0|0_360|480_360[out]
"@ -replace "`r?`n", ""
    & $ffmpeg -hide_banner -loglevel error -y `
        -ss $time -i $inputs[0] -ss $time -i $inputs[1] `
        -ss $time -i $inputs[2] -ss $time -i $inputs[3] `
        -filter_complex $stillFilter -map "[out]" -frames:v 1 $still
    if ($LASTEXITCODE -ne 0) {
        throw "ROI comparison still failed: $($Case.Name)"
    }
}

$selectedCases = foreach ($caseName in $Cases) {
    if (-not $caseCatalog.ContainsKey($caseName)) {
        throw "Unknown validation case: $caseName"
    }
    $caseCatalog[$caseName]
}

New-Item -ItemType Directory -Force -Path $OutputRoot | Out-Null
$allRows = @()

foreach ($case in $selectedCases) {
    if (-not (Test-Path -LiteralPath $case.Input)) {
        throw "Validation video is missing: $($case.Input)"
    }
    $caseRoot = Join-Path $OutputRoot $case.Name
    New-Item -ItemType Directory -Force -Path $caseRoot | Out-Null

    $runs = @(
        [PSCustomObject]@{
            Name = "reference"; Stage = "detect"
            Extra = @("--high-bitrate", $case.Reference)
        },
        [PSCustomObject]@{
            Name = "fixed_low"; Stage = "detect"
            Extra = @("--high-bitrate", $case.Low)
        },
        [PSCustomObject]@{
            Name = "roi_low"; Stage = "roi"
            Extra = @(
                "--fixed-bitrate", $case.Low,
                "--roi-qoffset", "-0.10",
                "--roi-padding", "0.15",
                "--roi-alignment", "16")
        },
        [PSCustomObject]@{
            Name = "fixed_high"; Stage = "detect"
            Extra = @("--high-bitrate", $case.High)
        },
        [PSCustomObject]@{
            Name = "dynamic"; Stage = "dynamic"
            Extra = @(
                "--low-bitrate", $case.Low,
                "--high-bitrate", $case.High,
                "--enter-hits", "1",
                "--enter-window", "1",
                "--exit-misses", "1")
        },
        [PSCustomObject]@{
            Name = "hybrid"; Stage = "hybrid"
            Extra = @(
                "--low-bitrate", $case.Low,
                "--high-bitrate", $case.High,
                "--roi-qoffset", "-0.10",
                "--roi-padding", "0.15",
                "--roi-alignment", "16",
                "--enter-hits", "1",
                "--enter-window", "1",
                "--exit-misses", "1")
        })

    foreach ($run in $runs) {
        Invoke-TranscodeRun -Case $case -Run $run -CaseRoot $caseRoot
        $video = Join-Path $caseRoot "$($run.Name).mp4"
        & (Join-Path $PSScriptRoot "analyze_bitrate.ps1") `
            -InputFile $video `
            -OutputCsv (Join-Path $caseRoot "$($run.Name)_bitrate_1s.csv") `
            -Ffprobe $ffprobe
    }

    $reference = Join-Path $caseRoot "reference.mp4"
    $candidatePaths = @($runs | Where-Object Name -ne "reference" |
        ForEach-Object { Join-Path $caseRoot "$($_.Name).mp4" })
    $standardQuality = Join-Path $caseRoot "standard_full_frame_quality.csv"
    & (Join-Path $PSScriptRoot "compare_video_quality.ps1") `
        -Reference $reference `
        -Candidates $candidatePaths `
        -OutputCsv $standardQuality `
        -Ffmpeg $ffmpeg `
        -Ffprobe $ffprobe
    $standardByName = @{}
    foreach ($row in Import-Csv -LiteralPath $standardQuality) {
        $standardByName[[IO.Path]::GetFileNameWithoutExtension($row.candidate)] =
            $row
    }

    foreach ($run in $runs | Where-Object Name -ne "reference") {
        $video = Join-Path $caseRoot "$($run.Name).mp4"
        $qualityCsv = Join-Path $caseRoot "$($run.Name)_moving_roi_quality.csv"
        $qualityArguments = @(
            "--reference", $reference,
            "--candidate", $video,
            "--metrics", (Join-Path $caseRoot "reference_metrics.csv"),
            "--output", $qualityCsv,
            "--roi-padding", "0.15",
            "--roi-alignment", "16")
        if ($run.Name -eq "hybrid") {
            $qualityArguments += @(
                "--per-frame",
                (Join-Path $caseRoot "hybrid_moving_roi_per_frame.csv"))
        }
        & $qualityAnalyzer @qualityArguments
        if ($LASTEXITCODE -ne 0) {
            throw "Moving ROI quality analysis failed: $($case.Name)/$($run.Name)"
        }
        $quality = Import-Csv -LiteralPath $qualityCsv | Select-Object -First 1
        $standard = $standardByName[$run.Name]
        $vmafLog = Join-Path $caseRoot "$($run.Name)_vmaf.json"
        $vmaf = Invoke-Vmaf `
            -Reference $reference -Candidate $video -LogPath $vmafLog

        $metricsPath = Join-Path $caseRoot "$($run.Name)_metrics.csv"
        $metrics = @(Import-Csv -LiteralPath $metricsPath)
        $inference = @($metrics | ForEach-Object { [double]$_.inference_ms })
        $pipeline = @($metrics | ForEach-Object {
            [double]$_.convert_ms +
            [double]$_.inference_ms +
            [double]$_.overlay_ms +
            [double]$_.encode_submit_ms
        })
        $detectedFrames = @($metrics | Where-Object {
            [int]$_.detection_count -gt 0
        }).Count
        $highFrames = @($metrics | Where-Object {
            $_.bitrate_state -eq "high"
        }).Count
        $stateMismatches = if ($run.Name -in @("dynamic", "hybrid")) {
            @($metrics | Where-Object {
                (([int]$_.detection_count -gt 0) -and
                    $_.bitrate_state -ne "high") -or
                (([int]$_.detection_count -eq 0) -and
                    $_.bitrate_state -eq "high")
            }).Count
        } else {
            $null
        }

        $allRows += [PSCustomObject]@{
            case = $case.Name
            nature = $case.Nature
            detector = $case.Detector
            detector_size = $case.DetectorSize
            scheme = $run.Name
            low_target = $case.Low
            high_target = $case.High
            gop_frames = $case.Gop
            frames = $quality.frames
            detected_frames = $detectedFrames
            high_state_frames = $highFrames
            state_mismatches = $stateMismatches
            bytes = $quality.bytes
            average_bitrate_bps = $quality.average_bitrate_bps
            full_psnr_ffmpeg_db = $standard.full_psnr_db
            full_ssim_ffmpeg = $standard.full_ssim
            vmaf_mean = [Math]::Round($vmaf.Mean, 6)
            vmaf_min = [Math]::Round($vmaf.Minimum, 6)
            moving_roi_psnr_y_db = $quality.roi_psnr_y_db
            moving_roi_psnr_frame_p05_db =
                $quality.roi_psnr_frame_p05_db
            background_psnr_y_db = $quality.background_psnr_y_db
            inference_avg_ms =
                [Math]::Round(($inference | Measure-Object -Average).Average, 3)
            inference_p95_ms =
                [Math]::Round((Get-Percentile $inference 0.95), 3)
            pipeline_avg_ms =
                [Math]::Round(($pipeline | Measure-Object -Average).Average, 3)
            pipeline_p95_ms =
                [Math]::Round((Get-Percentile $pipeline 0.95), 3)
        }
    }

    foreach ($scheme in @("dynamic", "hybrid")) {
        & (Join-Path $PSScriptRoot "analyze_rate_control.ps1") `
            -MetricsCsv (Join-Path $caseRoot "$($scheme)_metrics.csv") `
            -BitrateCsv (Join-Path $caseRoot "$($scheme)_bitrate_1s.csv") `
            -OutputCsv (Join-Path $caseRoot "$($scheme)_rate_control_windows.csv") `
            -ReportPath (Join-Path $caseRoot "$($scheme)_rate_control_report.md")
    }
    & (Join-Path $PSScriptRoot "analyze_timestamps.ps1") `
        -InputFile $case.Input `
        -OutputFile (Join-Path $caseRoot "hybrid.mp4") `
        -ReportPath (Join-Path $caseRoot "hybrid_timestamp_diagnosis.md") `
        -TimelineCsv (Join-Path $caseRoot "hybrid_timestamp_timeline.csv")

    if ($case.Name -in @("face_entry_720p", "ccpd_plate_720p")) {
        New-ControlComparison -Case $case -CaseRoot $caseRoot
    }

    $caseRows = @($allRows | Where-Object case -eq $case.Name)
    $caseRows | Export-Csv `
        -LiteralPath (Join-Path $caseRoot "case_summary.csv") `
        -NoTypeInformation -Encoding UTF8
}

$allRows | Export-Csv `
    -LiteralPath (Join-Path $OutputRoot "enhanced_validation_summary.csv") `
    -NoTypeInformation -Encoding UTF8

Write-Output "Enhanced validation complete: $OutputRoot"
