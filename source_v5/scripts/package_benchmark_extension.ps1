param(
    [string]$ProjectRoot = (Split-Path -Parent $PSScriptRoot),
    [string]$SevenZip = "7z",
    [string]$PackageName = "smart_video_transcoder_benchmark_extension"
)

$ErrorActionPreference = "Stop"
$distRoot = Join-Path $ProjectRoot "dist"
New-Item -ItemType Directory -Force -Path $distRoot | Out-Null
$archive = Join-Path $distRoot "$PackageName.7z"
if (Test-Path -LiteralPath $archive) {
    throw "Archive already exists: $archive. Rename or remove it explicitly first."
}

$items = @(
    ".gitignore",
    "CMakeLists.txt",
    "README.md",
    "THIRD_PARTY.md",
    "cmake",
    "docs",
    "include",
    "scripts",
    "src",
    "tests",
    "results",
    "third_party\models"
)
Push-Location $ProjectRoot
try {
    & $SevenZip a -t7z -mx=7 $archive $items '-xr!*.mp4' | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "7-Zip packaging failed" }
} finally {
    Pop-Location
}

$hash = Get-FileHash -LiteralPath $archive -Algorithm SHA256
Write-Output "Benchmark extension: $archive"
Write-Output "SHA256: $($hash.Hash)"
