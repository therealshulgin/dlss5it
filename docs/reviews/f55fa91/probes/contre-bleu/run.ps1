# After probes/bleue/run.ps1 and probes/integration/run.py at f55fa91.
# Reuse their extracted production fragments. Only the input fixtures change.
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../../../../..").Path
$scratch=(New-Item -ItemType Directory -Force "$root/build/review-f55-contre-bleu").FullName
$vs=& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products '*' -property installationPath
function Edit-Fixture([string]$from,[string]$to) {
    if (!$script:code.Contains($from)) {throw "Fixture does not contain $from"}
    $script:code=$script:code.Replace($from,$to)
}
$code=[IO.File]::ReadAllText("$PSScriptRoot/../bleue/blue.cpp")
$code=$code.Substring(0,$code.IndexOf('int main()'))
Edit-Fixture 'bool automatic=false' 'unsigned delay, int nextBudget'
Edit-Fixture 'TestClock::t={};' 'constexpr bool automatic=false; TestClock::t={};'
Edit-Fixture 'automatic ? 48ms : 12ms' 'std::chrono::milliseconds(delay)'
Edit-Fixture 'automatic ? 0 : 20' 'i<=10 ? 20 : nextBudget'
Edit-Fixture '"B1 auto="<<automatic' '"B1 delay="<<delay<<" nextBudget="<<nextBudget'
Edit-Fixture 'bool motion,unsigned nonzero' 'bool motion,unsigned index,double diff'
Edit-Fixture 'if (i<=nonzero) f.fgMinDifference=2.;' 'if (i==index) f.fgMinDifference=diff;'
Edit-Fixture '"B2 groups="<<m.groups' '"B2 index="<<index<<" diff="<<diff'
$code+=@'
int main() {
    using simulation::cadence;
    require(cadence(1,false,11,20)==600,"below threshold");
    require(cadence(1,false,12,20)==0,"above threshold");
    require(cadence(1,false,12,21)>590,"release with 1ms");
    using bench::movingTrial;
    require(!movingTrial(true,150,.75),"substantial gate");
    require(movingTrial(true,150,1.),"last baseline");
    require(movingTrial(true,151,1.),"first action");
    require(movingTrial(false,151,1.),"no motion");
    auto a=bench::pair(1), b=bench::pair(2), c=bench::pair(3);
    b.cut=true;
    b.nativeFactor=1;
    b.generated=b.nativeMidId=0;
    b.nativeRealId=3;
    b.fgMinDifference=b.nativeFirstMs=b.nativeGapMs=-1.;
    b.nativeObservedStart=1;
    b.nativeRefreshStart=10;
    b.nativeObservedBeforeReal=2;
    b.nativeRefreshBeforeReal=11;
    c.nativeMidId=4;
    c.nativeRealId=5;
    // The following group observes the latest real id again, before the next mid.
    c.nativeObservedStart=2;
    c.nativeRefreshStart=11;
    bench::Metrics m({a,b,c},0,3,2,1,true,60);
    std::cout<<"B3 one_observation_repeated real="<<m.x2ObservedReal<<" mid="<<m.x2ObservedMid
             <<" adjacent="<<m.x2Adjacent<<'\n';
    require(m.x2ObservedReal==1 && !m.x2ObservedMid && !m.x2Adjacent,"cut information loss");
}
'@
[IO.File]::WriteAllText("$scratch/blue_variant.cpp",$code)

$code=[IO.File]::ReadAllText("$PSScriptRoot/../integration/integration.cpp")
$code=$code.Substring(0,$code.IndexOf('int main()'))
Edit-Fixture 'pnp={newer}; optIn=false;' 'pnp={ada}; optIn=false;'
Edit-Fixture 'PnP=5090 SM86=inactive' 'PnP=4090 optIn=0 SM86=inactive'
$code+=@'
int main() {
    stats::scenario(14.,4.,1.f);
    stats::scenario(14.25,3.75,.875f);
    inventory::checkOrder(false,true,false,false);
    inventory::checkOrder(true,false,false,false);
    inventory::ini("disabled",0,0,4);
    inventory::ini("cap2",1,2,3);
    inventory::ini("cap5",1,5,4);
    inventory::ini("invalid",1,6,0);
}
'@
[IO.File]::WriteAllText("$scratch/integration_variant.cpp",$code)
$compile=@"
@echo off
call "$vs\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set FLAGS=/nologo /std:c++20 /utf-8 /EHsc /O2 /MD /DNDEBUG /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_WIN32_WINNT=0x0A00 /I"$root/src"
cl %FLAGS% /I"$root/build/review-f55-bleue" blue_variant.cpp || exit /b 1
cl %FLAGS% /I"$root/build/review-f55-integration" /DLENS_DLSSG integration_variant.cpp || exit /b 1
"@
[IO.File]::WriteAllText("$scratch/compile.cmd",$compile,[Text.Encoding]::Default)
Push-Location $scratch
try {
    & .\compile.cmd
    if ($LASTEXITCODE) {throw 'Build failed'}
    & .\blue_variant.exe
    if ($LASTEXITCODE) {throw 'Blue variant failed'}
    & .\integration_variant.exe
    if ($LASTEXITCODE) {throw 'Integration variant failed'}
} finally { Pop-Location }
