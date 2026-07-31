param(
    [Parameter(Mandatory = $true)]
    [string]$InputFile,

    [string]$OutputCsv = "bitrate_1s.csv",

    [string]$Ffprobe = "ffprobe"
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path -LiteralPath $InputFile)) {
    throw "Input file does not exist: $InputFile"
}

$probeJson = & $Ffprobe `
    -v error `
    -select_streams v:0 `
    -show_entries packet=pts_time,size `
    -of json `
    -- $InputFile

if ($LASTEXITCODE -ne 0) {
    throw "ffprobe failed with exit code $LASTEXITCODE"
}

$probe = $probeJson | ConvertFrom-Json
$buckets = @{}

foreach ($packet in $probe.packets) {
    if ($null -eq $packet.pts_time -or $null -eq $packet.size) {
        continue
    }

    $second = [math]::Floor([double]$packet.pts_time)
    $size = [int64]$packet.size
    if (-not $buckets.ContainsKey($second)) {
        $buckets[$second] = [int64]0
    }
    $buckets[$second] += $size
}

$rows = foreach ($second in ($buckets.Keys | Sort-Object)) {
    [PSCustomObject]@{
        second = [int64]$second
        bytes = [int64]$buckets[$second]
        bitrate_bps = [int64]$buckets[$second] * 8
        bitrate_mbps = [math]::Round(
            ([double]$buckets[$second] * 8.0 / 1000000.0),
            4)
    }
}

$rows | Export-Csv -LiteralPath $OutputCsv -NoTypeInformation -Encoding UTF8
Write-Output "Wrote $($rows.Count) one-second windows to $OutputCsv"

