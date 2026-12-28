# Run from a PowerShell 7 developer shell with CMake and Git on PATH.
# Only add Orbit's test harness to the 1.3 panel. Keep its rendering,
# presentation, capture and driver interface sources byte-for-byte intact.
[CmdletBinding()]
param([string]$CMake='cmake')
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/..").Path
$base=Join-Path $root 'build/Ref-1.3'
$src=Join-Path $base 'reference'
$revision='373023708c0881958fc5b597d2040af5860ebcfc'
$sample=Join-Path $root 'build/1.4-Tests/Release/DLSS5IT-Source.exe'
if (!(Test-Path -LiteralPath $sample)) {throw 'Build the 1.4 test producer first'}
if (!(Test-Path -LiteralPath $src)) {
    $null=New-Item -ItemType Directory -Force $base
    git -C $root archive --format=zip --output="$base/src.zip" $revision -- CMakeLists.txt src tests examples assets third_party
    if ($LASTEXITCODE) {throw 'Local 1.3 commit unavailable'}
    Expand-Archive -LiteralPath "$base/src.zip" -DestinationPath $src
    $file=Join-Path $src 'CMakeLists.txt'
    $content=[IO.File]::ReadAllText($file).Replace('${CMAKE_SOURCE_DIR}/local/', $root.Replace('\','/')+'/local/')
    [IO.File]::WriteAllText($file,$content)
    $panel=Join-Path $src 'src/app.cpp'
    $content=[IO.File]::ReadAllText($panel)
    $content=$content.Replace('#include "rate_smoke.hpp"',"#include `"rate_smoke.hpp`"`n#include `"orbit_latency.hpp`"")
    $content=$content.Replace('std::unique_ptr<RateSmoke> rateTest;', 'std::unique_ptr<OrbitLatency> rateTest;')
    $content=$content.Replace('if (mode==L"--rate-test") rateTest=std::make_unique<RateSmoke>(p);','if (mode==L"--orbit-latency-test") rateTest=std::make_unique<OrbitLatency>(p);')
    if (!$content.Contains('make_unique<OrbitLatency>')) {throw 'Unknown 1.3 dispatch code'}
    [IO.File]::WriteAllText($panel,$content)
}
Copy-Item -LiteralPath "$root/tests/orbit_latency.hpp" -Destination "$src/tests"
& $CMake -S $src -B $base -G 'Visual Studio 17 2022' -A x64 -DLENS_NGX=ON -DLENS_STUDIO=ON -DLENS_OPTICAL=ON -DBUILD_TESTING=ON
if ($LASTEXITCODE) {throw 'Failed to configure the reference build'}
& $CMake --build $base --config Release --target DLSS5IT --parallel 1
if ($LASTEXITCODE) {throw 'Failed to build the reference'}
Copy-Item -LiteralPath $sample -Destination "$base/Release"
