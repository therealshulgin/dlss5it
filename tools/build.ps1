param(
    [ValidateSet('Debug', 'Release')] [string]$Config = 'Release',
    [switch]$WithoutNgx,
    [switch]$GpuTests,
    [switch]$Studio,
    [switch]$DlssG,
    [switch]$Fsr,
    [switch]$Optical,
    [switch]$ReShade,
    [switch]$Vulkan,
    [switch]$LocalFG
)
$ErrorActionPreference = 'Stop'
if (!$PSBoundParameters.ContainsKey('Fsr')) { $Fsr = $Studio }
if ($Studio -and $WithoutNgx) { throw 'Studio requires NGX. Remove -WithoutNgx.' }
if ($DlssG -and $WithoutNgx) { throw 'DLSS-G requires NGX. Remove -WithoutNgx.' }
if ($Fsr -and $WithoutNgx) { throw 'FSR frame generation requires the Live engine. Remove -WithoutNgx.' }
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$vswhere = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'MSVC x64 tools not found' }
$bin = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin'
$cmake = Join-Path $bin 'cmake.exe'
$ctest = Join-Path $bin 'ctest.exe'
$ngx = if ($WithoutNgx) { 'OFF' } else { 'ON' }
$build = Join-Path $root "build/$Config-$ngx"
if ($Studio) { & (Join-Path $PSScriptRoot 'get-imgui.ps1') }
if ($DlssG) { & (Join-Path $PSScriptRoot 'get-streamline.ps1') }
if ($Fsr) {
    try { & (Join-Path $PSScriptRoot 'get-fsr.ps1') }
    catch {
        throw ('FSR staging failed. Run tools/get-fsr.ps1 to verify the SDK or pass -Fsr:$false to build without FSR. ' + $_.Exception.Message)
    }
}
if ($Optical) { & (Join-Path $PSScriptRoot 'get-nvof.ps1') }
if ($ReShade) { & (Join-Path $PSScriptRoot 'get-reshade-sdk.ps1') }
if ($Vulkan) { & (Join-Path $PSScriptRoot 'get-vulkan.ps1') }
$vk = if ($Vulkan) { 'ON' } else { 'OFF' }
$game = if ($ReShade) { 'ON' } else { 'OFF' }
$flow = if ($Optical) { 'ON' } else { 'OFF' }
$interactive = if ($Studio) { 'ON' } else { 'OFF' }
$fg = if ($DlssG) { 'ON' } else { 'OFF' }
$amd = if ($Fsr) { 'ON' } else { 'OFF' }
$localGenerator = if ($LocalFG) { 'ON' } else { 'OFF' }
$features = @(
    "-DLENS_NGX=$ngx", "-DLENS_STUDIO=$interactive", "-DLENS_OPTICAL=$flow",
    "-DLENS_RESHADE=$game", "-DLENS_VULKAN=$vk", "-DLENS_DLSSG=$fg",
    "-DLENS_FSR=$amd", "-DLENS_LOCAL_FG=$localGenerator"
)
& $cmake -S $root -B $build -G 'Visual Studio 17 2022' -A x64 @features
if ($LASTEXITCODE) { throw 'Configure failed' }
& $cmake --build $build --config $Config --parallel 1
if ($LASTEXITCODE) { throw 'Build failed' }
$filter = if (-not $GpuTests) { @('-LE','gpu') } else { @() }
& $ctest --test-dir $build -C $Config --output-on-failure @filter
if ($LASTEXITCODE) { throw 'Tests failed' }
Write-Output "Ready: $build\$Config\lens-bench.exe"
if ($Studio) { Write-Output "Ready: $build\$Config\DLSS5IT.exe" }
if ($ReShade) { Write-Output "Ready: $build\$Config\DLSS5IT-Game.addon64" }
