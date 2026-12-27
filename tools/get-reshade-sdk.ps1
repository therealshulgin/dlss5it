# ReShade 6.8.0 add-on headers and license only. Use -Offline to verify a local copy.
param([switch] $Offline)

$ErrorActionPreference = 'Stop'
$root = Join-Path $PSScriptRoot '..\local\reshade-6.8.0'
$base = 'https://raw.githubusercontent.com/crosire/reshade/v6.8.0/'
$files = [ordered]@{
    'LICENSE.md'                       = '237DED5B8344F820113EFAB1E65E91E1F159D9202C5B4856606A0590D3FFDAB0'
    'include/reshade.hpp'              = 'CF3CD150920EA310B4B1E2E4F11AB8D7221A9FC18755F4891A026563311B524C'
    'include/reshade_api.hpp'          = '8D83EC8A620C48DA7A20D975BD27B3345B24D3F0D5B78AE4C4FE633D61B804EB'
    'include/reshade_api_device.hpp'   = 'A716C44B6FBB064DBBB0826687728F21AA71ED45E13564E4DC1CDF36DA5BDFA0'
    'include/reshade_api_format.hpp'   = '68CAA17FEF712043E810AB88770C15AF009AA3C7693E5C115DDC324F2D0809A7'
    'include/reshade_api_pipeline.hpp' = '5BDA8E07260C2C60F0FD18A78B11782AED8F69E5D24B5757874614CAAFDF416F'
    'include/reshade_api_resource.hpp' = '32CDAFE6D783813F3AC72AD43E426638D8D0FEF56BCB558FAD218A14CFB75EE3'
    'include/reshade_events.hpp'       = '2717F56E2BD89AF6D708C9C316353D6581C5A41D4526629FADBA51D13BE57A89'
    'include/reshade_overlay.hpp'      = 'ED914B12FBC41ED038287B0163C0BC934772AFCFF2C22392044C6008ADC5AE79'
}

foreach ($name in $files.Keys) {
    $target = Join-Path $root $name
    if (-not (Test-Path -LiteralPath $target)) {
        if ($Offline) { throw "Missing ReShade SDK file: $target" }
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
        $tmp = "$target.$([guid]::NewGuid()).download"
        try {
            Invoke-WebRequest -Uri ($base + $name) -OutFile $tmp
            if ((Get-FileHash -LiteralPath $tmp -Algorithm SHA256).Hash -ne $files[$name]) {
                throw "SHA-256 mismatch for downloaded $name"
            }
            Move-Item -LiteralPath $tmp -Destination $target
        } finally {
            if (Test-Path -LiteralPath $tmp -PathType Leaf) { Remove-Item -LiteralPath $tmp }
        }
    }
    if ((Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -ne $files[$name]) {
        throw "SHA-256 mismatch for existing $target. Local file left unchanged."
    }
    Write-Output "OK $name"
}
