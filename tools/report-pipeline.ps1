# Summarize only the 1080p one-pass fixture from --pipeline-test.
# Use the 12 CSVs from each complete run. Pool individual frames, not medians.
[CmdletBinding()]
param([Parameter(Mandatory)][string[]]$Log)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$folder = Join-Path $PSScriptRoot '../local/diagnostics'
$seen = @{}
$groups = [ordered]@{}
foreach ($path in $Log) {
    $parts = @{}
    $lines = Get-Content -LiteralPath $path
    if ($lines[-1] -ne 'OK') { throw "Incomplete run in $path" }
    foreach ($line in $lines) {
        if ($line -notmatch '^Pipeline (direct|windows) (sync|async) n=100 .* csv=(live-\d+-\d+\.csv)$') { continue }
        $mode,$queue,$file = $Matches[1],$Matches[2],$Matches[3]
        $key = "$mode $queue"
        if ($seen.ContainsKey($file)) { throw "Duplicate sample $file" }
        $seen[$file] = $true
        $parts[$key] = 1 + [int]$parts[$key]
        $rows = @(Import-Csv -LiteralPath (Join-Path $folder $file))
        if ($rows.Count -ne 100) { throw "Invalid sample size in $file" }
        if (!$groups.Contains($key)) { $groups[$key] = [Collections.Generic.List[object]]::new() }
        foreach ($row in $rows) {
            if ($row.input -ne $(if ($mode -eq 'direct') {'shared'} else {'windows'}) -or
                $row.async -ne [string][int]($queue -eq 'async') -or
                $row.source_w -ne '1920' -or $row.source_h -ne '1080' -or
                $row.render_w -ne '1920' -or $row.render_h -ne '1080' -or
                $row.passes -ne '1' -or $row.evaluations -ne '1' -or $row.generated -ne '0' -or
                $row.distinct -ne '1' -or $row.frozen -ne '0' -or $row.presented -ne '1' -or
                $row.estimated_depth -ne '0' -or $row.loop -ne '0' -or
                [bool]$row.shared_age_before_present_ms -ne ($mode -eq 'direct')) {
                throw "Unexpected frame in $file"
            }
            $groups[$key].Add($row)
        }
    }
    if ($parts.Count -ne 4 -or ($parts.Values | Where-Object { $_ -ne 3 })) { throw "Unbalanced run in $path" }
}

function Get-SampleSummary([object[]]$Rows,[string]$Column) {
    [double[]]$values = foreach ($row in $Rows) {
        $v = [double]::Parse($row.$Column,[Globalization.CultureInfo]::InvariantCulture)
        if (![double]::IsFinite($v) -or $v -lt 0) { throw "Invalid $Column" }
        $v
    }
    [Array]::Sort($values)
    $n = $values.Length
    $mid = [Math]::Floor($n/2)
    [pscustomobject]@{
        Median = [Math]::Round(($values[$mid]+$values[$n-1-$mid])/2,3)
        P95 = [Math]::Round($values[[Math]::Ceiling(.95*$n)-1],3)
        Under20 = @($values | Where-Object { $_ -lt 20 }).Count
    }
}
foreach ($key in $groups.Keys) {
    $rows = $groups[$key].ToArray()
    $after = Get-SampleSummary $rows after_acquire_ms
    $age = if ($key.StartsWith('direct')) { Get-SampleSummary $rows shared_age_before_present_ms }
    [pscustomobject]@{
        Mode = $key
        N = $rows.Count
        AfterMs = $after.Median
        AfterP95 = $after.P95
        Under20 = $after.Under20
        FenceMs = (Get-SampleSummary $rows cpu_fence_ms).Median
        GpuMs = (Get-SampleSummary $rows gpu_ms).Median
        AgeMs = if ($age) { $age.Median }
        AgeP95 = if ($age) { $age.P95 }
        AgeUnder20 = if ($age) { $age.Under20 }
        Dropped = ($rows | Measure-Object dropped -Sum).Sum
    }
}
