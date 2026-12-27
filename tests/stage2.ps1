# Stage 2 independent tests. Builds the real plugin with its ImGui settings page against tests\fakesdk and works the controls.
# Never touches the game, the installed plugin or real training data. Never edit the tests to get a pass.
# Checks whose name starts with BUG describe faults found in review. They fail until fixed.
# -Source and -Out let the same tests run on a changed copy of src.
param([string]$Source = 'src', [string]$Out)
. "$PSScriptRoot\..\tools\common.ps1"
if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    $vs = Get-VsPath
    Import-Module (Join-Path $vs 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
    Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
}
if (-not $Out) { $Out = Join-Path $Root 'build\test-stage2' }
$sandbox = Join-Path $Out ([guid]::NewGuid())
New-Item -ItemType Directory -Force $sandbox | Out-Null
Push-Location $Root
try {
    & cl.exe /nologo /MP4 /EHsc /std:c++20 /O2 /W3 /permissive- /utf-8 /DNOMINMAX /DAIM_SETTINGS_WINDOW /DIMGUI_ENABLE_TEST_ENGINE `
        /Itests\fakesdk "/I$Source" "/Fo$Out\" "/Fe$Out\stage2.exe" tests\stage2.cpp "$Source\TrainingPlugin.cpp" `
        "$Source\training\Tracker.cpp" "$Source\training\History.cpp" "$Source\third_party\imgui\imgui.cpp" `
        "$Source\third_party\imgui\imgui_draw.cpp" "$Source\third_party\imgui\imgui_widgets.cpp"
    if ($LASTEXITCODE) { throw 'Stage 2 tests did not compile.' }
    # Two processes, because the fake game is one per process. The clock in the tests is real, so this halves the wait.
    $runs = foreach ($part in 'settings', 'drills') {
        $log = Join-Path $sandbox "$part.log"
        $run = Start-Process "$Out\stage2.exe" -ArgumentList "`"$sandbox\$part`"", $part -NoNewWindow -PassThru -RedirectStandardOutput $log
        $null = $run.Handle # keeps the exit code readable
        @{ Part = $part; Run = $run; Log = $log }
    }
    $bad = $false
    foreach ($r in $runs) {
        $r.Run.WaitForExit()
        Get-Content $r.Log
        if ($r.Run.ExitCode) { $bad = $true; "Part $($r.Part) exit code $($r.Run.ExitCode)" }
    }
    if ($bad) { throw 'Stage 2 tests failed.' }
}
finally { Pop-Location }
