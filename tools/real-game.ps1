#requires -Version 7.4
# Measure an already running game with DLSS5IT's visible window tracker.
# Does not launch, configure, send commands to, or install anything in the game.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateRange(1,2147483647)][int]$GamePid,
    [ValidateSet('off','33','50','67','100','depth','half','decoupled','budget')][string[]]$Phases=@('off','50','67','100'),
    [ValidateRange(5,120)][int]$Seconds=15,
    [string]$App="$PSScriptRoot/../build/1.4-Tests/Release/DLSS5IT.exe"
)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/..").Path
$binary=(Resolve-Path -LiteralPath $App).Path
$game=Get-Process -Id $GamePid
$window=$game.MainWindowHandle
if (!$window) {throw 'Expected a game process with a visible main window'}
if (Get-Process -Name DLSS5IT -ErrorAction SilentlyContinue) {throw 'Close the existing DLSS5IT window before measuring'}
$plan=($Phases -join ',').ToLowerInvariant()
if (!$Phases.Count -or $Phases.Count -gt 20 -or $plan.Length -gt 127) {throw 'Invalid phase count or length'}
$envs=@{
    DLSS5IT_TEST_HWND="$window"
    DLSS5IT_TEST_PID="$GamePid"
    DLSS5IT_TEST_SECONDS="$Seconds"
    DLSS5IT_TEST_PHASES=$plan
}
$run=Join-Path $root ('runs/wgc-game-'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
$null=New-Item -ItemType Directory -Path $run
$log=Join-Path $root 'local/ui-test.log'
$before=[DateTime]::UtcNow
Write-Host "Measuring $plan for $Seconds seconds each. Ctrl+Alt+X stops tracking."
$test=Start-Process -FilePath $binary -ArgumentList '--wgc-game-test' -Environment $envs -PassThru -WindowStyle Hidden -WorkingDirectory $root
if (!$test.WaitForExit(1000*(30+($Seconds+45)*$Phases.Count))) {
    throw 'Test timed out. Use Ctrl+Alt+X to stop DLSS5IT.'
}
if (!(Test-Path -LiteralPath $log) -or (Get-Item -LiteralPath $log).LastWriteTimeUtc -lt $before) {
    throw 'No new log. Use a test build with LENS_STUDIO and BUILD_TESTING enabled.'
}
Copy-Item -LiteralPath $log -Destination "$run/measurements.log"
$lines=@(Get-Content "$run/measurements.log")
if ($test.ExitCode -or $lines[-1] -ne 'OK') {throw "Incomplete test in $run. $($lines[-1])"}
$paths=@(foreach ($line in $lines) {
    if ($line -match ' file=(live-[0-9]+-[0-9]+\.csv)$') {Join-Path $root "local/diagnostics/$($Matches[1])"}
})
if ($paths.Count -ne $Phases.Count) {throw "Incomplete phase list in $run"}
Write-Host "$run/measurements.log"
& "$PSScriptRoot/report-real-game.ps1" -Path $paths
