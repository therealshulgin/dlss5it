# Reuse the production fragments written by ../rouge/replay.ps1 on f55fa91.
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../../../../..").Path
$build=(New-Item -ItemType Directory -Force "$root/build/review-f55-contre-rouge").FullName
$red="$root/build/review-f55-rouge"
if (-not (Test-Path "$red/submit.inc")) { throw 'Exécuter ../rouge/replay.ps1 au préalable.' }
$app=[IO.File]::ReadAllLines("$root/src/app.cpp")
if ($app[455] -notmatch 'void updateWorker' -or $app[462] -notmatch 'studio.update') { throw 'Rejouer sur f55fa91' }
[IO.File]::WriteAllLines("$build/app.inc",[string[]]$app[455..463])
$s=Get-Content -Raw -Encoding utf8 "$PSScriptRoot/../rouge/probe.cpp"
$s=$s.Substring(0,$s.IndexOf('void paused('))
# Seules les doublures changent. La notification atteint aussi le dernier flip.
$s=$s.Replace('if (mid && changed)','if (changed)').Replace('accepted.size()==1','accepted.size()==2')
$s=$s.Replace('bool fail=false;', 'unsigned fail=0;').Replace('index==2)', 'index==fail)')
$s | Set-Content -Encoding utf8 "$build/doubles.inc"
if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    $locator=Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio/Installer/vswhere.exe'
    $vs=& $locator -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    Import-Module "$vs/Common7/Tools/Microsoft.VisualStudio.DevShell.dll"
    Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=amd64 -host_arch=amd64'
}
Push-Location $build
try {
    & cl.exe /nologo /std:c++20 /utf-8 /EHsc /O2 /MD /DNDEBUG /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_WIN32_WINNT=0x0A00 /DLENS_DLSSG=1 "/I$root/src" "/I$build" "/I$red" "$PSScriptRoot/variants.cpp" /link user32.lib
    if ($LASTEXITCODE) { throw 'Compilation failed' }
    & ./variants.exe
    if ($LASTEXITCODE) { throw 'Probe failed' }
} finally { Pop-Location }
