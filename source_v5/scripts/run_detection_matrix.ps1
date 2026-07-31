param(
    [string]$ProjectRoot = (Split-Path -Parent $PSScriptRoot),
    [string]$DatasetRoot = (Join-Path $ProjectRoot "datasets\public_mini"),
    [string]$OutputRoot = (Join-Path $ProjectRoot "results\detection_matrix")
)

$ErrorActionPreference = "Stop"

$benchmark = Join-Path $ProjectRoot "build-msvc\Release\smart_detector_benchmark.exe"
if (-not (Test-Path -LiteralPath $benchmark)) {
    throw "Benchmark executable not found. Run scripts\build_msvc.ps1 first."
}

$models = Join-Path $ProjectRoot "third_party\models"
$faceRoot = Join-Path $DatasetRoot "widerface"
$plateRoot = Join-Path $DatasetRoot "ccpd"
$resolutions = @("704x576", "1280x720", "1920x1080")
$runs = @(
    [PSCustomObject]@{ Task="face"; Name="haar"; Model="haarcascade_frontalface_default.xml"; Size="640x480"; Score="0.35"; Iou="0.5" },
    [PSCustomObject]@{ Task="face"; Name="yunet"; Model="face_detection_yunet_2021dec.onnx"; Size="320x320"; Score="0.6"; Iou="0.5" },
    [PSCustomObject]@{ Task="face"; Name="centerface"; Model="centerface.onnx"; Size="640x480"; Score="0.35"; Iou="0.5" },
    [PSCustomObject]@{ Task="plate"; Name="traditional_plate"; Model=""; Size="640x480"; Score="0.35"; Iou="0.5" },
    [PSCustomObject]@{ Task="plate"; Name="lpd_yunet"; Model="license_plate_detection_lpd_yunet_2023mar.onnx"; Size="320x240"; Score="0.5"; Iou="0.7" }
)

New-Item -ItemType Directory -Force -Path $OutputRoot | Out-Null
foreach ($run in $runs) {
    $taskRoot = if ($run.Task -eq "face") { $faceRoot } else { $plateRoot }
    foreach ($resolution in $resolutions) {
        $prefix = Join-Path $OutputRoot "$($run.Task)_$($run.Name)_$resolution"
        $arguments = @(
            "--manifest", (Join-Path $taskRoot "manifest.csv"),
            "--dataset-root", $taskRoot,
            "--detector", $run.Name,
            "--detector-size", $run.Size,
            "--evaluation-size", $resolution,
            "--score-threshold", $run.Score,
            "--iou-threshold", $run.Iou,
            "--output-prefix", $prefix
        )
        if ($run.Model) {
            $arguments += @("--model", (Join-Path $models $run.Model))
        }
        & $benchmark @arguments
        if ($LASTEXITCODE -ne 0) {
            throw "Detection benchmark failed: $($run.Name), $resolution"
        }
    }
}

$summary = foreach ($file in Get-ChildItem -LiteralPath $OutputRoot -Filter "*.summary.csv") {
    Import-Csv -LiteralPath $file.FullName | Where-Object scene -eq "ALL"
}
$summary | Export-Csv `
    -LiteralPath (Join-Path $OutputRoot "detection_matrix_summary.csv") `
    -NoTypeInformation -Encoding UTF8
Write-Output "Detection matrix: $(Join-Path $OutputRoot 'detection_matrix_summary.csv')"
