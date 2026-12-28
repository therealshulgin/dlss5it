#requires -Version 7.4
[CmdletBinding()]
param([string]$Work='build/review-bleue14')
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../../../../..").Path
Push-Location $root
try {
    $build=(New-Item -ItemType Directory -Force $Work).FullName
    $app=Get-Content -LiteralPath src/app.cpp -Raw
    $profiles=Get-Content -LiteralPath src/profile_controls.hpp -Raw
    $rate=Get-Content -LiteralPath tests/rate_smoke.hpp -Raw
    # Copy the expressions and methods under review unmodified. Replace only
    # the surrounding panel, the Win32 key reservation and the test producer.
    function Get-Fragment([string]$Source,[string]$First,[string]$End) {
        $i=$Source.IndexOf($First)
        $j=$Source.IndexOf($End,$i)
        if ($i -lt 0 -or $j -le $i) { throw "Cannot find $First" }
        $Source.Substring($i,$j-$i)
    }
    Get-Fragment $app 'const bool on=prefs.showEffect' 'if ((on || prefs.metrics)' | Set-Content "$build/badge.inc"
    Get-Fragment $profiles 'AppProfile currentAppProfile()' 'void syncAppProfile()' | Set-Content "$build/profile.inc"
    Get-Fragment $app 'void savePreferences(' 'void theme()' | Set-Content "$build/save.inc"
    Get-Fragment $rate 'enum Phase {' 'bool pipeline=' | Set-Content "$build/fields.inc"
    Get-Fragment $rate 'void report(const Settings&' 'void poll(Panel&' | Set-Content "$build/report.inc"
    # Instrument the fake presentation sink alone. Signal a command on
    # acceptance of an intermediate frame, independent of host scheduling.
    $worker=Get-Content -LiteralPath tests/live_worker_tests.cpp -Raw
    $fixture=Get-Fragment $worker '#include "studio.hpp"' 'void publications('
    $fixture=$fixture.Replace('struct ProbeSink {',@'
std::atomic<int> intermediateFlips{0};
std::atomic<Studio*> freezeOnFlip{nullptr};
struct ProbeSink {
    bool intermediate=false;
'@)
    $fixture=$fixture.Replace('ID3D12Resource* =nullptr){return gpu.finish();}', 'ID3D12Resource* src=nullptr){intermediate=src!=nullptr; return gpu.finish();}')
    $fixture=$fixture.Replace('displayed.store(frame);',@'
displayed.store(frame);
        if (intermediate) {
            ++intermediateFlips;
            if (auto* s=freezeOnFlip.exchange(nullptr)) s->send(Task::Freeze);
        }
'@)
    ($fixture+"}") | Set-Content "$build/worker.inc"
    $lib=(Resolve-Path 'build/1.4-Tests/Release').Path
    Set-Location $build
    & cl.exe /nologo /std:c++20 /utf-8 /EHsc /O2 /MD /DNDEBUG /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_WIN32_WINNT=0x0A00 /DLENS_OPTICAL=1 "/I$root/src" "/I$root/tests" "/I$build" "$PSScriptRoot/blue.cpp" /link "/LIBPATH:$lib" render.lib images.lib d3d12.lib d3d11.lib dxgi.lib d3dcompiler.lib dwmapi.lib windowsapp.lib user32.lib ole32.lib windowscodecs.lib shlwapi.lib wintrust.lib bcrypt.lib
    if ($LASTEXITCODE) {throw 'Build failed'}
    & ./blue.exe
    if ($LASTEXITCODE) {throw 'Probe failed'}
} finally { Pop-Location }
