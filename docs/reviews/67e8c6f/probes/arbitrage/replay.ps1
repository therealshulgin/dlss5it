param([string]$Build='build/review-67e8c6f',[string]$Work='build/review-cold14')
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../../../../..").Path
$libs=(Resolve-Path "$root/$Build/Release").Path
$scratch=Join-Path $root $Work
$null=New-Item -ItemType Directory -Force $scratch
$vs=& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products '*' -property installationPath
& "$vs/Common7/Tools/Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Host
$test=[IO.File]::ReadAllText("$root/tests/live_worker_tests.cpp")
[IO.File]::WriteAllText("$scratch/doubles.hpp",$test.Substring(0,$test.IndexOf('void publications(')))
$src=[IO.File]::ReadAllText("$root/src/synthesis.cpp")
$cold='Synthesis::Synthesis(Gpu& gpu) : gpu_(gpu) {}'
$warm='Synthesis::Synthesis(Gpu& gpu) : gpu_(gpu) {impl_=std::make_unique<Impl>(gpu_);}'
if (!$src.Contains($cold)) {throw 'Unexpected Synthesis constructor'}
[IO.File]::WriteAllText("$scratch/warm.cpp",$src.Replace($cold,$warm))
Push-Location $scratch
try {
    $flags=@('/nologo','/EHsc','/MD','/std:c++20','/utf-8','/O2','/DNDEBUG','/DWIN32','/D_WINDOWS','/DUNICODE','/D_UNICODE','/DNOMINMAX','/DWIN32_LEAN_AND_MEAN','/D_WIN32_WINNT=0x0A00','/DLENS_OPTICAL=1',"/I$root/src",'/I.')
    & cl.exe @flags /c "$PSScriptRoot/cold.cpp" warm.cpp | Out-Host
    if ($LASTEXITCODE) {throw 'Compile error'}
    foreach ($mode in 'baseline','prewarm') {
        $objects=@('cold.obj')
        if ($mode -eq 'prewarm') {$objects+='warm.obj'}
        & link.exe /nologo @objects "/out:$mode.exe" "/LIBPATH:$libs" render.lib images.lib d3d11.lib dxgi.lib dwmapi.lib windowsapp.lib ole32.lib windowscodecs.lib shlwapi.lib d3d12.lib bcrypt.lib wintrust.lib d3dcompiler.lib user32.lib gdi32.lib shell32.lib oleaut32.lib uuid.lib comdlg32.lib advapi32.lib | Out-Host
        if ($LASTEXITCODE) {throw 'Link error'}
    }
    foreach ($budget in 20,8,20,100,20,0) {
        foreach ($mode in 'baseline','prewarm') {
            & "./$mode.exe" $mode $budget
            if ($LASTEXITCODE) {throw 'Probe failed'}
        }
    }
} finally {Pop-Location}
