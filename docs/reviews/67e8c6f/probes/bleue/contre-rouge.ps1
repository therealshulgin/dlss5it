param([switch]$VariantsOnly)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../../../../..").Path
$source=Join-Path $PSScriptRoot '../rouge'
$scratch=Join-Path $root 'build/review-contre-rouge14'
$null=New-Item -ItemType Directory -Force $scratch
$script=Get-Content -LiteralPath "$source/replay.ps1" -Raw
$script=$script.Replace('$PSScriptRoot/../../../../..','$PSScriptRoot/../..').Replace('build/review-rouge14','build/review-contre-rouge14')
if (!$VariantsOnly) {
    Copy-Item -LiteralPath "$source/probe.cpp" -Destination $scratch
    Set-Content -LiteralPath "$scratch/replay.ps1" -Value $script
    & "$scratch/replay.ps1"
}
# Move the pause gate to the Nth accepted intermediate on the pair under test.
$script=$script.Replace('polls{}, refused{}','holdAt{}, polls{}, refused{}')
$script=$script.Replace('while (pauseIntermediate &&','while (pauseIntermediate && intermediateOk>=holdAt &&')
$script=$script.Replace('if (pauseIntermediate) throw','if (pauseIntermediate && intermediateOk>=holdAt) throw')
$script=$script.Replace('probe.cpp','variants.cpp').Replace('probe.exe','variants.exe')
$reference=Get-Content -LiteralPath "$source/probe.cpp" -Raw
$common=$reference.Substring(0,$reference.IndexOf('void pendingTarget('))
Set-Content -LiteralPath "$scratch/variants.cpp" -Value ($common+(Get-Content -LiteralPath "$PSScriptRoot/contre-rouge.cpp" -Raw))
Set-Content -LiteralPath "$scratch/variants.ps1" -Value $script
& "$scratch/variants.ps1"
