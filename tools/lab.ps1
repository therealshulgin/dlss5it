# Run the selected local model and create a private, reproducible experiment.
[CmdletBinding(DefaultParameterSetName='Generated')]
param(
    [Parameter(ParameterSetName='Generated')] [ValidateSet('lake','canal','chart')] [string]$Scene = 'canal',
    [Parameter(ParameterSetName='Png',Mandatory)] [string]$Png,
    [ValidateRange(1,100)] [int]$Passes = 10,
    [ValidateSet('T1','T2','T3','T4','all')] [string]$Series = 'all',
    [ValidateRange(-10,10)] [double]$Intensity = 1,
    [ValidateRange(-10,10)] [double]$Tone = 1,
    [ValidateRange(-10,10)] [double]$Structure = 1,
    [ValidateRange(0,2)] [int]$Style = 0,
    [ValidateRange(0,1)] [int]$Mask = 1,
    [string]$Model = (Join-Path $PSScriptRoot '..\local\model\nvngx_dlssnr.dll'),
    [switch]$NoHtml
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$bench = Join-Path $root 'build\Release-ON\Release\lens-bench.exe'
if (-not (Test-Path -LiteralPath $bench)) { throw 'Build the Release configuration with NGX first.' }
$nativeSource = if ($Png) { '--input'; (Resolve-Path -LiteralPath $Png).Path } else { '--scene'; $Scene.ToLowerInvariant() }
$Series = if ($Series -eq 'all') { 'all' } else { $Series.ToUpperInvariant() }
$folder = Join-Path $root ('runs/lab-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff') + '-' + $PID)
$inv = [Globalization.CultureInfo]::InvariantCulture
$options = @('--model', (Resolve-Path -LiteralPath $Model).Path, '--out', $folder, '--passes', $Passes,
    '--series', $Series, '--intensity', $Intensity.ToString($inv), '--tone', $Tone.ToString($inv),
    '--structure', $Structure.ToString($inv), '--style', $Style, '--mask', $Mask)
$revision = 'unknown'
if ((Test-Path -LiteralPath (Join-Path $root '.git')) -and (Get-Command git -ErrorAction SilentlyContinue)) {
    $revision = git -C $root rev-parse HEAD
    if (git -C $root status --porcelain --untracked-files=normal) { $revision += '-dirty' }
}
& $bench @nativeSource @options
$code = $LASTEXITCODE
$log = Join-Path $folder 'run.log'
if (-not (Test-Path -LiteralPath $log)) { throw "No log created. Exit $code." }
$rows = @()
if (Test-Path -LiteralPath "$folder/mesures.csv") { $rows = @(Import-Csv -LiteralPath "$folder/mesures.csv") }
$expected = if ($Series -eq 'all') { 4 * $Passes } else { $Passes }
$complete = $code -eq 0 -and $rows.Count -eq $expected -and (Get-Content $log -Tail 1) -eq 'Completed'
$sourceHash = if (Test-Path -LiteralPath "$folder/source.png") { (Get-FileHash "$folder/source.png").Hash }
$signature = (Select-String -LiteralPath $log -Pattern 'Authenticode (.+)$' | Select-Object -First 1)
$manifest = [ordered]@{
    revision = $revision; executable_sha256 = (Get-FileHash $bench).Hash
    host_sha256 = (Get-FileHash (Join-Path (Split-Path $bench) 'lens-nvngx.dll')).Hash
    model_sha256 = (Get-FileHash -LiteralPath $Model).Hash
    authenticode = if ($signature) { $signature.Matches[0].Groups[1].Value }
    source_sha256 = $sourceHash; rgba = 'SDR float16'; depth = 0.5; motion = 0
    gpu = (Select-String -LiteralPath $log -SimpleMatch ' | LUID ' | Select-Object -First 1).Line
    source = (Select-String -LiteralPath $log -Pattern '^source=' | Select-Object -First 1).Line
    series = $Series; passes = $Passes; intensity = $Intensity; tone = $Tone; structure = $Structure
    style = $Style; mask = $Mask; completed_evaluations = $rows.Count; exit_code = $code; complete = $complete
}
$manifest | ConvertTo-Json | Set-Content -LiteralPath "$folder/manifest.json" -Encoding utf8
if (-not $complete) { throw "Incomplete experiment. Check $log" }
if (-not $NoHtml) {
    & (Join-Path $PSScriptRoot 'compare.ps1') -Run $folder -Out "$folder/comparaison.html"
}
