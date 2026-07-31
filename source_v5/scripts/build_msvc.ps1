param(
    [string]$ProjectRoot = (Split-Path -Parent $PSScriptRoot),
    [ValidateSet("Debug", "Release")]
    [string]$Config = "Release"
)

$ErrorActionPreference = "Stop"

$ffmpegHeader = Join-Path $ProjectRoot "third_party\ffmpeg\include\libavcodec\avcodec.h"
$opencvConfig = Join-Path $ProjectRoot "third_party\opencv\build\OpenCVConfig.cmake"

if (-not (Test-Path -LiteralPath $ffmpegHeader) -or
    -not (Test-Path -LiteralPath $opencvConfig)) {
    throw "Project-local dependencies are missing. Run scripts\bootstrap_dependencies.ps1 first."
}

$buildDir = Join-Path $ProjectRoot "build-msvc"

cmake `
    -S $ProjectRoot `
    -B $buildDir `
    -G "Visual Studio 16 2019" `
    -A x64 `
    -DSMARTCODER_BUILD_APP=ON `
    -DSMARTCODER_BUILD_TESTS=ON
if ($LASTEXITCODE -ne 0) {
    throw "CMake configuration failed"
}

cmake --build $buildDir --config $Config --parallel
if ($LASTEXITCODE -ne 0) {
    throw "Build failed"
}

ctest --test-dir $buildDir -C $Config --output-on-failure
if ($LASTEXITCODE -ne 0) {
    throw "Tests failed"
}

Write-Output "Build complete: $buildDir\$Config"

