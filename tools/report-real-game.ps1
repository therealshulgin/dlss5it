#requires -Version 7.4
# One timing::save CSV per Windows capture block. DistinctFPS measures
# arrivals at DLSS5IT. AfterAcquire stops immediately before Present.
[CmdletBinding()]
param([Parameter(Mandatory)][string[]]$Path)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'

function Get-FrameTiming([object[]]$Frames,[string]$Column) {
    $below=0
    [double[]]$values = @(foreach ($f in $Frames) {
        if ($Column -eq 'nr_ms' -and $f.evaluations -eq '0') {continue}
        if ([string]::IsNullOrWhiteSpace($f.$Column)) {continue}
        $v=[double]::Parse($f.$Column,[Globalization.CultureInfo]::InvariantCulture)
        if (![double]::IsFinite($v) -or $v -lt 0) {continue}
        if ($v -lt 20) {++$below}
        $v
    })
    [Array]::Sort($values)
    $n=$values.Length
    $i=[int][Math]::Floor($n/2)
    [pscustomobject]@{
        N=$n
        P50=if ($n) {[Math]::Round(($values[$i]+$values[$n-1-$i])/2,3)}
        P95=if ($n) {[Math]::Round($values[[Math]::Ceiling(.95*$n)-1],3)}
        Under20=$below
    }
}

foreach ($file in $Path) {
    $rows=@(Import-Csv -LiteralPath $file)
    if ($rows.Count -lt 2) {throw "Need two or more frames in $file"}
    $first=$rows[0]
    $hasDetached=$null -ne $first.PSObject.Properties['decoupled']
    $detached=$hasDetached -and $first.decoupled -eq '1'
    foreach ($key in 'source_w','source_h','render_w','render_h') {
        if ($first.$key -notmatch '^[1-9][0-9]*$') {throw "Invalid $key in $file"}
    }
    if ($first.passes -notmatch '^[0-9]+$') {throw "Missing pass count in $file"}
    $index=$fresh=$neural=$submitted=$dropped=$reused=0L
    $elapsed=0.0
    $eligible=@(foreach ($row in $rows) {
        ++$index
        if ($hasDetached -and ($row.decoupled -ne $first.decoupled -or $row.decoupled -notin '0','1' -or
            $row.corrected -notin '0','1' -or $row.cancelled_generated -notmatch '^\d+$' -or
            ($row.corrected -eq '1' -and (!$detached -or [string]::IsNullOrWhiteSpace($row.correction_age_ms))))) {
            throw "Inconsistent neural mode at row $index"
        }
        if ($row.input -ne 'windows' -or $row.source_w -ne $first.source_w -or
            $row.source_h -ne $first.source_h -or $row.render_w -ne $first.render_w -or
            $row.render_h -ne $first.render_h -or $row.passes -ne $first.passes -or
            $row.async -ne $first.async -or $row.estimated_depth -ne $first.estimated_depth -or
            $row.loop -ne $first.loop) {throw "Expected one fixed WGC configuration in $file at row $index"}
        $t=[double]::Parse($row.elapsed_ms,[Globalization.CultureInfo]::InvariantCulture)
        if ([long]$row.row -ne $index -or ![double]::IsFinite($t) -or
            $t -lt $elapsed -or ($index -eq 1 -and $t -ne 0)) {throw "Invalid timeline in $file at row $index"}
        $elapsed=$t
        if ($row.distinct -notin '0','1' -or $row.frozen -notin '0','1' -or $row.presented -notin '0','1' -or
            $row.reused -notin '0','1' -or $row.loop -notin '0','1' -or $row.async -notin '0','1' -or
            $row.estimated_depth -notin '0','1' -or
            $row.evaluations -notmatch '^\d+$' -or $row.generated -notmatch '^\d+$' -or
            $row.dropped -notmatch '^\d+$') {throw "Invalid counters in $file at row $index"}
        # Count events after the first completion, as in timing::Report.
        if ($index -gt 1) {
            $fresh+=[int]$row.distinct
            $neural+=[int]([int]$row.evaluations -gt 0)
            $submitted+=[int]$row.presented+[int]$row.generated
        }
        $dropped+=[long]$row.dropped
        $reused+=[long]$row.reused
        if ($row.distinct -eq '1' -and $row.frozen -eq '0' -and $row.presented -eq '1') {$row}
    })
    if ($elapsed -le 0) {throw "No elapsed time in $file"}
    $after=Get-FrameTiming $eligible after_acquire_ms
    $gpu=Get-FrameTiming $eligible gpu_ms
    $nr=Get-FrameTiming $eligible nr_ms
    $present=Get-FrameTiming $eligible present_ms
    $freshTimes=Get-FrameTiming @($eligible | Where-Object evaluations -gt 0) after_acquire_ms
    $reuseTimes=Get-FrameTiming @($eligible | Where-Object reused -eq 1) after_acquire_ms
    if ($detached) {
        $ages=Get-FrameTiming @($eligible | Where-Object corrected -eq 1) correction_age_ms
    }
    [pscustomobject]@{
        File=Split-Path -Leaf $file
        Input=$first.input
        Mode=if ($first.passes -eq '0') {'Bypass'} else {"NR x$($first.passes)"}
        Source="$($first.source_w)x$($first.source_h)"
        Render="$($first.render_w)x$($first.render_h)"
        ScalePct=if ($first.passes -ne '0') {[Math]::Round(100.0*$first.render_w/$first.source_w,2)}
        Async=$first.async -eq '1'
        Depth=$first.estimated_depth -eq '1'
        Decoupled=$detached
        Corrected=if ($detached) {$ages.N}
        CorrectionAgeP50=if ($detached) {$ages.P50}
        CorrectionAgeP95=if ($detached) {$ages.P95}
        Generated=($rows | Measure-Object generated -Sum).Sum
        Cancelled=if ($hasDetached) {($rows | Measure-Object cancelled_generated -Sum).Sum}
        Frames=$rows.Count
        Samples=$after.N
        Seconds=[Math]::Round($elapsed/1000,3)
        DistinctFPS=[Math]::Round(1000*$fresh/$elapsed,2)
        NeuralFPS=[Math]::Round(1000*$neural/$elapsed,2)
        SubmitFPS=[Math]::Round(1000*$submitted/$elapsed,2)
        Dropped=$dropped
        Reused=$reused
        EvaluatedAfterP50=$freshTimes.P50
        EvaluatedAfterP95=$freshTimes.P95
        ReusedAfterP50=$reuseTimes.P50
        ReusedAfterP95=$reuseTimes.P95
        GpuP50=$gpu.P50
        GpuP95=$gpu.P95
        AfterAcquireP50=$after.P50
        AfterAcquireP95=$after.P95
        Under20=$after.Under20
        Under20Pct=if ($after.N) {[Math]::Round(100.0*$after.Under20/$after.N,2)}
        NrP50=$nr.P50
        NrP95=$nr.P95
        PresentP50=$present.P50
        PresentP95=$present.P95
    }
}
