# Summarize existing aggregate windows. No game, DLL, per-frame trace or desktop capture.
param([string]$Directory='runs/ngx-x2-1229')
$ErrorActionPreference='Stop'
function Read-Counters([string]$entry) {
    $values=@{}
    foreach ($pair in $entry.Split(' ')) {
        if ($pair -match '^(\w+)=(\S+)$') {$values[$Matches[1]]=$Matches[2]}
    }
    return $values
}
foreach ($name in 'final-jumps','final-move','final-recoil') {
    $rows=Get-Content -LiteralPath (Join-Path $Directory "$name.log")
    $slices=@($rows | Where-Object {$_ -match '^motion_slice='} | ForEach-Object {Read-Counters $_})
    $results=@($rows | Where-Object {$_ -match '^factor=2 '} | ForEach-Object {Read-Counters $_})
    if ($slices.Count -ne 6 -or $results.Count -ne 1) {throw "Unexpected sample count for $name"}
    $all=$results[0]
    $keys='exact','distinct_sets','min_diff_ge_1','above_idle_p95','fast_n','cuts'
    $sum=@{}
    foreach ($i in 1..6) {
        $s=$slices[$i-1]
        if ($s.motion_slice -ne $i) {throw 'Bad slice order'}
        foreach ($key in $keys) {
            if ($s[$key] -notmatch '^\d+$') {throw "Missing $key"}
            if ($i -gt 1) {$sum[$key]+=[int]$s[$key]}
        }
    }
    foreach ($key in 'exact','distinct_sets','min_diff_ge_1','fast_n','cuts') {
        if ($sum[$key]+[int]$slices[0][$key] -ne [int]$all[$key]) {throw "Sum mismatch for $key"}
    }
    "$name result=$($all.result) global=$($all.exact)/$($all.sent) adjacent_global=$($all.x2_adjacent_refresh_n)"
    "slices=2-6 " + (($keys | ForEach-Object {"$_=$($sum[$_])"}) -join ' ')
    "above_idle_p95_by_slice=" + (($slices[1..5] | ForEach-Object {$_.above_idle_p95}) -join ',')
    "min_diff_ge_1_by_slice=" + (($slices[1..5] | ForEach-Object {$_.min_diff_ge_1}) -join ',')
}
