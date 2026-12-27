# Reproduce the review against a local checkout of 2d2b5da. No private model or desktop access.
param([string]$Root = (Join-Path $PSScriptRoot '../../../..'), [string]$Production, [switch]$Trial)
$ErrorActionPreference='Stop'
$Root=(Resolve-Path -LiteralPath $Root).Path
$work=Join-Path $Root "build/review-run-$([guid]::NewGuid().ToString('N'))"
New-Item -ItemType Directory -Path $work | Out-Null
"Results in $work"
$cmake=(Get-Command cmake.exe -ErrorAction SilentlyContinue).Source
if (!$cmake) {
    $cmake="${env:ProgramFiles(x86)}/Microsoft Visual Studio/2022/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
}
function Invoke-ReviewCMake {
    & $cmake @args
    if ($LASTEXITCODE) {throw "CMake returned $LASTEXITCODE"}
}
if (!$Production) {
    Invoke-ReviewCMake -S $Root -B "$work/prod" -G 'Visual Studio 17 2022' -A x64 -DLENS_NGX=ON -DLENS_OPTICAL=ON -DLENS_STUDIO=ON -DBUILD_TESTING=OFF
    Invoke-ReviewCMake --build "$work/prod" --target studio --config Release --parallel 1
    $Production="$work/prod/Release"
}
$Production=(Resolve-Path -LiteralPath $Production).Path
if (!(Select-String -Quiet -SimpleMatch 'BUILD_TESTING:BOOL=OFF' -LiteralPath "$Production/../CMakeCache.txt")) {
    throw 'Studio must be built with BUILD_TESTING=OFF'
}
$tests = @('adaptive','shaders','worker','recovery')
$variant=''
if ($Trial) {
    $variant="$work/variants"
    & python "$PSScriptRoot/trials.py" $Root $variant
    if ($LASTEXITCODE) {throw 'Cannot prepare trial copies'}
    $tests += 'trial-worker','trial-shaders','trial-recovery','trial-policies','trial-regression'
}
Invoke-ReviewCMake -S $PSScriptRoot -B "$work/checks" -G 'Visual Studio 17 2022' -A x64 "-DROOT:PATH=$Root" "-DPROD:PATH=$Production" "-DTRIAL:PATH=$variant"
Invoke-ReviewCMake --build "$work/checks" --config Release --parallel 1
Copy-Item -LiteralPath "$Production/lens-nvngx.dll" -Destination "$work/checks/Release"
Push-Location $work
try {
    foreach ($test in $tests) {
        & "./checks/Release/$test.exe" 2>&1 | Tee-Object -FilePath "$test.txt"
        if ($LASTEXITCODE) {throw "$test failed"}
    }
    & python "$PSScriptRoot/blue.py" $Root "$work/blue" 2>&1 | Tee-Object -FilePath blue.txt
    if ($LASTEXITCODE) {throw 'Blue test failed'}
    $checks = @($work)
    if ($Trial) { $checks += '--trial' }
    & python "$PSScriptRoot/check.py" @checks
    if ($LASTEXITCODE) {throw 'The observed results differ from the review'}
} finally { Pop-Location }
