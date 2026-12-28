param([string]$Scenario = 'all')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/../../../../..").Path
$scratch = Join-Path $root 'build/review-rouge14'
$null = New-Item -ItemType Directory -Force $scratch
$libs = Join-Path $root 'build/1.4-Tests/Release'
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products '*' -property installationPath
# Only adapt the doubles in a private copy. Include the production studio.cpp unmodified.
$code = [IO.File]::ReadAllText("$root/tests/live_worker_tests.cpp")
function Set-ProbeFragment([string]$old,[string]$new) {
    if (!$script:code.Contains($old)) { throw "Missing double fragment $old" }
    $script:code = $script:code.Replace($old,$new)
}
Set-ProbeFragment 'struct ProbeInput {' @'
std::atomic<int> polls{}, refused{}, attempts{}, accepted{}, intermediateOk{};
std::atomic<bool> inIntermediate{}, pauseIntermediate{}, sharedFlag{};
struct ProbeInput {
'@
Set-ProbeFragment 'const bool moved=' '++polls; if (!allowed && !number) return false; const bool moved='
Set-ProbeFragment 'texture(){return t.Get();}' 'texture(){return number ? t.Get() : nullptr;}'
Set-ProbeFragment 'directGpu(){return false;}' 'directGpu(){return sharedFlag;}'
Set-ProbeFragment 'Resource* =nullptr){return gpu.finish();}' 'Resource* f=nullptr){inIntermediate=f!=nullptr; return gpu.finish();}'
Set-ProbeFragment 'const auto frame=std::make_shared<const Pixels>' @'
        ++attempts;
        if (refused>0) { --refused; return false; }
        ++accepted;
        if (inIntermediate.exchange(false)) {
            ++intermediateOk;
            auto deadline=GetTickCount64()+4000;
            while (pauseIntermediate && GetTickCount64()<deadline) Sleep(1);
            if (pauseIntermediate) throw std::runtime_error("Intermediate gate timeout");
            return true;
        }
        const auto frame=std::make_shared<const Pixels>
'@
[IO.File]::WriteAllText("$scratch/doubles.hpp", $code.Substring(0,$code.IndexOf('int main()')))
$compile = @"
@echo off
call "$vs\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cl /nologo /EHsc /MD /std:c++20 /utf-8 /O2 /DNDEBUG /DWIN32 /D_WINDOWS /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_WIN32_WINNT=0x0A00 /DLENS_OPTICAL=1 /I"$root\src" /I. "$PSScriptRoot\probe.cpp" /Fe:probe.exe /link /LIBPATH:"$libs" render.lib images.lib d3d11.lib dxgi.lib dwmapi.lib windowsapp.lib ole32.lib windowscodecs.lib shlwapi.lib d3d12.lib bcrypt.lib wintrust.lib d3dcompiler.lib user32.lib gdi32.lib shell32.lib oleaut32.lib uuid.lib comdlg32.lib advapi32.lib
"@
[IO.File]::WriteAllText("$scratch/compile.cmd",$compile,[Text.Encoding]::Default)
Push-Location $scratch
try {
    & .\compile.cmd
    if ($LASTEXITCODE) {throw 'Compilation failed'}
    & .\probe.exe $Scenario
    if ($LASTEXITCODE) {throw 'Probe failed'}
} finally { Pop-Location }
