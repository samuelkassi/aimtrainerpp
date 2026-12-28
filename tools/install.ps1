# Install the current local build only while Rocket League is closed.
. "$PSScriptRoot\common.ps1"
function Confirm-GameClosed {
    if (Get-Process -Name RocketLeague -ErrorAction SilentlyContinue) {
        throw 'Close Rocket League before installing Aim Trainer ++.'
    }
}
Confirm-GameClosed
$backup = $null
$expected = (Get-FileHash -LiteralPath $BuiltDll -Algorithm SHA256).Hash
if (Test-Path -LiteralPath $InstalledDll) {
    $previous = (Get-FileHash -LiteralPath $InstalledDll -Algorithm SHA256).Hash
    if ($previous -eq $expected) {
        "Already installed. $expected"
        return
    }
    $folder = Join-Path $Root ('build\backups\installed-' + (Get-Date -Format yyyyMMdd-HHmmss-fff))
    New-Item -ItemType Directory -Path $folder | Out-Null
    $backup = Join-Path $folder 'aimtrainerpp.dll'
    Copy-Item -LiteralPath $InstalledDll -Destination $backup
    if ((Get-FileHash -LiteralPath $backup -Algorithm SHA256).Hash -ne $previous) {
        throw 'Backup verification failed. Installation cancelled.'
    }
    "Saved previous DLL in $backup"
}
# Stage beside the target so replacement stays on the same volume.
$staged = "$InstalledDll.$([guid]::NewGuid()).tmp"
$replaced = $false
try {
    Copy-Item -LiteralPath $BuiltDll -Destination $staged
    if ((Get-FileHash -LiteralPath $staged -Algorithm SHA256).Hash -ne $expected) { throw 'Staging failed.' }
    Confirm-GameClosed
    if ($backup) {
        if ((Get-FileHash -LiteralPath $InstalledDll -Algorithm SHA256).Hash -ne $previous) {
            throw 'Installed DLL changed during backup. Run the installer again.'
        }
        [IO.File]::Replace($staged, $InstalledDll, "$staged.old")
    } else {
        [IO.File]::Move($staged, $InstalledDll)
    }
    $replaced = $true
    if ((Get-FileHash -LiteralPath $InstalledDll -Algorithm SHA256).Hash -ne $expected) {
        throw 'Installed DLL failed verification.'
    }
} catch {
    if ($replaced) {
        Confirm-GameClosed
        if ($backup) {
            [IO.File]::Replace("$staged.old", $InstalledDll, "$staged.failed")
            if ((Get-FileHash -LiteralPath $InstalledDll -Algorithm SHA256).Hash -ne $previous) {
                throw "Rollback verification failed. Restore $backup before launching Rocket League."
            }
        } else {
            [IO.File]::Move($InstalledDll, "$staged.failed")
        }
    }
    throw
} finally {
    foreach ($path in @($staged, "$staged.old")) {
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path -ErrorAction SilentlyContinue }
    }
}
"Installed and verified $expected"
