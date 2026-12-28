# Reuse only the existing simulated-loss branch with the live worker doubles.
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../../../../..").Path
$libs=(Resolve-Path "$root/build/review-67e8c6f/Release").Path
$scratch=Join-Path $root 'build/review-loss14'
$null=New-Item -ItemType Directory -Force $scratch
$vs=& "$([Environment]::GetFolderPath('ProgramFilesX86'))\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products '*' -property installationPath
& "$vs/Common7/Tools/Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Host
$test=[IO.File]::ReadAllText("$root/tests/live_worker_tests.cpp")
$test.Substring(0,$test.IndexOf('void publications(')).Replace('#include "studio.cpp"','#include "loss-worker.cpp"') | Set-Content "$scratch/doubles.hpp"
$worker=Get-Content "$root/src/studio.cpp" -Raw
$i=$worker.IndexOf('if (host.simulatedLoss_.exchange(false))')
if ($i -lt 0) {throw 'Expected simulated loss support'}
$head=$worker.Substring(0,$worker.LastIndexOf('#ifdef LENS_STUDIO_PROBES',$i))
$tail=$worker.Substring($i).Replace('if (host.simulatedLoss_.exchange(false)) {','if (inject.exchange(false)) { consumed=true;')
($head+"#if 1"+[Environment]::NewLine+$tail) | Set-Content "$scratch/loss-worker.cpp"
Push-Location $scratch
try {
    & cl.exe /nologo /EHsc /MD /std:c++20 /utf-8 /O2 /DNDEBUG /DWIN32 /D_WINDOWS /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_WIN32_WINNT=0x0A00 /DLENS_OPTICAL=1 "/I$root/src" /I. "$PSScriptRoot/loss.cpp" /Fe:loss.exe /link "/LIBPATH:$libs" render.lib images.lib d3d11.lib dxgi.lib dwmapi.lib windowsapp.lib ole32.lib windowscodecs.lib shlwapi.lib d3d12.lib bcrypt.lib wintrust.lib d3dcompiler.lib user32.lib gdi32.lib shell32.lib oleaut32.lib uuid.lib comdlg32.lib advapi32.lib | Out-Host
    if ($LASTEXITCODE) {throw 'Build failed'}
    & ./loss.exe
    if ($LASTEXITCODE) {throw 'Probe failed'}
} finally {Pop-Location}
