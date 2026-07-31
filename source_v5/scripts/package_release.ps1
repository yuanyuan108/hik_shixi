param(
    [string]$ProjectRoot = (Split-Path -Parent $PSScriptRoot),
    [string]$BuildDir = (Join-Path $ProjectRoot "build-msvc"),
    [ValidateSet("Release")]
    [string]$Config = "Release",
    [string]$SevenZip = "7z",
    [string]$RuntimePackageName = "smart_transcoder_windows_x64",
    [string]$SourcePackageName = "smart_video_transcoder_source_sdk",
    [switch]$SkipSourceSdk
)

$ErrorActionPreference = "Stop"

$executable = Join-Path $BuildDir "$Config\smart_transcoder.exe"
if (-not (Test-Path -LiteralPath $executable)) {
    throw "Release executable not found. Run scripts\build_msvc.ps1 -Config Release first."
}

$distRoot = Join-Path $ProjectRoot "dist"
$stageDir = Join-Path $distRoot $RuntimePackageName
New-Item -ItemType Directory -Force -Path $distRoot | Out-Null

if (Test-Path -LiteralPath $stageDir) {
    throw "Package staging directory already exists: $stageDir. Rename or remove it explicitly first."
}

cmake --install $BuildDir --config $Config --prefix $stageDir
if ($LASTEXITCODE -ne 0) {
    throw "CMake install step failed"
}

$runScript = @'
@echo off
setlocal
smart_transcoder.exe --stage dynamic --input input.mp4 --output output.mp4 --detector centerface --model models\centerface.onnx --detector-size 640x480 --score-threshold 0.35 --low-bitrate 1.5M --high-bitrate 3M --metrics frame_metrics.csv
pause
'@
$runScript | Set-Content `
    -LiteralPath (Join-Path $stageDir "run_dynamic_example.cmd") `
    -Encoding ASCII

$roiRunScript = @'
@echo off
setlocal
smart_transcoder.exe --stage roi --input input.mp4 --output output_roi.mp4 --detector centerface --model models\centerface.onnx --detector-size 640x480 --score-threshold 0.35 --fixed-bitrate 1.5M --roi-qoffset -0.10 --roi-padding 0.15 --roi-alignment 16 --metrics roi_frame_metrics.csv
pause
'@
$roiRunScript | Set-Content `
    -LiteralPath (Join-Path $stageDir "run_roi_example.cmd") `
    -Encoding ASCII

$hybridRunScript = @'
@echo off
setlocal
smart_transcoder.exe --stage hybrid --input input.mp4 --output output_hybrid.mp4 --detector centerface --model models\centerface.onnx --detector-size 640x480 --score-threshold 0.35 --low-bitrate 1.5M --high-bitrate 3M --roi-qoffset -0.10 --roi-padding 0.15 --roi-alignment 16 --enter-hits 1 --enter-window 1 --exit-misses 1 --metrics hybrid_frame_metrics.csv
pause
'@
$hybridRunScript | Set-Content `
    -LiteralPath (Join-Path $stageDir "run_hybrid_example.cmd") `
    -Encoding ASCII

$hashes = Get-ChildItem -LiteralPath $stageDir -File -Recurse |
    Get-FileHash -Algorithm SHA256 |
    ForEach-Object {
        [PSCustomObject]@{
            RelativePath = $_.Path.Substring($stageDir.Length + 1)
            SHA256 = $_.Hash
        }
    }
$hashes | Export-Csv `
    -LiteralPath (Join-Path $stageDir "SHA256SUMS.csv") `
    -NoTypeInformation `
    -Encoding UTF8

$archive = Join-Path $distRoot "$RuntimePackageName.7z"
& $SevenZip a -t7z -mx=5 $archive "$stageDir\*" | Out-Null
if ($LASTEXITCODE -ne 0) {
    throw "7-Zip packaging failed"
}

$sourceArchive = Join-Path $distRoot "$SourcePackageName.7z"
if (-not $SkipSourceSdk) {
    $sourceItems = @(
        ".gitignore",
        "CMakeLists.txt",
        "README.md",
        "THIRD_PARTY.md",
        "cmake",
        "docs",
        "datasets\validation_videos\validation_video_manifest.csv",
        "datasets\validation_videos\SHA256SUMS.csv",
        "datasets\public_videos\openvino\LICENSE",
        "include",
        "scripts",
        "results",
        "src",
        "tests",
        "third_party\ffmpeg",
        "third_party\opencv",
        "third_party\models",
        "third_party\package_sha256.csv"
    )
    Push-Location $ProjectRoot
    try {
        & $SevenZip a -t7z -mx=5 $sourceArchive $sourceItems '-xr!*.mp4' | Out-Null
        if ($LASTEXITCODE -ne 0) {
            throw "Source + SDK packaging failed"
        }
    } finally {
        Pop-Location
    }
}

$maxTransferBytes = 190MB
$transferItems = @($archive)
if (-not $SkipSourceSdk) { $transferItems += $sourceArchive }
foreach ($item in $transferItems) {
    if ((Get-Item -LiteralPath $item).Length -gt $maxTransferBytes) {
        $volumeBase = "$item.transfer"
        & $SevenZip a -t7z -mx=0 -v190m $volumeBase $item | Out-Null
        if ($LASTEXITCODE -ne 0) {
            throw "Transfer-volume packaging failed: $item"
        }
    }
}

Write-Output "Runtime folder: $stageDir"
Write-Output "Portable runtime archive: $archive"
if (-not $SkipSourceSdk) {
    Write-Output "Source + offline SDK archive: $sourceArchive"
}
Write-Output "If an archive exceeds 190 MB, matching .transfer.001/.002 files are generated."
