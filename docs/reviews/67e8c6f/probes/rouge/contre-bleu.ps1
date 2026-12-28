#requires -Version 7.4
param([string]$Work='build/review-contre-bleue14')
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../../../../..").Path
$vs=& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products '*' -property installationPath
& "$vs/Common7/Tools/Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Host
Push-Location $root
try {
    & "$PSScriptRoot/../bleue/run.ps1" -Work $Work
    $build=(Resolve-Path $Work).Path
    $lib=(Resolve-Path 'build/1.4-Tests/Release').Path
    # Keep the original fragments, expose a second state of the mock overlay.
    $blue=Get-Content "$PSScriptRoot/../bleue/blue.cpp" -Raw
    $blue=$blue.Substring(0,$blue.IndexOf('int main()'))
    $blue=$blue.Replace('bool active() const { return true; }','bool enabled=true; bool active() const { return enabled; }')
    Set-Content "$build/blue-fixture.hpp" $blue
    # Counterfactual in the private build only. Keep the 8-cell radius.
    $shader=Get-Content 'src/synthesis.cpp' -Raw
    if (!$shader.Contains('if (all(seed==0) && fixedError>.04)')) { throw 'Unexpected shader' }
    Set-Content "$build/ungated.cpp" $shader.Replace('if (all(seed==0) && fixedError>.04)','if (all(seed==0))')
    & git show v1.3:src/synthesis.cpp | Set-Content "$build/previous.cpp"
    if ($LASTEXITCODE) {throw 'Cannot read v1.3 synthesis'}
    Set-Location $build
    & cl.exe /nologo /std:c++20 /utf-8 /EHsc /O2 /MD /DNDEBUG /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_WIN32_WINNT=0x0A00 /DLENS_OPTICAL=1 "/I$root/src" "/I$root/tests" "/I$build" /c "$PSScriptRoot/contre-bleu.cpp" ungated.cpp previous.cpp
    if ($LASTEXITCODE) {throw 'Build failed'}
    foreach ($variant in 'original','ungated','previous') {
        $objects=@('contre-bleu.obj')
        if ($variant -ne 'original') {$objects+="$variant.obj"}
        & link.exe /nologo @objects "/out:$variant.exe" "/LIBPATH:$lib" render.lib images.lib d3d12.lib d3d11.lib dxgi.lib d3dcompiler.lib dwmapi.lib windowsapp.lib user32.lib ole32.lib windowscodecs.lib shlwapi.lib wintrust.lib bcrypt.lib
        if ($LASTEXITCODE) {throw 'Link failed'}
        & "./$variant.exe" $variant
        if ($LASTEXITCODE) {throw 'Probe failed'}
    }
} finally {Pop-Location}
