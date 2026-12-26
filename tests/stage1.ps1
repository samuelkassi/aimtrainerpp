# Stage 1 independent tests. Builds the real training sources against tests\fakesdk and runs them.
# Never touches the game, the installed plugin or real training data. Never edit the tests to get a pass.
# Checks whose name starts with BUG describe faults found in review of 0.1.0. They fail until fixed.
# -Recordings also replays the private Stage 0 recordings and compares them with the matched outcomes.
param([switch]$Recordings)
. "$PSScriptRoot\..\tools\common.ps1"
if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    $vs = Get-VsPath
    Import-Module (Join-Path $vs 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
    Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
}
$out = Join-Path $Root 'build\test-stage1'
$sandbox = Join-Path $out ([guid]::NewGuid())
New-Item -ItemType Directory -Force $sandbox | Out-Null
$failed = $false
Push-Location $Root
try {
    & cl.exe /nologo /MP4 /EHsc /std:c++20 /O2 /W4 /permissive- /utf-8 /DNOMINMAX /Itests\fakesdk /Isrc "/Fo$out\" "/Fe$out\stage1.exe" `
        tests\stage1.cpp src\TrainingPlugin.cpp src\training\Tracker.cpp src\training\History.cpp
    if ($LASTEXITCODE) { throw 'Stage 1 tests did not compile.' }
    & "$out\stage1.exe" $sandbox
    if ($LASTEXITCODE) { $failed = $true }
    if ($Recordings) {
        $data = Join-Path $BakkesDir 'data\aimcompanion\discovery'
        foreach ($pair in @(@('20261226_192508', 'discovery-matches.tsv', 'outcome'), @('20261226_195109', 'discovery-matches-0.0.2.tsv', 'observed'))) {
            $want = Import-Csv (Join-Path $Root "docs\$($pair[1])") -Delimiter "`t" | Where-Object { $_.log_s }
            $got = @(& "$Root\tools\replay.ps1" -Recording (Join-Path $data $pair[0]) | Where-Object { $_ -match '^[\d.]+\t' } | ForEach-Object { ,($_ -split "`t") })
            $bad = 0
            for ($i = 0; $i -lt [Math]::Max($want.Count, $got.Count); $i++) {
                $w = $want[$i]; $g = $got[$i]
                $result = if ($g -and $g[3] -in 'reset', 'timeout') { $g[3] } elseif ($g) { $g[2] }
                if (!$w -or !$g -or [Math]::Abs([double]$w.log_s - [double]$g[0]) -gt 0.02 -or $w.mode -ne $g[1] -or $w.($pair[2]) -ne $result) {
                    $bad++; "FAIL recording $($pair[0]) row $($i + 1): wanted $($w.log_s) $($w.mode) $($w.($pair[2])), got $g"
                }
            }
            "Recording $($pair[0]): $($want.Count) outcomes, $bad differences"
            if ($bad) { $failed = $true }
        }
    }
}
finally { Pop-Location }
if ($failed) { throw 'Stage 1 tests failed.' }
