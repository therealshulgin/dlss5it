# Private, offline RTX 30 trial. Requires the exact R2 kit and both Release builds.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem

$repo = Split-Path -Parent $PSScriptRoot
$build = Join-Path $repo 'build'
$base = Join-Path $build 'DLSS5IT-FG-RTX30-SM86-R2.zip'
$update = Join-Path $build 'DLSS5IT-6x-R3-update.zip'
$full = Join-Path $build 'DLSS5IT-6x-R3-SM86.zip'
foreach ($path in $update, $full) {
    if (Test-Path -LiteralPath $path) { throw "Output already exists: $path" }
}
foreach ($dir in 'FG-Local', 'FG-Tests') {
    $cache = Get-Content -LiteralPath (Join-Path $build "$dir/CMakeCache.txt")
    $testing = if ($dir -eq 'FG-Local') { 'OFF' } else { 'ON' }
    if ($cache -notcontains 'LENS_DLSSG:BOOL=ON' -or $cache -notcontains "BUILD_TESTING:BOOL=$testing") {
        throw "Expected LENS_DLSSG=ON and BUILD_TESTING=$testing in $dir"
    }
}
$release = Join-Path $build 'FG-Local/Release'
$version = (Get-Item -LiteralPath (Join-Path $release 'DLSS5IT.exe')).VersionInfo.FileVersion
if (!$version -or $version -ne (Get-Item -LiteralPath (Join-Path $release 'lens-nvngx.dll')).VersionInfo.FileVersion) {
    throw 'The app and NGX adapter versions must match'
}

$changes = [ordered]@{}
foreach ($name in 'DLSS5IT.exe','lens-nvngx.dll','DLSS5IT-Source.exe','native-fg-live.exe') {
    $changes[$name] = [IO.File]::ReadAllBytes((Join-Path $release $name))
}
$changes['native-fg-tests.exe'] = [IO.File]::ReadAllBytes((Join-Path $build 'FG-Tests/Release/native-fg-tests.exe'))
$changes['LISEZ-MOI.txt'] = [IO.File]::ReadAllBytes((Join-Path $repo 'docs/kit-6x.txt'))

function Get-TrialHash([IO.Stream]$stream) {
    try { (Get-FileHash -InputStream $stream -Algorithm SHA256).Hash }
    finally { $stream.Dispose() }
}

function Write-TrialZip([string]$path, [string]$prefix, $original) {
    $temp = Join-Path $build ("trial-" + [guid]::NewGuid().ToString('N') + '.tmp')
    $expected = @{}
    if ($original) {
        # Preserve the SDK, extension, empty logs directory and license files.
        [IO.File]::Copy($base, $temp)
        $mode = [IO.Compression.ZipArchiveMode]::Update
        foreach ($entry in $original.Entries) {
            $expected[$entry.FullName] = Get-TrialHash $entry.Open()
        }
    } else {
        $mode = [IO.Compression.ZipArchiveMode]::Create
    }
    $zip = [IO.Compression.ZipFile]::Open($temp, $mode)
    try {
        foreach ($name in $changes.Keys) {
            $key = $prefix + $name
            if ($expected.ContainsKey($key)) { $zip.GetEntry($key).Delete() }
            $bytes = $changes[$name]
            $expected[$key] = Get-TrialHash ([IO.MemoryStream]::new($bytes))
            $entry = $zip.CreateEntry($key)
            $entry.LastWriteTime = [DateTimeOffset]::new(2000,1,1,0,0,0,[TimeSpan]::Zero)
            $stream = $entry.Open()
            try { $stream.Write($bytes, 0, $bytes.Length) } finally { $stream.Dispose() }
        }
    } finally { $zip.Dispose() }

    $check = [IO.Compression.ZipFile]::OpenRead($temp)
    try {
        foreach ($entry in $check.Entries) {
            $key = $entry.FullName
            if ($key -match 'nvngx_dlssnr\.dll|\.(log|dmp)$|diagnostic[^/]*\.txt$' -or
                !$expected.ContainsKey($key) -or $expected[$key] -ne (Get-TrialHash $entry.Open())) {
                throw "Unexpected or mismatched entry: $key"
            }
            $expected.Remove($key)
        }
        if ($expected.Count) { throw "Missing entries: $($expected.Keys)" }
        Write-Host "Verified $($check.Entries.Count) entries in $path"
    } finally { $check.Dispose() }
    [IO.File]::Move($temp, $path)
    Get-FileHash -LiteralPath $path -Algorithm SHA256
}

$source = [IO.Compression.ZipFile]::OpenRead($base)
try {
    if ((Get-FileHash -LiteralPath $base).Hash -ne '3F78E56D4A709DDB749E3D1157FAEC0A33BC1662C09625500CAA6F6686BE85CE') {
        throw 'Expected the original SM86 R2 package'
    }
    $ini = $source.GetEntry('SM86/dlssg_sm86.ini').Open()
    $buffer = [IO.MemoryStream]::new()
    try { $ini.CopyTo($buffer); $bytes = $buffer.ToArray() }
    finally { $ini.Dispose(); $buffer.Dispose() }
    # One ASCII byte only. Preserve the original encoding, comments and line endings.
    $matchesIni = [regex]::Matches([Text.Encoding]::ASCII.GetString($bytes), '(?m)^MaxGeneratedFrames=(1)\r?$')
    if ($matchesIni.Count -ne 1) { throw 'Unexpected R2 frame generation settings' }
    $bytes[$matchesIni[0].Groups[1].Index] = 0x35
    $changes['dlssg_sm86.ini'] = $bytes
    Write-TrialZip $update '' $null
    Write-TrialZip $full 'SM86/' $source
} finally { $source.Dispose() }
