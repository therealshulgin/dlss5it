# Group only repeated --game-benchmark runs of the same API and presentation settings.
[CmdletBinding()]
param([Parameter(Mandatory,Position=0)] [string[]] $Path)
$ErrorActionPreference='Stop'
$cases=[ordered]@{}
$files=@{}
foreach ($file in $Path) {
    $resolved=(Resolve-Path -LiteralPath $file).Path
    if ($files.ContainsKey($resolved)) { throw "Duplicate trace $file" }
    $files[$resolved]=$true
    $runs=Import-Csv -LiteralPath $resolved | Group-Object mode,input,width,height
    if ($runs.Count -ne 4) { throw "Incomplete benchmark in $file" }
    foreach ($run in $runs) {
        $rows=$run.Group
        $first=$rows[0]
        $last=$rows[-1]
        $hz=[long]$first.frequency
        if ($rows.Count -ne 180 -or $hz -le 0 -or $first.mode -notin 'tracked','borderless' -or
            $first.input -notin 'GPU','Windows') { throw "Invalid benchmark stage $($run.Name) in $file" }
        if (!$cases.Contains($run.Name)) {
            $cases[$run.Name]=[pscustomobject]@{
                Mode=$first.mode
                Size="$($first.width)x$($first.height)"
                Input=$first.input
                Latency=[Collections.Generic.List[double]]::new()
                Seconds=0.0
                Runs=0
            }
        }
        $case=$cases[$run.Name]
        $previous=0
        $tick=0L
        foreach ($row in $rows) {
            $delta=([long]$row.lensQpc-[long]$row.gameQpc)*1000.0/$hz
            if ([int]$row.marker -le $previous -or [long]$row.lensQpc -le $tick -or
                [long]$row.frequency -ne $hz -or $delta -lt 0 -or
                [Math]::Abs($delta-[double]$row.deltaMs) -gt 0.001) {
                throw "Inconsistent frame $($row.marker) in $file"
            }
            $case.Latency.Add($delta)
            $previous=[int]$row.marker
            $tick=[long]$row.lensQpc
        }
        $case.Runs++
        $case.Seconds+=([long]$last.lensQpc-[long]$first.lensQpc)/[double]$hz
    }
}
if ($cases.Count -ne 4) { throw 'Incompatible display sizes or stages' }
foreach ($case in $cases.Values) {
    $ms=$case.Latency
    $ms.Sort()
    $n=$ms.Count
    [pscustomobject]@{
        Mode=$case.Mode
        Size=$case.Size
        Input=$case.Input
        Frames=$n
        FPS=[Math]::Round(($n-$case.Runs)/$case.Seconds,2)
        MedianMs=[Math]::Round(($ms[$n/2-1]+$ms[$n/2])/2,2)
        P95Ms=[Math]::Round($ms[[int][Math]::Ceiling(0.95*$n)-1],2)
        Under20Ms=$ms.Where({$_ -lt 20}).Count
    }
}
