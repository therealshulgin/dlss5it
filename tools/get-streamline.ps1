# Optional Windows x64 SDK for native frame generation. Run explicitly.
# Extract only the public headers, import library, license and production FG runtimes.
param(
    [switch] $Offline,
    [string] $Root = (Join-Path $PSScriptRoot '..\local\streamline-2.14.16')
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem

$Root = [IO.Path]::GetFullPath($Root)
$null = New-Item -ItemType Directory -Force -Path $Root
$archive = 'streamline-sdk-v2.14.16.zip'
$uri = "https://github.com/NVIDIA-RTX/Streamline/releases/download/v2.14.16/$archive"
$sha = '32041E51DB0CAB709A271B72A352281B690C2ABBD669A827809401A5DD23956B'
$path = Join-Path $Root $archive
if (!(Test-Path -LiteralPath $path -PathType Leaf)) {
    if ($Offline) { throw "Missing $path" }
    $tmp = "$path.$([Guid]::NewGuid()).download"
    try {
        Invoke-WebRequest -Uri $uri -OutFile $tmp
        if ((Get-FileHash -LiteralPath $tmp -Algorithm SHA256).Hash -ne $sha) {
            throw "Unexpected SHA-256 for downloaded $archive"
        }
        Move-Item -LiteralPath $tmp -Destination $path
    } finally {
        if (Test-Path -LiteralPath $tmp -PathType Leaf) { Remove-Item -LiteralPath $tmp }
    }
}

# Keep the verified archive open through extraction. Checking each installed file
# against its entry also works offline, without certificate or network lookups.
$file = [IO.File]::OpenRead($path)
try {
    if ((Get-FileHash -InputStream $file -Algorithm SHA256).Hash -ne $sha) {
        throw "Unexpected SHA-256 for $path. Existing archive preserved."
    }
    $file.Position = 0
    $zip = [IO.Compression.ZipArchive]::new($file, [IO.Compression.ZipArchiveMode]::Read)
    try {
        $files = @(
            'license.txt', 'lib/x64/sl.interposer.lib',
            'bin/x64/sl.interposer.dll', 'bin/x64/sl.common.dll',
            'bin/x64/sl.reflex.dll', 'bin/x64/sl.pcl.dll',
            'bin/x64/sl.dlss_g.dll', 'bin/x64/nvngx_dlssg.dll'
        )
        $files += $zip.Entries.FullName -cmatch '^include/sl[a-z0-9_]*\.h$'
        foreach ($name in $files) {
            $entry = $zip.GetEntry($name)
            if (!$entry) { throw "Missing $name in $archive" }
            $target = Join-Path $Root $name
            $stream = $entry.Open()
            try { $expected = (Get-FileHash -InputStream $stream -Algorithm SHA256).Hash }
            finally { $stream.Dispose() }
            if (!(Test-Path -LiteralPath $target)) {
                $null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target)
                [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $target)
            }
            if ((Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -ne $expected) {
                throw "Unexpected SHA-256 for $name. Existing file preserved at $target"
            }
        }
    } finally { $zip.Dispose() }
} finally { $file.Dispose() }

Write-Output "Streamline 2.14.16 x64 ready in $Root ($($files.Count) files verified)"
