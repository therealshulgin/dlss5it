# CPU only, using the checked-out sources. No model or runtime required.
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/../../../../..").Path
$build = (New-Item -ItemType Directory -Force "$root/build/review-f55-bleue").FullName

if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    $locator = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio/Installer/vswhere.exe'
    $vs = & $locator -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw 'MSVC x64 required' }
    Import-Module "$vs/Common7/Tools/Microsoft.VisualStudio.DevShell.dll"
    Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=amd64 -host_arch=amd64'
}

function Get-Fragment([string]$source,[string]$first,[string]$after) {
    $start = $source.IndexOf($first,[StringComparison]::Ordinal)
    if ($start -lt 0) { throw "Missing $first" }
    $end = $source.IndexOf($after,$start+$first.Length,[StringComparison]::Ordinal)
    if ($end -lt 0) { throw "Missing $after" }
    return $source.Substring($start,$end-$start)
}

$stage = Get-Content -Raw -Encoding utf8 "$root/src/native_output.hpp"
$stage = $stage.Substring($stage.IndexOf('class NativeOutput {'))
$stage = $stage.Substring(0,$stage.LastIndexOf('};')+2)
$clock = 'using Clock=std::chrono::steady_clock;'
if (-not $stage.Contains($clock)) { throw 'Clock missing' }
$stage.Replace($clock,'using Clock=TestClock;') | Set-Content -Encoding utf8 "$build/stage.inc"

$focus = Get-Content -Raw -Encoding utf8 "$root/tests/native_fg_focus.cpp"
Get-Fragment $focus 'double percentile(' 'void run(' | Set-Content -Encoding utf8 "$build/metrics.inc"
Get-Fragment $focus 'const auto boundary=' 'for (unsigned factor=first' | Set-Content -Encoding utf8 "$build/boundary.inc"
Get-Fragment $focus 'const auto submitted=after.nativeFrames' 'std::cout<<"factor="' | Set-Content -Encoding utf8 "$build/verdict.inc"
Get-Fragment $focus 'if (policy.expectOne)' '        }' | Set-Content -Encoding utf8 "$build/accept.inc"
Push-Location $build
try {
    & cl.exe /nologo /std:c++20 /utf-8 /EHsc /O2 /MD /DNDEBUG /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_WIN32_WINNT=0x0A00 "/I$root/src" "/I$build" "$PSScriptRoot/blue.cpp"
    if ($LASTEXITCODE) { throw 'Compilation failed' }
    & ./blue.exe
    if ($LASTEXITCODE) { throw 'Probe failed' }
} finally { Pop-Location }
