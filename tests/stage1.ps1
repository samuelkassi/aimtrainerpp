# Stage 1 independent tests. Builds the real training sources against tests\fakesdk and runs them.
# Never touches the game, the installed plugin or real training data. Never edit the tests to get a pass.
# -Recordings also replays the private Stage 0 recordings and compares them with the matched outcomes.
param([switch]$Recordings, [string]$ReplayCases)
. "$PSScriptRoot\..\tools\common.ps1"
Enter-AimDevShell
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
    if ($Recordings -or $ReplayCases) {
        if (-not $ReplayCases) { $ReplayCases = Join-Path $Root 'docs\replay-cases.csv' }
        if (-not (Test-Path -LiteralPath $ReplayCases -PathType Leaf)) {
            throw 'Recording checks require a local CSV manifest. See README or specify -ReplayCases <file>.'
        }
        $cases = @(Import-Csv -LiteralPath $ReplayCases)
        if (-not $cases.Count) { throw 'The recording manifest is empty.' }
        $labels = Split-Path -Parent (Resolve-Path -LiteralPath $ReplayCases).Path
        $data = Join-Path $BakkesDir 'data\aimtrainerpp\discovery'
        foreach ($pair in $cases) {
            if (-not $pair.Recording -or -not $pair.Labels -or -not $pair.ResultColumn) {
                throw 'Each replay case requires Recording, Labels and ResultColumn.'
            }
            $want = @(Import-Csv -LiteralPath (Join-Path $labels $pair.Labels) -Delimiter "`t" | Where-Object { $_.log_s })
            if (-not $want.Count) { throw "No labelled outcomes in $($pair.Labels)." }
            $got = @(& "$Root\tools\replay.ps1" -Recording (Join-Path $data $pair.Recording) | Where-Object { $_ -match '^[\d.]+\t' } | ForEach-Object { ,($_ -split "`t") })
            $bad = 0
            for ($i = 0; $i -lt [Math]::Max($want.Count, $got.Count); $i++) {
                $w = $want[$i]; $g = $got[$i]
                $result = if ($g -and $g[3] -in 'reset', 'timeout') { $g[3] } elseif ($g) { $g[2] }
                if (!$w -or !$g -or [Math]::Abs([double]$w.log_s - [double]$g[0]) -gt 0.02 -or $w.mode -ne $g[1] -or $w.($pair.ResultColumn) -ne $result) {
                    $bad++; "FAIL recording $($pair.Recording) row $($i + 1): wanted $($w.log_s) $($w.mode) $($w.($pair.ResultColumn)), got $g"
                }
            }
            "Recording $($pair.Recording): $($want.Count) outcomes, $bad differences"
            if ($bad) { $failed = $true }
        }
    }
}
finally { Pop-Location }
if ($failed) { throw 'Stage 1 tests failed.' }
