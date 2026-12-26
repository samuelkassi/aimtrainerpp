# Install the current local build only while Rocket League is closed.
. "$PSScriptRoot\common.ps1"
function Confirm-GameClosed {
    if (Get-Process -Name RocketLeague -ErrorAction SilentlyContinue) {
        throw 'Close Rocket League before installing Aim Trainer ++.'
    }
}
Confirm-GameClosed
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
Confirm-GameClosed
Copy-Item -LiteralPath $BuiltDll -Destination $InstalledDll -Force
if ((Get-FileHash -LiteralPath $InstalledDll -Algorithm SHA256).Hash -ne $expected) {
    throw 'Installed DLL failed verification.'
}
"Installed and verified $expected"
