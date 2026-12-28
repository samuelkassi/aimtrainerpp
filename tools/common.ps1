# Shared helpers for the Aim Trainer ++ tools. Dot-source it: . "$PSScriptRoot\common.ps1"
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot -Parent
$app = Get-ItemProperty -Path 'HKCU:\Software\BakkesMod\AppPath' -ErrorAction SilentlyContinue
$defaultBakkesDir = Join-Path $env:APPDATA 'bakkesmod\bakkesmod'
$BakkesDir = $defaultBakkesDir
if ($app.BakkesModPath -and (Test-Path -LiteralPath ([IO.Path]::Combine($app.BakkesModPath, 'plugins')) -PathType Container -ErrorAction SilentlyContinue)) {
    $BakkesDir = $app.BakkesModPath
}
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
    foreach ($base in @($BakkesDir, $defaultBakkesDir)) {
        $sdk = Join-Path $base 'bakkesmodsdk'
        if (Test-Path -LiteralPath (Join-Path $sdk 'include\bakkesmod\plugin\bakkesmodplugin.h') -PathType Leaf) { return $sdk }
    }
    throw 'BakkesMod SDK not found. Install BakkesMod or set BAKKESMOD_SDK.'
}

function Enter-AimDevShell {
    if (Get-Command cl.exe -ErrorAction SilentlyContinue) { return }
    $vs = Get-VsPath
    Import-Module (Join-Path $vs 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll') -Scope Global
    Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
}
