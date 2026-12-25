<#
Builds the NSIS installer and only keeps one that reads back the same every time.

On a PC with a memory fault the same installer file can read differently from one read to the next (NSIS then calls it "damaged").
Each try: cpack, move the exe to a work folder on C:, read it 10 times (one distinct result, CRC true), copy it next to the
destination and read it 30 times, then move it over the installer in the destination folder. Stops at the first pass.

  powershell -File tools\package_installer\package_installer.ps1 [-Tries 3] [-DestinationDir <folder>] [-NoCpack]
Defaults: 3 tries, the Desktop. Run from anywhere; the build folder is <repo>\build and must be built already (Release).
-NoCpack reuses the exe cpack already left in the repo folder (for a try that was started by hand).
#>
param(
    [int]$Tries = 3,
    [string]$DestinationDir = [Environment]::GetFolderPath('Desktop'),
    [switch]$NoCpack
)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$crc = Join-Path $PSScriptRoot 'nsis_crc.py'
$work = Join-Path $env:LOCALAPPDATA 'T1-package-work'
$config = Join-Path $repo 'build\CPackConfig.cmake'
if ((Get-Content $config -Raw) -notmatch 'set\(CPACK_PACKAGE_FILE_NAME "([^"]+)"\)') { throw "no installer name in $config" }
$name = "$($Matches[1]).exe"
$cpack = (Get-ChildItem "$env:ProgramFiles\Microsoft Visual Studio\*\*\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cpack.exe" -ErrorAction SilentlyContinue | Select-Object -First 1).FullName
if (-not $cpack) { $cpack = (Get-Command cpack -ErrorAction SilentlyContinue).Source }
if (-not $cpack) { throw 'cpack.exe not found' }
$env:PATH = "$env:ProgramFiles (x86)\NSIS;" + $env:PATH
New-Item -ItemType Directory -Force $work, $DestinationDir | Out-Null

function Test-Reads([string]$file, [int]$count) {
    $line = & py -I $crc $file $count
    Write-Host "  $($line.Substring(0, [Math]::Min(150, $line.Length)))"
    return ($line -match "^$count reads, 1 distinct" -and $line -match 'True')
}

$passes = 0
for ($try = 1; $try -le $Tries; $try++) {
    Write-Host "Try $try of ${Tries}: packaging"
    $made = Join-Path $repo $name
    if (-not $NoCpack -or $try -gt 1) {
        Remove-Item $made -ErrorAction SilentlyContinue
        Push-Location $repo
        try { & $cpack --config build/CPackConfig.cmake -C Release -G NSIS | Out-Null } finally { Pop-Location }
    }
    if (-not (Test-Path $made)) { throw "cpack did not leave $made" }
    $first = Join-Path $work 'try.exe'
    Move-Item $made $first -Force
    if (-not (Test-Reads $first 10)) { Write-Host '  failed the 10-read check'; Remove-Item $first -Force; continue }
    $second = Join-Path $DestinationDir 'T1-new-installer-check.exe'
    Copy-Item $first $second -Force
    if (-not (Test-Reads $second 30)) { Write-Host '  failed the 30-read check on the copy'; Remove-Item $first, $second -Force; continue }
    Move-Item $second (Join-Path $DestinationDir $name) -Force
    Remove-Item $first -Force
    $hash = (Get-FileHash (Join-Path $DestinationDir $name) -Algorithm SHA256).Hash.Substring(0, 8).ToLower()
    Write-Host "PASSED on try $try. Installer: $(Join-Path $DestinationDir $name) (sha256 starts $hash)"
    $passes = 1
    break
}
Remove-Item $work -Recurse -Force -ErrorAction SilentlyContinue
if (-not $passes) { Write-Host "No try read back clean in $Tries tries; the installer in $DestinationDir was NOT replaced."; exit 1 }
