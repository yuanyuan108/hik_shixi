param(
    [string]$ProjectRoot = (Split-Path -Parent $PSScriptRoot),
    [string]$SevenZip = "7z"
)

$ErrorActionPreference = "Stop"

$thirdParty = Join-Path $ProjectRoot "third_party"
$downloads = Join-Path $thirdParty "_downloads"
$ffmpegTarget = Join-Path $thirdParty "ffmpeg"
$opencvTarget = Join-Path $thirdParty "opencv"
$modelsTarget = Join-Path $thirdParty "models"

New-Item -ItemType Directory -Force -Path $downloads, $modelsTarget | Out-Null

$ffmpegArchive = Join-Path $downloads "ffmpeg-8.1.2-full_build-shared.7z"
$opencvArchive = Join-Path $downloads "opencv-4.10.0-windows.exe"
$yunetFile = Join-Path $modelsTarget "face_detection_yunet_2021dec.onnx"
$yunetLicense = Join-Path $modelsTarget "YU_NET_LICENSE.txt"
$centerfaceFile = Join-Path $modelsTarget "centerface.onnx"
$centerfaceLicense = Join-Path $modelsTarget "CENTERFACE_LICENSE.txt"
$lpdYunetFile = Join-Path $modelsTarget "license_plate_detection_lpd_yunet_2023mar.onnx"
$lpdYunetLicense = Join-Path $modelsTarget "LPD_YUNET_LICENSE.txt"
$haarFile = Join-Path $modelsTarget "haarcascade_frontalface_default.xml"
$haarLicense = Join-Path $modelsTarget "HAAR_OPENCV_LICENSE.txt"

$ffmpegUrl =
    "https://www.gyan.dev/ffmpeg/builds/packages/ffmpeg-8.1.2-full_build-shared.7z"
$opencvUrl =
    "https://github.com/opencv/opencv/releases/download/4.10.0/opencv-4.10.0-windows.exe"
$yunetUrl =
    "https://media.githubusercontent.com/media/opencv/opencv_zoo/8a872fbf5ebb5e8fdc21f869f63b352c9b9f3c2b/models/face_detection_yunet/face_detection_yunet_2021dec.onnx"
$yunetLicenseUrl =
    "https://raw.githubusercontent.com/opencv/opencv_zoo/refs/heads/main/models/face_detection_yunet/LICENSE"
$centerfaceUrl =
    "https://raw.githubusercontent.com/Star-Clouds/CenterFace/master/models/onnx/centerface.onnx"
$centerfaceLicenseUrl =
    "https://raw.githubusercontent.com/Star-Clouds/CenterFace/master/LICENSE"
$opencvZooCommit = "47534e27c9851bb1128ccc0102f1145e27f23f98"
$opencvCommit = "e35ad60e4e1db55be854df5770f706af65803690"
$lpdYunetUrl =
    "https://media.githubusercontent.com/media/opencv/opencv_zoo/$opencvZooCommit/models/license_plate_detection_yunet/license_plate_detection_lpd_yunet_2023mar.onnx"
$lpdYunetLicenseUrl =
    "https://raw.githubusercontent.com/opencv/opencv_zoo/$opencvZooCommit/models/license_plate_detection_yunet/LICENSE"
$haarUrl =
    "https://raw.githubusercontent.com/opencv/opencv/$opencvCommit/data/haarcascades/haarcascade_frontalface_default.xml"
$haarLicenseUrl =
    "https://raw.githubusercontent.com/opencv/opencv/$opencvCommit/LICENSE"

function Get-PinnedFile {
    param(
        [Parameter(Mandatory = $true)]
        [string]$Url,
        [Parameter(Mandatory = $true)]
        [string]$Destination
    )

    Write-Output "Downloading: $Url"
    curl.exe `
        -L `
        --fail `
        --retry 20 `
        --retry-all-errors `
        --retry-delay 3 `
        -C - `
        -o $Destination `
        $Url
    if ($LASTEXITCODE -ne 0) {
        throw "Download failed: $Url"
    }
}

if (-not (Test-Path -LiteralPath (Join-Path $ffmpegTarget "include\libavcodec\avcodec.h"))) {
    Get-PinnedFile -Url $ffmpegUrl -Destination $ffmpegArchive
}
if (-not (Test-Path -LiteralPath (Join-Path $opencvTarget "build\OpenCVConfig.cmake"))) {
    Get-PinnedFile -Url $opencvUrl -Destination $opencvArchive
}
if (-not (Test-Path -LiteralPath $yunetFile)) {
    Get-PinnedFile -Url $yunetUrl -Destination $yunetFile
}
if (-not (Test-Path -LiteralPath $yunetLicense)) {
    Get-PinnedFile -Url $yunetLicenseUrl -Destination $yunetLicense
}
if (-not (Test-Path -LiteralPath $centerfaceFile)) {
    Get-PinnedFile -Url $centerfaceUrl -Destination $centerfaceFile
}
if (-not (Test-Path -LiteralPath $centerfaceLicense)) {
    Get-PinnedFile -Url $centerfaceLicenseUrl -Destination $centerfaceLicense
}
if (-not (Test-Path -LiteralPath $lpdYunetFile)) {
    Get-PinnedFile -Url $lpdYunetUrl -Destination $lpdYunetFile
}
if (-not (Test-Path -LiteralPath $lpdYunetLicense)) {
    Get-PinnedFile -Url $lpdYunetLicenseUrl -Destination $lpdYunetLicense
}
if (-not (Test-Path -LiteralPath $haarFile)) {
    Get-PinnedFile -Url $haarUrl -Destination $haarFile
}
if (-not (Test-Path -LiteralPath $haarLicense)) {
    Get-PinnedFile -Url $haarLicenseUrl -Destination $haarLicense
}

$lpdYunetExpected =
    "6d4978a7b6d25514d5e24811b82bfb511d166bdd8ca3b03aa63c1623d4d039c7"
$lpdYunetActual =
    (Get-FileHash -LiteralPath $lpdYunetFile -Algorithm SHA256).Hash.ToLowerInvariant()
if ($lpdYunetActual -ne $lpdYunetExpected) {
    throw "LPD-YuNet SHA256 mismatch. Expected $lpdYunetExpected, got $lpdYunetActual"
}

$ffmpegExpected =
    "cba748035c21ce1431d0823c7a3a711f38616f89f87a265dceddf9b7f6749d2d"
if (-not (Test-Path -LiteralPath $ffmpegTarget)) {
    $ffmpegActual =
        (Get-FileHash -LiteralPath $ffmpegArchive -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($ffmpegActual -ne $ffmpegExpected) {
        throw "FFmpeg SHA256 mismatch. Expected $ffmpegExpected, got $ffmpegActual"
    }
}

if (-not (Test-Path -LiteralPath $ffmpegTarget)) {
    $ffmpegExtract = Join-Path $downloads "ffmpeg_extract"
    New-Item -ItemType Directory -Force -Path $ffmpegExtract | Out-Null
    & $SevenZip x $ffmpegArchive "-o$ffmpegExtract" -y | Out-Null
    if ($LASTEXITCODE -ne 0) {
        throw "FFmpeg extraction failed"
    }

    $ffmpegRoot = Get-ChildItem -LiteralPath $ffmpegExtract -Directory |
        Where-Object {
            Test-Path -LiteralPath (Join-Path $_.FullName "include\libavcodec\avcodec.h")
        } |
        Select-Object -First 1
    if (-not $ffmpegRoot) {
        throw "Cannot locate extracted FFmpeg development root"
    }
    Move-Item -LiteralPath $ffmpegRoot.FullName -Destination $ffmpegTarget
}

if (-not (Test-Path -LiteralPath $opencvTarget)) {
    $opencvExtract = Join-Path $downloads "opencv_extract"
    New-Item -ItemType Directory -Force -Path $opencvExtract | Out-Null
    & $SevenZip x $opencvArchive "-o$opencvExtract" -y | Out-Null
    if ($LASTEXITCODE -ne 0) {
        throw "OpenCV extraction failed"
    }

    $opencvRoot = Join-Path $opencvExtract "opencv"
    if (-not (Test-Path -LiteralPath (Join-Path $opencvRoot "build\OpenCVConfig.cmake"))) {
        throw "Cannot locate extracted OpenCV development root"
    }
    Move-Item -LiteralPath $opencvRoot -Destination $opencvTarget
}

$hashRows = Get-ChildItem -LiteralPath $thirdParty -File -Recurse |
    Where-Object { $_.FullName -notlike "*\_downloads\*" } |
    Get-FileHash -Algorithm SHA256 |
    Select-Object Path, Hash
$hashRows | Export-Csv `
    -LiteralPath (Join-Path $thirdParty "package_sha256.csv") `
    -NoTypeInformation `
    -Encoding UTF8

Write-Output "Dependencies are ready under $thirdParty"
