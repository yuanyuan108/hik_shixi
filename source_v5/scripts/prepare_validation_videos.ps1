param(
    [string]$ProjectRoot = (Split-Path -Parent $PSScriptRoot),
    [string]$Ffmpeg = "",
    [string]$OutputRoot = ""
)

$ErrorActionPreference = "Stop"
if (-not $Ffmpeg) {
    $Ffmpeg = Join-Path $ProjectRoot "third_party\ffmpeg\bin\ffmpeg.exe"
}
if (-not $OutputRoot) {
    $OutputRoot = Join-Path $ProjectRoot "datasets\validation_videos"
}
if (-not (Test-Path -LiteralPath $Ffmpeg)) {
    throw "ffmpeg not found: $Ffmpeg"
}

$downloadRoot = Join-Path $ProjectRoot "datasets\public_videos\openvino"
New-Item -ItemType Directory -Force -Path $downloadRoot, $OutputRoot |
    Out-Null
$baseUrl = "https://storage.openvinotoolkit.org/data/test_data/videos"
$downloads = @(
    "LICENSE",
    "face-demographics-walking.mp4",
    "classroom.mp4"
)
foreach ($name in $downloads) {
    $target = Join-Path $downloadRoot $name
    if (-not (Test-Path -LiteralPath $target)) {
        & curl.exe -L --fail --retry 3 `
            --output $target "$baseUrl/$name"
        if ($LASTEXITCODE -ne 0) {
            throw "Download failed: $name"
        }
    }
}

function Invoke-FfmpegIfMissing {
    param(
        [Parameter(Mandatory=$true)]
        [string]$Output,
        [Parameter(Mandatory=$true)]
        [string[]]$Arguments
    )
    if (Test-Path -LiteralPath $Output) {
        return
    }
    & $Ffmpeg -hide_banner -loglevel warning -y @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "ffmpeg failed while creating $Output"
    }
}

$face720 = Join-Path $OutputRoot "face_entry_1280x720_12fps_12s.mp4"
Invoke-FfmpegIfMissing -Output $face720 -Arguments @(
    "-ss", "0", "-t", "12",
    "-i", (Join-Path $downloadRoot "face-demographics-walking.mp4"),
    "-an",
    "-vf", "scale=1280:720:flags=lanczos,setsar=1",
    "-c:v", "libx264", "-preset", "medium", "-crf", "12",
    "-g", "12", "-pix_fmt", "yuv420p",
    $face720
)

$classroom1080 = Join-Path $OutputRoot "classroom_multi_1920x1080_30fps_8s.mp4"
Invoke-FfmpegIfMissing -Output $classroom1080 -Arguments @(
    "-ss", "0", "-t", "8",
    "-i", (Join-Path $downloadRoot "classroom.mp4"),
    "-an",
    "-c:v", "libx264", "-preset", "medium", "-crf", "12",
    "-g", "30", "-pix_fmt", "yuv420p",
    $classroom1080
)

$night1080 = Join-Path $OutputRoot "classroom_lowlight_stress_1920x1080_30fps_8s.mp4"
Invoke-FfmpegIfMissing -Output $night1080 -Arguments @(
    "-ss", "0", "-t", "8",
    "-i", (Join-Path $downloadRoot "classroom.mp4"),
    "-an",
    "-vf", "eq=brightness=-0.28:contrast=1.12:gamma=0.72,noise=alls=7:allf=t+u",
    "-c:v", "libx264", "-preset", "medium", "-crf", "12",
    "-g", "30", "-pix_fmt", "yuv420p",
    $night1080
)

$stress4k = Join-Path $OutputRoot "classroom_upscale_stress_3840x2160_30fps_4s.mp4"
Invoke-FfmpegIfMissing -Output $stress4k -Arguments @(
    "-ss", "0", "-t", "4",
    "-i", (Join-Path $downloadRoot "classroom.mp4"),
    "-an",
    "-vf", "scale=3840:2160:flags=lanczos,setsar=1",
    "-c:v", "libx264", "-preset", "fast", "-crf", "12",
    "-g", "30", "-pix_fmt", "yuv420p",
    $stress4k
)

$plate720 = Join-Path $OutputRoot "ccpd_plate_sequence_1280x720_25fps_10s.mp4"
$plateImages = @("00000.jpg", "00002.jpg", "00003.jpg", "00004.jpg", "00011.jpg") |
    ForEach-Object {
        Join-Path $ProjectRoot "datasets\public_mini\ccpd\images\$_"
    }
foreach ($image in $plateImages) {
    if (-not (Test-Path -LiteralPath $image)) {
        throw "CCPD mini image missing: $image"
    }
}
if (-not (Test-Path -LiteralPath $plate720)) {
    $plateArguments = @()
    foreach ($image in $plateImages) {
        $plateArguments += @("-i", $image)
    }
    $plateFilters = for ($index = 0; $index -lt $plateImages.Count; ++$index) {
        "[$($index):v]scale=1280:720:force_original_aspect_ratio=decrease," +
        "pad=1280:720:(ow-iw)/2:(oh-ih)/2:color=black,setsar=1," +
        "zoompan=z='1+0.06*sin(on/16)':" +
        "x='iw/2-(iw/zoom/2)':y='ih/2-(ih/zoom/2)':" +
        "d=50:s=1280x720:fps=25,trim=duration=2," +
        "setpts=PTS-STARTPTS[v$index]"
    }
    $concatInputs = (0..($plateImages.Count - 1) |
        ForEach-Object { "[v$_]" }) -join ""
    $filterComplex =
        ($plateFilters -join ";") + ";" +
        $concatInputs +
        "concat=n=$($plateImages.Count):v=1:a=0,format=yuv420p[outv]"
    & $Ffmpeg -hide_banner -loglevel warning -y `
        @plateArguments `
        -filter_complex $filterComplex `
        -map "[outv]" `
        -c:v libx264 -preset medium -crf 12 -g 25 -pix_fmt yuv420p `
        $plate720
    if ($LASTEXITCODE -ne 0) {
        throw "ffmpeg failed while creating $plate720"
    }
}

$manifestRows = @(
    [PSCustomObject]@{
        Case = "face_entry_720p"
        File = (Split-Path -Leaf $face720)
        Nature = "public video, spatially upscaled from 768x432"
        Source = "$baseUrl/face-demographics-walking.mp4"
        License = "CC BY 4.0; see public_videos/openvino/LICENSE"
        Purpose = "face enters, approaches and leaves; bitrate state transitions"
    },
    [PSCustomObject]@{
        Case = "classroom_multi_1080p"
        File = (Split-Path -Leaf $classroom1080)
        Nature = "native 1920x1080 public video excerpt"
        Source = "$baseUrl/classroom.mp4"
        License = "CC BY 4.0; see public_videos/openvino/LICENSE"
        Purpose = "multiple faces, different target sizes, 30 fps"
    },
    [PSCustomObject]@{
        Case = "classroom_lowlight_stress"
        File = (Split-Path -Leaf $night1080)
        Nature = "synthetic low-light/noise stress derived from public video"
        Source = "$baseUrl/classroom.mp4"
        License = "CC BY 4.0; see public_videos/openvino/LICENSE"
        Purpose = "low-light detector and compression robustness; not real night data"
    },
    [PSCustomObject]@{
        Case = "ccpd_plate_sequence"
        File = (Split-Path -Leaf $plate720)
        Nature = "synthetic motion/slideshow derived from five labeled CCPD images"
        Source = "CCPD mirror mini subset; see public_dataset_guide.md"
        License = "CCPD non-commercial research terms; verify before product use"
        Purpose = "Chinese license plate localization and ROI detail"
    },
    [PSCustomObject]@{
        Case = "classroom_4k_stress"
        File = (Split-Path -Leaf $stress4k)
        Nature = "3840x2160 spatial upscale stress; no new image detail"
        Source = "$baseUrl/classroom.mp4"
        License = "CC BY 4.0; see public_videos/openvino/LICENSE"
        Purpose = "4K pipeline throughput and resolution-aware bitrate stress only"
    }
)
$manifestRows | Export-Csv `
    -LiteralPath (Join-Path $OutputRoot "validation_video_manifest.csv") `
    -NoTypeInformation `
    -Encoding UTF8

Get-ChildItem -LiteralPath $OutputRoot -File |
    Where-Object Name -ne "SHA256SUMS.csv" |
    Get-FileHash -Algorithm SHA256 |
    ForEach-Object {
        [PSCustomObject]@{
            File = Split-Path -Leaf $_.Path
            SHA256 = $_.Hash
        }
    } |
    Export-Csv `
        -LiteralPath (Join-Path $OutputRoot "SHA256SUMS.csv") `
        -NoTypeInformation `
        -Encoding UTF8

Write-Output "Validation videos prepared: $OutputRoot"
