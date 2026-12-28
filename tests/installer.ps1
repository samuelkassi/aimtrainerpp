# Exercise the real installer on text fixtures in a fresh copy of the project layout.
# Run in a separate process with powershell -ExecutionPolicy Bypass -File tests/installer.ps1
$ErrorActionPreference = 'Stop'
$project = Split-Path $PSScriptRoot -Parent
$sandbox = Join-Path $project ("build\test-installer\" + [guid]::NewGuid())
$scripts = Join-Path $sandbox 'tools'
New-Item -ItemType Directory -Path $scripts | Out-Null
foreach ($file in 'common.ps1', 'install.ps1') {
    Copy-Item -LiteralPath (Join-Path $project "tools\$file") -Destination $scripts
}
$originalData = $env:APPDATA
$originalSdk = $env:BAKKESMOD_SDK
$checks = 0
function Assert-InstallerTest([bool]$Passed, [string]$Message) {
    if (-not $Passed) { throw "$Message ($sandbox)" }
    $script:checks++
}

# Load the module first so auto-loading cannot replace the local hash stub.
Import-Module Microsoft.PowerShell.Utility
# Local shadows are visible to both scripts. Never query the real registry or game.
function Get-ItemProperty {
    param($Path, $ErrorAction)
    if ($Path -ne 'HKCU:\Software\BakkesMod\AppPath') { throw "Unexpected registry key $Path" }
    [pscustomobject]@{ BakkesModPath = $test.Registry }
}
function Get-Process {
    param($Name, $ErrorAction)
    if ($Name -ne 'RocketLeague') { throw "Unexpected process $Name" }
    $test.Guards++
    if ($test.Guards -eq $test.GameAt) { return $true }
}
function Get-FileHash {
    param($LiteralPath, $Algorithm)
    if (-not [IO.Path]::GetFullPath($LiteralPath).StartsWith("$sandbox\", [StringComparison]::OrdinalIgnoreCase)) {
        throw "Installer escaped sandbox at $LiteralPath"
    }
    # Fail just the verification after the new bytes have reached the final path.
    if ($test.FailHash -and $LiteralPath -eq $test.Target -and [IO.File]::ReadAllText($LiteralPath) -eq 'new') {
        $test.FailHash = $false
        return [pscustomobject]@{ Hash = 'mismatch' }
    }
    if (($case -eq 'staging' -and $LiteralPath.EndsWith('.tmp')) -or
        ($case -eq 'bad-backup' -and $LiteralPath.StartsWith("$sandbox\build\backups\"))) {
        return [pscustomobject]@{ Hash = 'mismatch' }
    }
    Microsoft.PowerShell.Utility\Get-FileHash -LiteralPath $LiteralPath -Algorithm $Algorithm
}
function New-InstallerFixture([string]$Path, [string]$Text) {
    [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($Path)) | Out-Null
    [IO.File]::WriteAllText($Path, $Text)
}
try {
    $env:BAKKESMOD_SDK = $null
    New-InstallerFixture (Join-Path $sandbox 'plugins\aimtrainerpp.dll') 'new'
    $cases = 'custom', 'stale', 'absent-drive', 'running', 'started', 'rollback', 'first-failure', 'first-install',
             'unchanged', 'staging', 'bad-backup'
    foreach ($case in $cases) {
        $env:APPDATA = Join-Path $sandbox $case
        $standard = Join-Path $env:APPDATA 'bakkesmod\bakkesmod'
        $custom = Join-Path $env:APPDATA 'other location'
        $base = if ($case -in 'stale', 'absent-drive') { $standard } else { $custom }
        $test = @{
            Registry = $custom
            Target = Join-Path $base 'plugins\aimtrainerpp.dll'
            Guards = 0
            GameAt = 0
            FailHash = $case -in 'rollback', 'first-failure'
        }
        if ($case -eq 'absent-drive') { $test.Registry = "Missing$([guid]::NewGuid().ToString('N')):\plugins" }
        if ($case -eq 'running') { $test.GameAt = 1 }
        if ($case -eq 'started') { $test.GameAt = 2 }
        $first = $case -in 'first-install', 'first-failure'
        if ($first) {
            New-Item -ItemType Directory -Path (Split-Path $test.Target -Parent) -Force | Out-Null
        } else {
            $before = if ($case -eq 'unchanged') { 'new' } else { 'old' }
            New-InstallerFixture $test.Target $before
        }
        $sdkBase = if ($case -eq 'custom') { $custom } else { $standard }
        $wantedSdk = Join-Path $sdkBase 'bakkesmodsdk'
        New-InstallerFixture (Join-Path $wantedSdk 'include\bakkesmod\plugin\bakkesmodplugin.h') 'header'
        . "$scripts\common.ps1"
        Assert-InstallerTest ($InstalledDll -eq $test.Target) "$case destination"
        Assert-InstallerTest ((Get-BakkesSdk) -eq $wantedSdk) "$case SDK lookup"
        $failure = ''
        try { & "$scripts\install.ps1" | Out-Null }
        catch { $failure = $_.Exception.Message }
        if ($test.GameAt) {
            Assert-InstallerTest ($failure -like 'Close Rocket League*' -and $test.Guards -eq $test.GameAt) "$case game guard"
        } elseif ($case -eq 'staging') {
            Assert-InstallerTest ($failure -eq 'Staging failed.') "staging check ($failure)"
        } elseif ($case -eq 'bad-backup') {
            Assert-InstallerTest ($failure -like 'Backup verification failed*') "backup check ($failure)"
        } elseif ($case -in 'rollback', 'first-failure') {
            Assert-InstallerTest ($failure -eq 'Installed DLL failed verification.' -and -not $test.FailHash) "$case hash failure ($failure)"
        } else {
            Assert-InstallerTest (-not $failure) "$case unexpected error $failure"
        }
        if ($case -eq 'first-failure') {
            Assert-InstallerTest (-not (Test-Path -LiteralPath $test.Target)) 'Failed first install left a loadable DLL'
        } else {
            $after = if ($test.GameAt -or $case -in 'rollback', 'staging', 'bad-backup') { 'old' } else { 'new' }
            Assert-InstallerTest ([IO.File]::ReadAllText($test.Target) -eq $after) "$case final bytes"
        }
        $left = @(Get-ChildItem -LiteralPath (Split-Path $test.Target -Parent) -Filter '*.tmp*' |
            Where-Object { $_.Name -notlike '*.failed' })
        Assert-InstallerTest ($left.Count -eq 0) "$case leftover staging files"
    }
    $backups = @(Get-ChildItem -LiteralPath "$sandbox\build\backups" -Filter 'aimtrainerpp.dll' -Recurse)
    Assert-InstallerTest ($backups.Count -eq 7) 'Expected backups for three replacements, late game start and three verification failures'
    foreach ($copy in $backups) {
        Assert-InstallerTest ([IO.File]::ReadAllText($copy.FullName) -eq 'old') 'Backup lost previous bytes'
    }
    "$checks installer checks, 0 failures"
} finally {
    $env:APPDATA = $originalData
    $env:BAKKESMOD_SDK = $originalSdk
}
