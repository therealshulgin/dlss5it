# Run only against the previously identified local Streamline archive.
# Extract one known file into the ignored test fixture directory. Never load it.
param([Parameter(Mandatory)][string]$Archive)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$target=Join-Path $root 'local/model-test/variant/nvngx_dlssnr.dll'
$expected='e16bcf15e16e13f527491cdf7845b2fe6521a738d8f7c9c721866a8496e1fc8e'
if (!(Test-Path -LiteralPath $target)) {
    $zip=[System.IO.Compression.ZipFile]::OpenRead((Resolve-Path -LiteralPath $Archive).Path)
    try {
        $entry=$zip.GetEntry('streamline/nvngx_dlssnr.dll')
        if (!$entry -or $entry.Length -ne 165840496) {throw 'Entrée Streamline absente ou taille inattendue.'}
        $stream=$entry.Open()
        try {
            if ((Get-FileHash -InputStream $stream).Hash -ne $expected) {throw 'Archive inattendue.'}
        } finally { $stream.Dispose() }
        $null=New-Item -ItemType Directory -Force (Split-Path -Parent $target)
        [System.IO.Compression.ZipFileExtensions]::ExtractToFile($entry,$target,$false)
    } finally { $zip.Dispose() }
}
if ((Get-FileHash -LiteralPath $target).Hash -ne $expected) { throw 'Fichier de test incompatible.' }
Write-Output 'Témoin négatif de la variante Streamline prêt pour --variant-test.'
