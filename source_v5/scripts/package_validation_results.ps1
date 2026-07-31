param(
    [string]$ProjectRoot = (Split-Path -Parent $PSScriptRoot),
    [string]$SevenZip = "7z",
    [string]$PackageName = "smart_video_transcoder_validation_results_v5"
)

$ErrorActionPreference = "Stop"
$distRoot = Join-Path $ProjectRoot "dist"
$sourceRoot = Join-Path $ProjectRoot "results\enhanced_validation_v5"
$stageRoot = Join-Path $distRoot $PackageName
$archive = Join-Path $distRoot "$PackageName.7z"
$enhancedSummary =
    Join-Path $sourceRoot "enhanced_validation_summary.csv"

if (-not (Test-Path -LiteralPath $enhancedSummary)) {
    throw "Enhanced validation results are missing. Run the validation first."
}
if ((Test-Path -LiteralPath $stageRoot) -or
    (Test-Path -LiteralPath $archive)) {
    throw "Validation package output already exists: $PackageName"
}

New-Item -ItemType Directory -Force -Path $stageRoot | Out-Null
New-Item -ItemType Directory -Force `
    -Path (Join-Path $stageRoot "docs") | Out-Null
New-Item -ItemType Directory -Force `
    -Path (Join-Path $stageRoot "results") | Out-Null
New-Item -ItemType Directory -Force `
    -Path (Join-Path $stageRoot "dataset_manifest") | Out-Null

Copy-Item -LiteralPath `
    (Join-Path $ProjectRoot "docs\enhanced_validation_report_2026-07-31.md") `
    -Destination (Join-Path $stageRoot "docs")
Copy-Item -LiteralPath `
    (Join-Path $ProjectRoot "docs\public_dataset_guide.md") `
    -Destination (Join-Path $stageRoot "docs")
$validationManifest = Join-Path $ProjectRoot `
    "datasets\validation_videos\validation_video_manifest.csv"
$detectionSummary = Join-Path $ProjectRoot `
    "results\detection_matrix\detection_matrix_summary.csv"
Copy-Item -LiteralPath $validationManifest `
    -Destination (Join-Path $stageRoot "dataset_manifest")
Copy-Item -LiteralPath `
    (Join-Path $ProjectRoot "datasets\validation_videos\SHA256SUMS.csv") `
    -Destination (Join-Path $stageRoot "dataset_manifest")
Copy-Item -LiteralPath $detectionSummary `
    -Destination (Join-Path $stageRoot "results")

$topLevelFiles = @(
    "enhanced_validation_summary.csv",
    "state_hysteresis\hysteresis_summary.csv")
foreach ($relativePath in $topLevelFiles) {
    $source = Join-Path $sourceRoot $relativePath
    $destination = Join-Path (Join-Path $stageRoot "results") $relativePath
    New-Item -ItemType Directory -Force `
        -Path (Split-Path -Parent $destination) | Out-Null
    Copy-Item -LiteralPath $source -Destination $destination
}

$caseNames = @(
    "face_entry_720p",
    "classroom_multi_1080p",
    "classroom_lowlight_1080p",
    "ccpd_plate_720p",
    "classroom_4k_stress")
$patterns = @(
    "case_summary.csv",
    "standard_full_frame_quality.csv",
    "*_moving_roi_quality.csv",
    "hybrid_moving_roi_per_frame.csv",
    "hybrid_rate_control_report.md",
    "hybrid_rate_control_windows.csv",
    "hybrid_timestamp_diagnosis.md",
    "hybrid_timestamp_timeline.csv",
    "control_comparison_2x2.mp4",
    "moving_roi_comparison.png")

foreach ($caseName in $caseNames) {
    $caseSource = Join-Path $sourceRoot $caseName
    $caseDestination =
        Join-Path (Join-Path $stageRoot "results") $caseName
    New-Item -ItemType Directory -Force -Path $caseDestination | Out-Null
    foreach ($pattern in $patterns) {
        Get-ChildItem -LiteralPath $caseSource -Filter $pattern -File |
            Copy-Item -Destination $caseDestination
    }
}

$hashes = Get-ChildItem -LiteralPath $stageRoot -File -Recurse |
    Get-FileHash -Algorithm SHA256 |
    ForEach-Object {
        [PSCustomObject]@{
            RelativePath = $_.Path.Substring($stageRoot.Length + 1)
            SHA256 = $_.Hash
        }
    }
$hashes | Export-Csv `
    -LiteralPath (Join-Path $stageRoot "SHA256SUMS.csv") `
    -NoTypeInformation -Encoding UTF8

& $SevenZip a -t7z -mx=7 $archive "$stageRoot\*" | Out-Null
if ($LASTEXITCODE -ne 0) {
    throw "7-Zip validation results packaging failed"
}

$hash = Get-FileHash -LiteralPath $archive -Algorithm SHA256
Write-Output "Validation results package: $archive"
Write-Output "SHA256: $($hash.Hash)"
