param([string]$Build='build/FG-Tests')
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../../../../..").Path
$libs=(Resolve-Path "$root/$Build/Release").Path
$dir=Join-Path $root 'build/review-f55-arbitrage/hud'
New-Item $dir -ItemType Directory -Force | Out-Null
$vs=& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products '*' -property installationPath
& "$vs/Common7/Tools/Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Host
Push-Location $dir
try {
    $flags=@('/nologo','/EHsc','/MD','/std:c++20','/utf-8','/O2','/DNDEBUG','/DWIN32','/D_WINDOWS','/DUNICODE','/D_UNICODE','/DNOMINMAX','/DWIN32_LEAN_AND_MEAN','/D_WIN32_WINNT=0x0A00','/DLENS_DLSSG=1',"/I$root/src")
    & cl.exe @flags "$PSScriptRoot/hud.cpp" /link "/LIBPATH:$libs" native-fg.lib "$root/local/ngx/lib/nvsdk_ngx_d.lib" render.lib images.lib d3d12.lib dxgi.lib d3dcompiler.lib bcrypt.lib ole32.lib windowscodecs.lib shlwapi.lib wintrust.lib crypt32.lib setupapi.lib user32.lib gdi32.lib shell32.lib oleaut32.lib uuid.lib comdlg32.lib advapi32.lib | Out-Host
    if ($LASTEXITCODE) {throw 'Compilation failed'}
    & ./hud.exe "$root/local/streamline-2.14.16/bin/x64"
    if ($LASTEXITCODE) {throw 'Check the runtime and control results'}
} finally {Pop-Location}
