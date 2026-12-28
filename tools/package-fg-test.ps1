# Local Windows x64 test kit. Copy only explicitly named files from the two builds.
param(
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9._-]*$')][string] $AppBuild = 'FG-Local',
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9._-]*$')][string] $TestBuild = 'FG-Tests',
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9._-]*\.zip$')][string] $OutputName = 'DLSS5IT-FG-RTX30.zip'
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem

$repo = Split-Path -Parent $PSScriptRoot
$build = Join-Path $repo 'build'
$app = Join-Path $build $AppBuild
$tests = Join-Path $build $TestBuild
if ($app -eq $tests) { throw 'Use separate builds for the app and diagnostics' }
foreach ($dir in $app, $tests) {
    $cache = Get-Content -LiteralPath (Join-Path $dir 'CMakeCache.txt')
    $testing = if ($dir -eq $app) { 'OFF' } else { 'ON' }
    if ($cache -notcontains 'LENS_DLSSG:BOOL=ON' -or $cache -notcontains "BUILD_TESTING:BOOL=$testing") {
        throw "Expected LENS_DLSSG=ON and BUILD_TESTING=$testing in $dir"
    }
}

$files = [ordered]@{ 'LICENSE' = (Join-Path $repo 'LICENSE') }
foreach ($name in 'DLSS5IT.exe','lens-nvngx.dll','DLSS5IT-Source.exe','LICENSE-imgui.txt','LICENSE-MFG-Unlocker.txt') {
    $files[$name] = Join-Path $app "Release/$name"
}
$files['native-fg-tests.exe'] = Join-Path $tests 'Release/native-fg-tests.exe'
$release = (Get-Item -LiteralPath $files['DLSS5IT.exe']).VersionInfo.FileVersion
if (!$release -or $release -ne (Get-Item -LiteralPath $files['lens-nvngx.dll']).VersionInfo.FileVersion) {
    throw 'The app and NGX adapter versions must match'
}

$sdk = 'local/streamline-2.14.16'
$root = Join-Path $repo $sdk
$files["$sdk/license.txt"] = Join-Path $root 'license.txt'
foreach ($name in 'sl.interposer.dll','sl.common.dll','sl.reflex.dll','sl.pcl.dll','sl.dlss_g.dll','nvngx_dlssg.dll') {
    $files["$sdk/bin/x64/$name"] = Join-Path $root "bin/x64/$name"
}
foreach ($file in $files.Values) {
    if (!(Test-Path -LiteralPath $file -PathType Leaf)) { throw "Missing $file" }
}

# Require a complete existing SDK before invoking the offline verifier. The
# packaging operation must never install even a missing header into local/.
$source = [IO.Compression.ZipFile]::OpenRead((Join-Path $root 'streamline-sdk-v2.14.16.zip'))
try {
    $headers = @($source.Entries.FullName -cmatch '^include/sl[a-z0-9_]*\.h$')
    foreach ($file in $headers + 'lib/x64/sl.interposer.lib') {
        if (!(Test-Path -LiteralPath (Join-Path $root $file) -PathType Leaf)) {
            throw "Incomplete SDK. Run tools/get-streamline.ps1 -Offline first."
        }
    }
    & (Join-Path $PSScriptRoot 'get-streamline.ps1') -Root $root -Offline
} finally { $source.Dispose() }

$notes = @'
DLSS5IT · Essai local sur RTX 30 · Windows x64

1. Décompressez tout le ZIP dans un nouveau dossier accessible en écriture.
2. Double-cliquez sur native-fg-tests.exe. Aucun jeu ni modèle privé nécessaire.
   Si le pilote propose le 2×, gardez la mire au premier plan pendant le test.
3. Le résultat reste affiché jusqu'au clic sur OK, même en cas de refus.
   Retrouvez le rapport diagnostic-dlssg.txt à côté de l'exécutable.
   Le test réécrit ce fichier à chaque lancement.

NVIDIA ne prend pas officiellement en charge DLSS Frame Generation sur les
RTX 30. La détection du GPU seule ne confirme aucune génération. Les chiffres
de présentation signalés par le pilote ne mesurent pas le balayage de l'écran.

Comparaison facultative sur RTX 30, hors ligne
Conservez le premier dossier pour le test officiel. Décompressez le ZIP une
seconde fois dans un autre dossier, loin de vos jeux. Le mod communautaire
dlssg_for_sm86 est externe et expérimental. Utilisez uniquement des fichiers
de confiance, qui seront exécutés dans le processus de DLSS5IT.
https://github.com/sdli1995/dlssg_for_sm86
Dans la seconde copie, le kit reconnaît la disposition du projet SM86
(version.dll, dlssg_sm86.ini et dossier dlssg_sm86 complet à côté des EXE).
Gardez Engine=DLSS. Réglez MaxGeneratedFrames=1 pour commencer à 2×.
Relancez native-fg-tests.exe et comparez les deux diagnostic-dlssg.txt.
sm86_config indique la configuration active. sm86_loader et sm86_backend
indiquent si le chargeur local et le module sont présents au relevé.
hags indique la planification GPU accélérée sur la carte de rendu.
RESULT=EXTRA_PRESENTS confirme des présentations supplémentaires. Vérifiez
aussi le moteur dans le journal du mod. UNAVAILABLE indique un refus et
INCONCLUSIVE un essai à refaire. Ne modifiez ni le pilote ni vos jeux.

Pour essayer Live, placez votre propre modèle compatible dans
local\model\nvngx_dlssnr.dll puis lancez DLSS5IT.exe.
DLSS5IT-Source.exe fournit une animation de test (touche R).
Dans Direct, choisissez Génération d'images puis DLSS-G 2× si disponible
et cliquez sur Activer la sortie. Le jeu perd alors le focus clavier.
L'interpolation GPU locale jusqu'à 6× reste un choix distinct.
'@

$target = Join-Path $build $OutputName
$temp = Join-Path $build ("DLSS5IT-FG-RTX30-$([guid]::NewGuid()).tmp")
$stamp = [DateTimeOffset]::new(2000,1,1,0,0,0,[TimeSpan]::Zero)
try {
    $zip = [IO.Compression.ZipFile]::Open($temp, [IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach ($pair in $files.GetEnumerator()) {
            $entry = $zip.CreateEntry($pair.Key)
            $entry.LastWriteTime = $stamp
            $reader = [IO.File]::OpenRead($pair.Value)
            try {
                $stream = $entry.Open()
                try { $reader.CopyTo($stream) }
                finally { $stream.Dispose() }
            } finally { $reader.Dispose() }
        }
        $entry = $zip.CreateEntry('LISEZ-MOI.txt')
        $entry.LastWriteTime = $stamp
        $writer = [IO.StreamWriter]::new($entry.Open(), [Text.UTF8Encoding]::new($true))
        try { $writer.WriteLine(($notes -replace '\r?\n', "`r`n")) }
        finally { $writer.Dispose() }
    } finally { $zip.Dispose() }
    Move-Item -LiteralPath $temp -Destination $target -Force
} finally {
    if (Test-Path -LiteralPath $temp) { Remove-Item -LiteralPath $temp }
}
Get-FileHash -LiteralPath $target -Algorithm SHA256
