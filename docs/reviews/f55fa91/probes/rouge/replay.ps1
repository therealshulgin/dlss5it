$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/../../../../..").Path
$scratch = Join-Path $root 'build/review-f55-rouge'
$null = New-Item -ItemType Directory -Force $scratch
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products '*' -property installationPath
if (!$vs) { throw 'MSVC not found' }
$worker = [IO.File]::ReadAllLines("$root/src/studio.cpp")
$native = [IO.File]::ReadAllLines("$root/src/native_output.hpp")
if ($worker[54] -notmatch 'bool liveChanged' -or $worker[1698] -notmatch 'config = host.settings_' -or
    $native[18] -ne 'namespace lens {' -or $native[-1] -ne '}') {
    throw 'Rejouer sur f55fa91, les extraits de production ont bougé.'
}
# Traçabilité MSVC vers les lignes de production. Aucun changement de condition.
function Write-WorkerPart([string]$name, [int[]]$lines) {
    $last = -1
    $part = foreach ($n in $lines) {
        if ($n -ne ($last+1)) { '#line ' + $n + ' "src/studio.cpp"' }
        $worker[$n-1]
        $last=$n
    }
    [IO.File]::WriteAllLines("$scratch/$name.inc", [string[]]$part)
}
[IO.File]::WriteAllLines("$scratch/native.inc", [string[]]$native[19..($native.Length-2)])
Write-WorkerPart 'policy' (49..71)
Write-WorkerPart 'collector' (387..460 + 565..578)
Write-WorkerPart 'sync' (1692..1700)
Write-WorkerPart 'evaluate' (680..711 + 741..745)
Write-WorkerPart 'idle' (922..927 + 932 + 936..939 + 947..951 + 991..1010)
Write-WorkerPart 'resume' (1016..1024 + 1033..1035 + 1090)
Write-WorkerPart 'decision' (1187..1189)
Write-WorkerPart 'steps' (1203..1206 + 1216..1222)
Write-WorkerPart 'submit' (1597..1600)
$compile = @"
@echo off
call "$vs\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cl /nologo /EHsc /MD /std:c++20 /utf-8 /O2 /DNDEBUG /DWIN32 /D_WINDOWS /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_WIN32_WINNT=0x0A00 /DLENS_DLSSG=1 /I"$root\src" /I. "$PSScriptRoot\probe.cpp" /Fe:probe.exe /link user32.lib
"@
[IO.File]::WriteAllText("$scratch/compile.cmd",$compile,[Text.Encoding]::Default)
Push-Location $scratch
try {
    & .\compile.cmd
    if ($LASTEXITCODE) {throw 'Compilation failed'}
    & .\probe.exe
    if ($LASTEXITCODE) {throw 'Probe failed'}
} finally { Pop-Location }
