param(
    [ValidateSet("Release", "Debug")]
    [string]$Config = "Release",
    [switch]$Clean,
    [switch]$Run
)

$ErrorActionPreference = "Stop"

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) {
    throw "Visual Studio Installer (vswhere.exe) not found."
}

$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsPath) {
    throw "Visual Studio C++ Build Tools not found."
}

$vcvars = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
$cmake  = Join-Path $vsPath "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
$ninja  = Join-Path $vsPath "Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"

if (-not (Test-Path $cmake)) {
    $cmdCmake = Get-Command cmake.exe -ErrorAction SilentlyContinue
    if ($cmdCmake) { $cmake = $cmdCmake.Source }
}
if (-not (Test-Path $ninja)) {
    $cmdNinja = Get-Command ninja.exe -ErrorAction SilentlyContinue
    if ($cmdNinja) { $ninja = $cmdNinja.Source }
}

if (-not (Test-Path $vcvars)) { throw "vcvars64.bat not found at $vcvars" }
if (-not (Test-Path $cmake))  { throw "cmake.exe not found at $cmake" }
if (-not (Test-Path $ninja))  { throw "ninja.exe not found at $ninja" }

$buildDir = Join-Path $PSScriptRoot "build\$Config"
if ($Clean -and (Test-Path $buildDir)) {
    Remove-Item -Recurse -Force $buildDir
}

$cmd = "set VSLANG=1033 && call `"$vcvars`" >nul && `"$cmake`" -S `"$PSScriptRoot`" -B `"$buildDir`" -G Ninja -DCMAKE_MAKE_PROGRAM=`"$ninja`" -DCMAKE_BUILD_TYPE=$Config && `"$cmake`" --build `"$buildDir`""

Write-Host "Building WinterOverlay ($Config)..." -ForegroundColor Cyan
& cmd.exe /c $cmd
if ($LASTEXITCODE -ne 0) {
    throw "Build failed with exit code $LASTEXITCODE"
}

$exe = Join-Path $buildDir "WinterOverlay.exe"
if (-not (Test-Path $exe)) {
    throw "Build completed without producing $exe"
}
Write-Host "Built: $exe" -ForegroundColor Green

if ($Run) {
    Start-Process $exe
}
