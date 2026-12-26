# Dear ImGui, pinned source download for the optional Windows front end.
$ErrorActionPreference = 'Stop'
$root = Join-Path $PSScriptRoot '..\local'
$archive = Join-Path $root 'imgui.zip'
if (-not (Test-Path -LiteralPath $archive)) {
    New-Item -ItemType Directory -Force -Path $root | Out-Null
    Invoke-WebRequest 'https://codeload.github.com/ocornut/imgui/zip/refs/tags/v1.91.9b' -OutFile $archive
}
if ((Get-FileHash -LiteralPath $archive).Hash -ne 'FD37507C8476A6D14CC7C4B352401F31BCBD0F0D995D35390811E968C466F46E') {
    throw 'Unexpected Dear ImGui SHA-256'
}
if (-not (Test-Path (Join-Path $root 'imgui-1.91.9b\imgui.cpp'))) {
    Expand-Archive -LiteralPath $archive -DestinationPath $root
}
Write-Output 'Dear ImGui 1.91.9b ready'
