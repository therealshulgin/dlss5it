#requires -Version 7.4
# Scratch experiments for B1-B4 and R1. Only write generated copies under build/.
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../../../../..").Path
$work='build/review-variants14'
$vs=& "$([Environment]::GetFolderPath('ProgramFilesX86'))\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products '*' -property installationPath
& "$vs/Common7/Tools/Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Host
Push-Location $root
try {
    $lib=(Resolve-Path build/review-67e8c6f/Release).Path
    $before=& "$PSScriptRoot/../bleue/run.ps1" -Work $work
    'BASELINE'
    $before | Where-Object {$_ -match '^B[1-4] '}
    $original=Get-Content src/synthesis.cpp -Raw
    $old=git show v1.3:src/synthesis.cpp
    if ($LASTEXITCODE) {throw 'Expected v1.3 tag'}
    $old | Set-Content "$work/prior.cpp"
    # Direct substitution at the C++ interface. No other v1.3 code.
    $start=$original.IndexOf('float2 corners(')
    $end=$original.IndexOf('float3 interpolate(')
    if ($start -lt 0 -or $end -lt $start) {throw 'Missing shader'}
    $corners=$original.Substring($start,$end-$start)
    $variant=$original.Replace($corners,($corners.Replace('int2 end)','int2 end,int r)').Replace('8','r')))
    $call='[branch] if (all(seed==0) && fixedError>.04) seed=corners(cell,int2(grid)-1);'
    $probes=foreach ($radius in 3,1,5,8) { "[branch] if (all(seed==0)) seed=corners(cell,int2(grid)-1,$radius);" }
    $variant.Replace($call,($probes -join [Environment]::NewLine)) | Set-Content "$work/candidate.cpp"
    $dense=foreach ($radius in 1,2,3,4,5,6,7,8) { "[branch] if (all(seed==0)) seed=corners(cell,int2(grid)-1,$radius);" }
    $variant.Replace($call,($dense -join [Environment]::NewLine)) | Set-Content "$work/dense.cpp"
    $blue=Get-Content "$PSScriptRoot/../bleue/blue.cpp" -Raw
    $blue.Substring(0,$blue.IndexOf('bool indicator(')) + '} int main(){lens::Gpu d(false);diagonal(d);}' | Set-Content "$work/diagonal.cpp"
    $build=(Resolve-Path $work).Path
    Set-Location $build
    function Update-Fragment([string]$file,[string]$oldText,[string]$newText) {
        $src=Get-Content $file -Raw
        if (!$src.Contains($oldText)) {throw "Unexpected content in $file"}
        $src.Replace($oldText,$newText) | Set-Content $file
    }
    Update-Fragment badge.inc 'state.livePasses>0;' 'state.livePasses>0 && (!state.decoupled || state.corrected);'
    Update-Fragment report.inc 'for (const auto& f:samples) data.push_back(f.*field);' @'
for (const auto& f:samples)
    if (field!=&FrameSample::correctionAgeMs || f.corrected) data.push_back(f.*field);
if (data.empty()) return std::numeric_limits<double>::quiet_NaN();
'@
    Update-Fragment profile.inc 'void applyAppProfile(AppProfile profile) {' @'
std::optional<Shortcut> retryGlobal;
void applyAppProfile(AppProfile profile) {
    const auto requestedGlobal=profile.shortcut;
'@
    Update-Fragment profile.inc 'profile.apply(prefs);' @'
if (!appProfiles.linked()) {
    if (keyOk) retryGlobal.reset();
    else retryGlobal=requestedGlobal;
}
profile.apply(prefs);
'@
    Update-Fragment save.inc 'const auto global=appProfiles.forDisk(next);' @'
auto global=appProfiles.forDisk(next);
if (retryGlobal && !appProfiles.linked()) global.shortcut=*retryGlobal;
'@
    $flags=@('/nologo','/std:c++20','/utf-8','/EHsc','/O2','/MD','/DNDEBUG','/DUNICODE','/D_UNICODE','/DNOMINMAX','/DWIN32_LEAN_AND_MEAN','/D_WIN32_WINNT=0x0A00','/DLENS_OPTICAL=1',"/I$root/src","/I$root/tests","/I$build")
    $libs=@('/link',"/LIBPATH:$lib",'render.lib','images.lib','d3d12.lib','d3d11.lib','dxgi.lib','d3dcompiler.lib','dwmapi.lib','windowsapp.lib','user32.lib','ole32.lib','windowscodecs.lib','shlwapi.lib','wintrust.lib','bcrypt.lib')
    & cl.exe @flags /Fe:prior.exe prior.cpp diagonal.cpp @libs | Out-Host
    if ($LASTEXITCODE) {throw 'Prior build failed'}
    'SYNTHESIS v1.3'
    & ./prior.exe
    if ($LASTEXITCODE) {throw 'Prior probe failed'}
    & cl.exe @flags /Fe:variant.exe candidate.cpp "$PSScriptRoot/../bleue/blue.cpp" @libs | Out-Host
    if ($LASTEXITCODE) {throw 'Variant build failed'}
    'VARIANTS'
    & ./variant.exe | Where-Object {$_ -match '^B[1-4] '}
    if ($LASTEXITCODE) {throw 'Variant probe failed'}
    & cl.exe @flags /Fe:check.exe candidate.obj "$root/tests/synthesis_tests.cpp" @libs | Out-Host
    if ($LASTEXITCODE) {throw 'Shader check build failed'}
    'SYNTHESIS TESTS'
    & ./check.exe
    if ($LASTEXITCODE) {throw 'Shader checks failed'}
    & cl.exe @flags /Fe:dense.exe dense.cpp diagonal.obj @libs | Out-Host
    if ($LASTEXITCODE) {throw 'Dense build failed'}
    'DENSE'
    & ./dense.exe
    if ($LASTEXITCODE) {throw 'Dense probe failed'}
    # Reuse the red team's generated header, redirecting its studio.cpp include
    # to this scratch folder. Neither the source nor the original probe changes.
    'R1 BASELINE'
    & "$PSScriptRoot/../rouge/replay.ps1" -Scenario R1 | Where-Object {$_ -match '^R1 '}
    Copy-Item "$root/build/review-rouge14/doubles.hpp" "$build/doubles.hpp"
    Update-Fragment doubles.hpp '#include "studio.cpp"' '#include "waiting.cpp"'
    $worker=Get-Content "$root/src/studio.cpp" -Raw
    $mark='log << (targetWindow ? "window" : "monitor")'
    if (!$worker.Contains($mark)) {throw 'Cannot find source change'}
    $worker.Replace($mark,'s.generation=generation; publish(); '+$mark) | Set-Content "$build/waiting.cpp"
    & cl.exe @flags /Fe:waiting.exe "$PSScriptRoot/../rouge/probe.cpp" @libs | Out-Host
    if ($LASTEXITCODE) {throw 'Waiting state build failed'}
    'R1 PUBLISH'
    & ./waiting.exe R1
    if ($LASTEXITCODE) {throw 'Waiting state probe failed'}
} finally { Pop-Location }
