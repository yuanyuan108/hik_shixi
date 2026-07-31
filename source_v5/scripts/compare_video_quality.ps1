param(
    [Parameter(Mandatory=$true)]
    [string]$Reference,
    [Parameter(Mandatory=$true)]
    [string[]]$Candidates,
    [string]$Roi = "",
    [double]$RoiStartSeconds = 0.0,
    [double]$RoiEndSeconds = 0.0,
    [string]$OutputCsv = "video_quality_summary.csv",
    [string]$Ffmpeg = (Join-Path (Split-Path -Parent $PSScriptRoot) "third_party\ffmpeg\bin\ffmpeg.exe"),
    [string]$Ffprobe = (Join-Path (Split-Path -Parent $PSScriptRoot) "third_party\ffmpeg\bin\ffprobe.exe")
)

$ErrorActionPreference = "Stop"
if (-not (Test-Path -LiteralPath $Ffmpeg)) {
    $portableFfmpeg = Join-Path (Split-Path -Parent $PSScriptRoot) "ffmpeg.exe"
    if (Test-Path -LiteralPath $portableFfmpeg) { $Ffmpeg = $portableFfmpeg }
}
if (-not (Test-Path -LiteralPath $Ffprobe)) {
    $portableProbe = Join-Path (Split-Path -Parent $PSScriptRoot) "ffprobe.exe"
    if (Test-Path -LiteralPath $portableProbe) { $Ffprobe = $portableProbe }
}

function Invoke-QualityMetric {
    param(
        [string]$Candidate,
        [ValidateSet("psnr", "ssim")][string]$Metric,
        [string]$Crop,
        [double]$StartSeconds = 0.0,
        [double]$EndSeconds = 0.0)

    if ($Crop) {
        $parts = $Crop -split ':'
        if ($parts.Count -ne 4) { throw "ROI must be x:y:width:height" }
        if ($EndSeconds -gt $StartSeconds) {
            $filter = "[0:v]trim=start=$StartSeconds`:end=$EndSeconds,setpts=PTS-STARTPTS,crop=$($parts[2]):$($parts[3]):$($parts[0]):$($parts[1])[r];[1:v]trim=start=$StartSeconds`:end=$EndSeconds,setpts=PTS-STARTPTS,crop=$($parts[2]):$($parts[3]):$($parts[0]):$($parts[1])[c];[r][c]$Metric"
        } else {
            $filter = "[0:v]crop=$($parts[2]):$($parts[3]):$($parts[0]):$($parts[1])[r];[1:v]crop=$($parts[2]):$($parts[3]):$($parts[0]):$($parts[1])[c];[r][c]$Metric"
        }
    } else {
        $filter = "[0:v][1:v]$Metric"
    }
    $previousPreference = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        $text = (& $Ffmpeg -hide_banner -v info -i $Reference -i $Candidate -lavfi $filter -f null - 2>&1) -join "`n"
    } finally {
        $ErrorActionPreference = $previousPreference
    }
    if ($LASTEXITCODE -ne 0) { throw "ffmpeg $Metric comparison failed: $Candidate" }
    if ($Metric -eq "psnr" -and $text -match 'average:([0-9.]+|inf)') {
        if ($Matches[1] -eq 'inf') {
            return [double]::PositiveInfinity
        }
        return [double]$Matches[1]
    }
    if ($Metric -eq "ssim" -and $text -match 'All:([0-9.]+)') {
        return [double]$Matches[1]
    }
    throw "Cannot parse $Metric result: $Candidate"
}

function Get-VideoInfo {
    param([string]$Path)
    $json = (& $Ffprobe -v error -select_streams v:0 -show_entries stream=duration,bit_rate -of json $Path) -join "`n"
    if ($LASTEXITCODE -ne 0) { throw "ffprobe failed: $Path" }
    $stream = ($json | ConvertFrom-Json).streams[0]
    return [PSCustomObject]@{
        Duration = [double]$stream.duration
        Bitrate = [int64]$stream.bit_rate
    }
}

$rows = foreach ($candidate in $Candidates) {
    $info = Get-VideoInfo -Path $candidate
    [PSCustomObject]@{
        candidate = (Resolve-Path -LiteralPath $candidate).Path
        bytes = (Get-Item -LiteralPath $candidate).Length
        duration_seconds = [Math]::Round($info.Duration, 6)
        average_video_bitrate_bps = $info.Bitrate
        full_psnr_db = [Math]::Round((Invoke-QualityMetric -Candidate $candidate -Metric psnr -Crop ""), 4)
        full_ssim = [Math]::Round((Invoke-QualityMetric -Candidate $candidate -Metric ssim -Crop ""), 6)
        roi = $Roi
        roi_start_seconds = $RoiStartSeconds
        roi_end_seconds = $RoiEndSeconds
        roi_psnr_db = $(if ($Roi) { [Math]::Round((Invoke-QualityMetric -Candidate $candidate -Metric psnr -Crop $Roi -StartSeconds $RoiStartSeconds -EndSeconds $RoiEndSeconds), 4) } else { $null })
        roi_ssim = $(if ($Roi) { [Math]::Round((Invoke-QualityMetric -Candidate $candidate -Metric ssim -Crop $Roi -StartSeconds $RoiStartSeconds -EndSeconds $RoiEndSeconds), 6) } else { $null })
    }
}
$rows | Export-Csv -LiteralPath $OutputCsv -NoTypeInformation -Encoding UTF8
$rows | Format-Table candidate,bytes,average_video_bitrate_bps,full_psnr_db,full_ssim,roi_psnr_db,roi_ssim -AutoSize
Write-Output "Quality summary: $OutputCsv"
