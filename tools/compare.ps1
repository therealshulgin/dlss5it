# Export one local experiment as a self-contained HTML file. Never replace an existing report.
param(
    [Parameter(Mandatory)] [string]$Run,
    [Parameter(Mandatory)] [string]$Out
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath $Run).ProviderPath
$destination = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)
if (Test-Path -LiteralPath $destination) { throw 'Output already exists. Choose a new -Out path.' }
$template = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'compare.html'))
$marker = '/*__DLSS5IT_RUN__*/'
if (-not $template.Contains($marker)) { throw 'Missing HTML data marker.' }

# Only embed numeric columns and fixed series names. No paths or free text from the CSV.
function Read-Metric([string]$Text) {
    $number = 0.0
    if ([double]::TryParse($Text, [Globalization.NumberStyles]::Float,
            [Globalization.CultureInfo]::InvariantCulture, [ref]$number) -and
            -not [double]::IsInfinity($number) -and -not [double]::IsNaN($number)) {
        return $number
    }
}

$metrics = @{}
$csv = Join-Path $root 'mesures.csv'
if (Test-Path -LiteralPath $csv -PathType Leaf) {
    foreach ($row in Import-Csv -LiteralPath $csv -Delimiter ',') {
        if ($row.series -notmatch '^T[1-4]$' -or $row.pass -notmatch '^[0-9]+$') { continue }
        $metrics["$($row.series)-$([int]$row.pass)"] = @{
            gpu = Read-Metric $row.gpu_ms
            source = Read-Metric $row.mae_source
            previous = Read-Metric $row.mae_previous
            clipped = Read-Metric $row.clipped_fraction
        }
    }
}

# Store the original (index 0) and each distinct PNG only once, including repeated T1 frames.
$images = [Collections.Generic.List[string]]::new()
$indices = @{}
$sha = [Security.Cryptography.SHA256]::Create()
function Add-RunImage([string]$Filename) {
    $bytes = [IO.File]::ReadAllBytes($Filename)
    if ($bytes.Length -lt 24 -or [BitConverter]::ToString($bytes, 0, 8) -ne '89-50-4E-47-0D-0A-1A-0A') {
        throw "Expected PNG: $Filename"
    }
    $hash = [BitConverter]::ToString($sha.ComputeHash($bytes))
    if (-not $indices.ContainsKey($hash)) {
        $indices[$hash] = $images.Count
        $images.Add([Convert]::ToBase64String($bytes))
    }
    return $indices[$hash]
}

$series = [ordered]@{}
try {
    $original = Add-RunImage (Join-Path $root 'source.png')
    foreach ($name in 'T1', 'T2', 'T3', 'T4') {
        $dir = Join-Path $root $name
        if (-not (Test-Path -LiteralPath $dir -PathType Container)) { continue }
        $passes = @{}
        foreach ($png in Get-ChildItem -LiteralPath $dir -Filter 'pass-*.png' -File) {
            if ($png.Name -match '^pass-([0-9]+)\.png$') {
                $n = [int]$Matches[1]
                if ($passes.ContainsKey($n)) { throw "Duplicate pass $n in $name." }
                $passes[$n] = $png.FullName
            }
        }
        if ($passes.Count -eq 0) { continue }
        $frames = [Collections.Generic.List[object]]::new()
        if (-not $passes.ContainsKey(0)) { $frames.Add(@{ image = $original }) }
        foreach ($n in ($passes.Keys | Sort-Object)) {
            if ($n -ne $frames.Count) { throw "Missing pass $($frames.Count) in $name." }
            $frames.Add(@{ image = Add-RunImage $passes[$n]; measures = $metrics["$name-$n"] })
        }
        $series[$name] = $frames
    }
} finally {
    $sha.Dispose()
}
if ($series.Count -eq 0) { throw 'No pass PNGs in T1, T2, T3 or T4.' }
$json = ConvertTo-Json -InputObject @{ images = $images; series = $series } -Depth 7 -Compress
$file = [IO.File]::Open($destination, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write)
try {
    $writer = [IO.StreamWriter]::new($file, [Text.UTF8Encoding]::new($false))
    try { $writer.Write($template.Replace($marker, $json)) }
    finally { $writer.Dispose() }
} finally {
    $file.Dispose()
}
Write-Output "HTML: $destination ($($series.Count) series, $($images.Count) unique PNGs)"
