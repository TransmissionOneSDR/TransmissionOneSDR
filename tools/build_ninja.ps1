# Fast development build with Ninja (build-ninja\). The installer still comes from the Visual Studio build in build\.
# Usage (any PowerShell):  powershell -ExecutionPolicy Bypass -File tools\build_ninja.ps1 [-Target hl2_gui]
# Ninja needs the Visual C++ environment, so this loads vcvars64.bat first.
param([string]$Target = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$vw = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vw -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'Visual Studio C++ tools not found' }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
$build = "cmake --build --preset ninja"
if ($Target) { $build += " --target $Target" }
$cmd = "`"$vcvars`" >nul && cd /d `"$root`" && (if not exist build-ninja\build.ninja cmake --preset ninja) && $build"
cmd.exe /c $cmd
exit $LASTEXITCODE
