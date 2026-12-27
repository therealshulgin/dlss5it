# Windows x64 add-on and test dependencies. No driver, Vulkan layer or SDK installation.
param([switch] $Offline)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
if (![Environment]::Is64BitProcess) { throw 'Run this script in 64-bit PowerShell.' }
$loader = Join-Path ([Environment]::SystemDirectory) 'vulkan-1.dll'
if (!(Test-Path -LiteralPath $loader)) { throw 'The Windows Vulkan loader from the GPU driver is required.' }
$vswhere = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'MSVC x64 build tools not found.' }
$bin = (Get-ChildItem "$vs/VC/Tools/MSVC/*/bin/Hostx64/x64/lib.exe" |
    Sort-Object { [Version] $_.Directory.Parent.Parent.Parent.Name } -Descending |
    Select-Object -First 1).DirectoryName
if (!$bin) { throw 'MSVC x64 import library tools not found.' }

Add-Type -AssemblyName System.IO.Compression.FileSystem
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\local\vulkan'))
$null = New-Item -ItemType Directory -Force -Path $root
function Expand-VulkanDependency([string] $Archive, [string] $Uri, [string] $Hash, [string] $Filter) {
    $path = Join-Path $root $Archive
    if (!(Test-Path -LiteralPath $path)) {
        if ($Offline) { throw "Missing $path" }
        $tmp = "$path.$([Guid]::NewGuid()).download"
        try {
            Invoke-WebRequest -Uri $Uri -OutFile $tmp
            if ((Get-FileHash -LiteralPath $tmp -Algorithm SHA256).Hash -ne $Hash) {
                throw "Unexpected SHA-256 for downloaded $Archive"
            }
            Move-Item -LiteralPath $tmp -Destination $path
        } finally {
            if (Test-Path -LiteralPath $tmp -PathType Leaf) { Remove-Item -LiteralPath $tmp }
        }
    }
    if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ne $Hash) {
        throw "Unexpected SHA-256 for local $Archive"
    }
    $zip = [IO.Compression.ZipFile]::OpenRead($path)
    try {
        foreach ($entry in $zip.Entries) {
            if ($entry.FullName -notmatch $Filter) { continue }
            $target = Join-Path $root ($Matches[1] -replace '^bin/x64/', 'bin/')
            if (Test-Path -LiteralPath $target) {
                $stream = $entry.Open()
                try { $expected = (Get-FileHash -InputStream $stream -Algorithm SHA256).Hash }
                finally { $stream.Dispose() }
                if ((Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -ne $expected) {
                    throw "Mismatched file preserved at $target"
                }
            } else {
                $null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target)
                [IO.Compression.ZipFileExtensions]::ExtractToFile($entry,$target)
            }
        }
    } finally { $zip.Dispose() }
}

# Only the Win32 C headers, their video includes and the original licenses.
Expand-VulkanDependency -Archive 'headers.zip' `
    -Uri 'https://codeload.github.com/KhronosGroup/Vulkan-Headers/zip/refs/tags/v1.4.309' `
    -Hash '51CD37049511E0BA24F6CE3C70A4E6557620A33C83945CCE9B28560206DFED86' `
    -Filter '^Vulkan-Headers-1\.4\.309/(include/(?:vk_video/[a-zA-Z0-9_]+\.h|vulkan/(?:vk_platform|vulkan|vulkan_core|vulkan_win32)\.h)|LICENSE\.md|LICENSES/(?:Apache-2\.0|MIT)\.txt)$'
# The DXC bundled with Windows Kits can list -spirv without implementing it.
Expand-VulkanDependency -Archive 'dxc.zip' `
    -Uri 'https://github.com/microsoft/DirectXShaderCompiler/releases/download/v1.8.2505.1/dxc_2025_07_14.zip' `
    -Hash '9AD895A6B039E3A8F8C22A1009F866800B840A74B50DB9218D13319E215EA8A4' `
    -Filter '^(bin/x64/(?:dxc\.exe|dxcompiler\.dll|dxil\.dll)|LICENSE-(?:LLVM|MIT|MS)\.txt)$'

# Use the Vulkan loader already on this computer. The .lib contains imports only.
$output = Join-Path $root 'lib'
$null = New-Item -ItemType Directory -Path $output -Force
$exports = & "$bin/dumpbin.exe" /NOLOGO /EXPORTS $loader
if ($LASTEXITCODE) { throw 'Cannot inspect Vulkan loader' }
$names = foreach ($line in $exports) {
    if ($line -match '^\s+\d+\s+[A-F0-9]+\s+[A-F0-9]+\s+(vk[A-Za-z0-9_]+)\s*$') { $Matches[1] }
}
if ($names -notcontains 'vkCreateInstance' -or $names -notcontains 'vkQueuePresentKHR') {
    throw 'Vulkan loader missing required symbols'
}
$def = Join-Path $output 'vulkan-1.def'
$lib = Join-Path $output 'vulkan-1.lib'
$lines = @('LIBRARY vulkan-1.dll','EXPORTS') + $names
if (!(Test-Path -LiteralPath $lib) -or !(Test-Path -LiteralPath $def) -or
    (Compare-Object $lines (Get-Content -LiteralPath $def))) {
    $lines | Set-Content -Encoding ascii -LiteralPath $def
    & "$bin/lib.exe" /NOLOGO /MACHINE:X64 "/DEF:$def" "/OUT:$lib"
    if ($LASTEXITCODE) { throw 'Could not generate Vulkan import library' }
}
Write-Output "Vulkan Win32 headers, x64 import library and DXC ready in $root"
