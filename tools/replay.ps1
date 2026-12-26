param([Parameter(Mandatory=$true)][string[]]$Recording, [switch]$ExcludeResets)
. "$PSScriptRoot\common.ps1"
$paths = @($Recording | ForEach-Object { (Resolve-Path -LiteralPath $_).Path })
if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    $vs = Get-VsPath
    Import-Module (Join-Path $vs 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
    Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
}
$dir=Join-Path $Root 'build\replay'
New-Item -ItemType Directory -Force $dir | Out-Null
Push-Location $dir
try {
    & cl.exe /nologo /std:c++20 /O2 /EHsc /W4 /permissive- /DNOMINMAX "/I$Root\src" "$Root\tools\replay.cpp" "$Root\src\training\Tracker.cpp" "$Root\src\training\History.cpp" /Fe:replay.exe
    if ($LASTEXITCODE) { throw 'Unable to build replay.' }
    foreach ($path in $paths) {
        $dest=Join-Path $dir ((Split-Path $path -Leaf)+'-'+[guid]::NewGuid())
        $options = @()
        if ($ExcludeResets) { $options += "--exclude-resets" }
        & .\replay.exe $path $dest @options | Tee-Object -FilePath ($dest+'.tsv')
        if ($LASTEXITCODE) { throw 'Replay failed.' }
        "Exported to $dest"
    }
} finally { Pop-Location }

