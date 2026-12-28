#requires -Version 7.4
# Recompute the delay from the matched QPC values. Each path is one run.
[CmdletBinding()]
param([Parameter(Mandatory)][string[]]$Path)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
function Get-OrbitMedian([double[]]$Values) {
    [Array]::Sort($Values)
    $k=[int][Math]::Floor($Values.Length/2)
    [Math]::Round(($Values[$k]+$Values[$Values.Length-1-$k])/2,3)
}
foreach($file in $Path) {
    $rows=@(Import-Csv -LiteralPath $file)
    if (!$rows.Count) {throw "Empty Orbit trace $file"}
    $first=$rows[0]
    $hz=[long]$first.frequency
    # Original traces used Present(1) and predate the optional split times.
    $explicit=$null -ne $first.PSObject.Properties['syncInterval']
    $sync=if ($explicit) {[int]$first.syncInterval} else {1}
    $hasCap=$null -ne $first.PSObject.Properties['fpsCap']
    $cap=if ($hasCap) {[int]$first.fpsCap} else {0}
    $split=$explicit -and $first.version -ne '1.3'
    $invariant=[Globalization.CultureInfo]::InvariantCulture
    if ($sync -notin 1,2) {throw "Invalid Orbit sync interval $file"}
    if ($cap -notin 0,30) {throw "Invalid Orbit cap $file"}
    if ($hz -le 0 -or $first.producer -notin 'legacy','paced' -or
        $first.input -notin 'windows','async','direct','depth','decoupled','decoupled-windows') {throw "Invalid Orbit configuration $file"}
    $deltas=[Collections.Generic.List[double]]::new()
    $gpu=[Collections.Generic.List[double]]::new()
    $toAcquire=[Collections.Generic.List[double]]::new()
    $afterAcquire=[Collections.Generic.List[double]]::new()
    $capture=[Collections.Generic.List[double]]::new()
    $correctionAges=[Collections.Generic.List[double]]::new()
    $detached=$first.input -in 'decoupled','decoupled-windows'
    $evaluations=0
    $below=0
    $missed=0
    [long]$sent=0
    [long]$received=0
    [long]$start=0
    $code=0
    $block=0
    $lengths=@()
    $counts=@()
    foreach ($row in $rows) {
        $id=[int]$row.marker
        if (($explicit -and [int]$row.syncInterval -ne $sync) -or
            ($hasCap -and [int]$row.fpsCap -ne $cap) -or
            $row.version -ne $first.version -or $row.producer -ne $first.producer -or
            $row.input -ne $first.input -or [long]$row.frequency -ne $hz -or
            $id -lt 1 -or $id -gt 65535 -or [long]$row.sourceQpc -le $sent -or
            [long]$row.lensQpc -le $received -or [long]$row.lensQpc -lt [long]$row.sourceQpc) {
            throw "Inconsistent frame at marker $id in $file"
        }
        if ([int]$row.block -ne $block) {
            if ([int]$row.block -ne $block+1) {throw "Invalid block sequence $file"}
            if ($block) { $lengths+=($received-$start)/$hz }
            $start=[long]$row.lensQpc
            $block++
            $counts+=0
        } else {
            $gap=($id-$code+65535)%65535
            if ($gap -lt 1 -or $gap -gt 32767) {throw "Out-of-order marker $id in $file"}
            $missed+=($gap-1)
        }
        $code=$id
        $counts[$block-1]++
        if ($detached) {
            if ($row.evaluations -notin '0','1' -or $row.corrected -notin '0','1') {
                throw "Invalid neural counters at marker $id in $file"
            }
            $evaluations+=[int]$row.evaluations
            if ($row.corrected -eq '1') {
                $age=[double]::Parse($row.correctionAgeMs,$invariant)
                if (![double]::IsFinite($age) -or $age -le 0 -or $age -gt 150) {
                    throw "Invalid correction age at marker $id in $file"
                }
                $correctionAges.Add($age)
            }
        }
        $sent=[long]$row.sourceQpc
        $received=[long]$row.lensQpc
        $ms=1000.0*($received-$sent)/$hz
        $deltas.Add($ms)
        if ($ms -lt 20) { $below++ }
        # These signed values share the same frame stamp. Subtract on
        # each row so even a future WGC timestamp cancels out. The
        # producer publishes before Present, so allow a signed residual.
        if ($split) {
            $post=[double]::Parse($row.afterAcquireMs,$invariant)
            $poll=[double]::Parse($row.captureMs,$invariant)
            if (![double]::IsFinite($poll) -or $poll -lt 0) {throw "Invalid capture duration $file"}
            $capture.Add($poll)
        } else {
            $post=[double]::Parse($row.ageMs,$invariant)-[double]::Parse($row.acquireMs,$invariant)
        }
        if (![double]::IsFinite($post) -or $post -lt 0) {throw "Invalid processing duration $file"}
        $afterAcquire.Add($post)
        $toAcquire.Add($ms-$post)
        $cost=[double]::Parse($row.gpuMs,$invariant)
        if (![double]::IsFinite($cost) -or $cost -lt 0) {throw "Invalid GPU duration $file"}
        $gpu.Add($cost)
    }
    $lengths+=($received-$start)/$hz
    $short=($counts -ne 180).Count -eq 0
    if ($block -ne 3 -or ($lengths -le 0).Count -or (!$short -and ($lengths -lt 60).Count)) {
        throw "Expected three 180-frame or three 60-second blocks in $file"
    }
    $deltas.Sort()
    $n=$rows.Count
    if ($detached -and (!$correctionAges.Count -or !$evaluations)) {throw "No neural corrections in $file"}
    [pscustomobject]@{
        Version=$first.version
        Producer=$first.producer
        Input=$first.input
        SyncInterval=$sync
        FpsCap=$cap
        Frames=$n
        Duration=[Math]::Round(($lengths | Measure-Object -Sum).Sum,2)
        DistinctFPS=[Math]::Round(($n-3)/($lengths | Measure-Object -Sum).Sum,2)
        Median=Get-OrbitMedian $deltas.ToArray()
        P95=[Math]::Round($deltas[[Math]::Ceiling(.95*$n)-1],3)
        Under20=$below
        Skipped=$missed
        ToAcquireMedian=Get-OrbitMedian $toAcquire.ToArray()
        CaptureMedian=if ($split) {Get-OrbitMedian $capture.ToArray()}
        AfterAcquireMedian=Get-OrbitMedian $afterAcquire.ToArray()
        GpuMedian=Get-OrbitMedian $gpu.ToArray()
        Evaluations=if ($detached) {$evaluations}
        Corrected=if ($detached) {$correctionAges.Count}
        CorrectionAgeMedian=if ($detached) {Get-OrbitMedian $correctionAges.ToArray()}
    }
}
