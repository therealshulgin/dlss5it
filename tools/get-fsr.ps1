# AMD FidelityFX SDK 1.1.4 (FSR 3.1.4, Windows x64). Run by build.ps1
# for Studio unless -Fsr:$false is specified. Direct CMake builds never fetch it.
# Fetch the C API subset and production runtime from the tagged commit.
# The headers and DLL are byte-identical to the official v1.1.4 ZIP.
param(
    [switch] $Offline,
    [switch] $HeadersOnly,
    [string] $Root = (Join-Path $PSScriptRoot '..\local\fsr')
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$Root = [IO.Path]::GetFullPath($Root)
$revision = 'c6efa6bf7f2027b3ec94f28578bb5965eabb9e55'
$base = "https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/$revision"
$dll = 'amd_fidelityfx_dx12.dll'
$files = [ordered]@{
    'LICENSE-AMD.txt'                         = '82CF74FC23885107C7F69249AC3F1DAC55898FF68320EB2C753984CAE6B2D78A'
    'include/ffx_api/ffx_api.h'               = '408B4203545E8299ED188FBB1D9DDFE0932B73EA6E8B14FE10EDCF1F45771561'
    'include/ffx_api/ffx_api_types.h'         = 'DEE2782813D22047C068E0FB27D1347324F8CE79D280A4672848B3B294CB12FE'
    'include/ffx_api/ffx_api_loader.h'        = '7BE51B7BF1E640B84C0C7F22A9DB50A6816DEBCE3755B51224E56C89501659C3'
    'include/ffx_api/ffx_framegeneration.h'   = '344936DCCF49267D4421D1D74DC6DB617D0A83C5A9F5991841325E812A38F127'
    'include/ffx_api/dx12/ffx_api_dx12.h'     = '215804FBA316ACB81D2C463B6BBCE36C53CC63465C15B8C9858554C8111FAE24'
}
if (!$HeadersOnly) {
    $files[$dll] = '12A5081257EC95B0B53AD51B4A87FB3C03F97FE0BBB59F9496968F8D50EF93A6'
}

function Confirm-FidelityFile([string] $Path, [string] $Hash, [bool] $CheckSigner) {
    if ((Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash -ne $Hash) {
        throw "Unexpected SHA-256 for $Path"
    }
    # Offline verification pins the exact same bytes without certificate lookups.
    if ($CheckSigner -and !$Offline) {
        $signature = Get-AuthenticodeSignature -LiteralPath $Path
        if ($signature.Status -ne 'Valid' -or
            $signature.SignerCertificate.GetNameInfo('SimpleName', $false) -ne 'Advanced Micro Devices') {
            throw "AMD Authenticode verification failed for $Path"
        }
    }
}

foreach ($name in $files.Keys) {
    $target = Join-Path $Root $name
    if (!(Test-Path -LiteralPath $target)) {
        if ($Offline) { throw "Missing $target" }
        $remote = switch ($name) {
            'LICENSE-AMD.txt' { 'LICENSE.txt' }
            $dll              { "PrebuiltSignedDLL/$dll" }
            default           { "ffx-api/$name" }
        }
        $folder = Split-Path -Parent $target
        $null = New-Item -ItemType Directory -Force -Path $folder
        # Preserve the .dll extension for Authenticode, and never replace an
        # existing local file silently.
        $tmp = Join-Path $folder "$([guid]::NewGuid()).$([IO.Path]::GetFileName($target))"
        try {
            Invoke-WebRequest -UseBasicParsing -Uri "$base/$remote" -OutFile $tmp
            Confirm-FidelityFile $tmp $files[$name] ($name -eq $dll)
            [IO.File]::Move($tmp, $target)
        } finally {
            if (Test-Path -LiteralPath $tmp -PathType Leaf) { Remove-Item -LiteralPath $tmp }
        }
    } else {
        Confirm-FidelityFile $target $files[$name] ($name -eq $dll)
    }
    Write-Output "OK $name"
}
