# Shared helpers for the Aim Trainer ++ tools. Dot-source it: . "$PSScriptRoot\common.ps1"
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot -Parent
$BakkesDir = Join-Path $env:APPDATA 'bakkesmod\bakkesmod'
$BuiltDll = Join-Path $Root 'plugins\aimtrainerpp.dll'
$InstalledDll = Join-Path $BakkesDir 'plugins\aimtrainerpp.dll'

function Get-ShortHash([string]$Path) {
    if (-not (Test-Path -LiteralPath $Path)) { return '(missing)' }
    (Get-FileHash -Algorithm SHA256 -LiteralPath $Path).Hash.Substring(0, 8)
}

function Get-VsPath {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vswhere)) { throw 'vswhere.exe not found. Is Visual Studio installed?' }
    $path = & $vswhere -latest -prerelease -products * -requires Microsoft.Component.MSBuild -property installationPath | Select-Object -First 1
    if (-not $path) { throw 'No Visual Studio with MSBuild found.' }
    $path
}

function Get-BakkesSdk {
    if ($env:BAKKESMOD_SDK) { return $env:BAKKESMOD_SDK }
    $key = Get-ItemProperty -Path 'HKCU:\Software\BakkesMod\AppPath' -ErrorAction SilentlyContinue
    if ($key -and $key.BakkesModPath) { return (Join-Path $key.BakkesModPath 'bakkesmodsdk') }
    $localSdk = Join-Path $BakkesDir "bakkesmodsdk"
    if (Test-Path -LiteralPath $localSdk) { return $localSdk }
    throw 'BakkesMod SDK not found. Install BakkesMod or set BAKKESMOD_SDK.'
}



