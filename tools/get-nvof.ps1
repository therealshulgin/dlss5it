# Optical Flow headers for the optional Studio backend and offline comparison.
$ErrorActionPreference = 'Stop'
$root = Join-Path $PSScriptRoot '..\local\nvof-2'
$rev = 'edb50da3cf849840d680249aa6dbef248ebce2ca'
$hashes = @{
    'nvOpticalFlowCuda.h'   = '07DEFC79637FB9893F2A06204972EAA6BCF9E5BEA400C88440439EBAAA39F115'
    'nvOpticalFlowCommon.h' = 'A83F6045E5C470B35A6C50672F92E082B78D55752FE51CC20EB1A2738BE05B9D'
}
New-Item -ItemType Directory -Force -Path $root | Out-Null
foreach ($file in $hashes.Keys) {
    $path = Join-Path $root $file
    if (!(Test-Path -LiteralPath $path)) {
        Invoke-WebRequest "https://raw.githubusercontent.com/NVIDIA/NVIDIAOpticalFlowSDK/$rev/$file" -OutFile $path
    }
    if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ne $hashes[$file]) {
        throw "Unexpected NVIDIA Optical Flow header SHA-256 for $file"
    }
}
Write-Output 'NVIDIA Optical Flow API 2.0 headers verified'
