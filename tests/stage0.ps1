# Stage 0 independent tests. Builds the real plugin sources against tests\fakesdk and runs them.
# Never touches the game, the installed plugin or real recordings. Never edit the tests to get a pass.
# Everything is written under build\test-stage0.
. "$PSScriptRoot\..\tools\common.ps1"
if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    $vs = Get-VsPath
    Import-Module (Join-Path $vs 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
    Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
}
$out = Join-Path $Root 'build\test-stage0'
$sandbox = Join-Path $out ([guid]::NewGuid())
New-Item -ItemType Directory -Force $sandbox | Out-Null
Push-Location $Root
try {
    & cl.exe /nologo /EHsc /std:c++20 /O2 /W4 /permissive- /DNOMINMAX /Itests\fakesdk /Isrc "/Fo$out\" "/Fe$out\stage0.exe" `
        tests\stage0.cpp src\DiscoveryPlugin.cpp src\discovery\Discovery.cpp
    if ($LASTEXITCODE) { throw 'Stage 0 tests did not compile.' }
    & "$out\stage0.exe" $sandbox
    if ($LASTEXITCODE) { throw 'Stage 0 tests failed.' }
}
finally { Pop-Location }
