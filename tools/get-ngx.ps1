# Local SDK subset only. No DLSS model or game file is retrieved.
$ErrorActionPreference = 'Stop'
$revision = '9981c6350dc58c0ce21f024fd65e31e851c31689'
$root = Join-Path $PSScriptRoot '..\local\ngx'
$files = @{
    'include/nvsdk_ngx.h'          = 'DC38E7467CF415379C9D12AE1B6E4A494C453ED92720FB53E92AECB523E7B848'
    'include/nvsdk_ngx_defs.h'     = 'EA23F33497CD274860D1C25A97644FCE807DCB0037C594547203343103FAD03E'
    'include/nvsdk_ngx_params.h'   = '943BC8CC5CDAE03B6303016FBAD3183636F2335AE27A2D18776798C3B4EFABBC'
    'include/nvsdk_ngx_helpers_d3d.h' = 'EC75224F36ED6580BAAF250FA83620405AD81A1D98C2C436654A0C9CF6A6B8BA'
    'include/nvsdk_ngx_defs_dlssg.h' = 'C29765AB9E0125F9D724AE9811CC2ABE03738D17486EC8EEE80D78A1504549E1'
    'include/nvsdk_ngx_params_dlssg.h' = 'C24FA5AA68FFA2808C828B75CFA32843F1606F80A145F84055AC450D7E6C74AD'
    'include/nvsdk_ngx_helpers_dlssg_d3d.h' = '6335EBCB95DE39A361E87FE0257D6CE0723E5D8DEAA15DB3B35AFACF2B3F4220'
    'lib/nvsdk_ngx_d.lib'          = 'BC43DF9EC032004FDE681D3E3AFD01CDE239E03A0125B822E88674C84287F99C'
    'lib/nvsdk_ngx_d_dbg.lib'      = '3F804D50B0323BAA2C4976C4C94E2454C4A3F9C6C04E7D1F2302392D5ADD0009'
}
foreach ($name in $files.Keys) {
    $target = Join-Path $root $name
    if (-not (Test-Path -LiteralPath $target)) {
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
        $rel = $name -replace '^lib/', 'lib/Windows_x86_64/x64/'
        $tmp = "$target.$([guid]::NewGuid()).download"
        Invoke-WebRequest "https://raw.githubusercontent.com/NVIDIA/DLSS/$revision/$rel" -OutFile $tmp
        if ((Get-FileHash -LiteralPath $tmp).Hash -ne $files[$name]) { throw "SHA-256 mismatch: $tmp" }
        Move-Item -LiteralPath $tmp -Destination $target
    }
    if ((Get-FileHash -LiteralPath $target).Hash -ne $files[$name]) { throw "SHA-256 mismatch: $target" }
    Write-Output "OK $name"
}
