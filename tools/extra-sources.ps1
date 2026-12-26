#requires -Version 7.4
# Run only after other UI tests have finished. The profiles are created
# beside the logs in a fresh runs/ folder. No screen pixels are saved.
param(
    [ValidateSet('browser','blender')] [string[]] $Source = @('browser','blender'),
    [string] $App,
    [ValidateRange(1,600)] [int] $Timeout = 180,
    [switch] $Check
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
if (!$Check) {
    if (!$App) { $App = Join-Path $root 'build/Release-ON/Release/DLSS5IT.exe' }
    $App = (Resolve-Path -LiteralPath $App).Path
}
$uiLog = Join-Path $root 'local/ui-test.log'
$programs = [Environment]::GetFolderPath('ProgramFiles')
$programs86 = [Environment]::GetFolderPath('ProgramFilesX86')

function Find-DesktopFixture([string] $Kind) {
    if ($Kind -eq 'blender') {
        $base = Join-Path $programs 'Blender Foundation'
        $versions = Get-ChildItem -LiteralPath $base -Directory |
            Where-Object { $_.Name -match '^Blender (\d+\.\d+)$' -and [version]$Matches[1] -ge [version]'4.2' } |
            Sort-Object { [version]$_.Name.Substring(8) } -Descending
        foreach ($version in $versions) {
            $exe = Join-Path $version.FullName 'blender.exe'
            if (Test-Path -LiteralPath $exe -PathType Leaf) { return $exe }
        }
        throw 'Blender 4.2 ou ultérieur introuvable dans Program Files.'
    }

    foreach ($vendor in 'Google\Chrome','Microsoft\Edge') {
        $name = if ($vendor -eq 'Google\Chrome') { 'chrome.exe' } else { 'msedge.exe' }
        foreach ($base in $programs,$programs86) {
            $exe = Join-Path $base "$vendor\Application\$name"
            if (!(Test-Path -LiteralPath $exe -PathType Leaf)) { continue }
            # A managed UserDataDir can supersede the switch. Check only
            # that policy's presence, without reading any profile or value.
            $managed = $false
            foreach ($hive in 'HKLM','HKCU') {
                $policy = '{0}:\Software\Policies\{1}' -f $hive,$vendor
                if ((Test-Path -LiteralPath $policy) -and
                    ((Get-Item -LiteralPath $policy).GetValueNames() -contains 'UserDataDir')) {
                    $managed = $true
                }
            }
            if (!$managed) { return $exe }
        }
    }
    throw 'Aucun navigateur trouvé avec profil de test indépendant.'
}

if (!('DesktopFixtureWindow' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Text;
public static class DesktopFixtureWindow {
    delegate bool Callback(IntPtr w,IntPtr arg);
    [StructLayout(LayoutKind.Sequential)] struct Rect { public int x,y,r,b; }
    [DllImport("user32.dll")] static extern bool EnumWindows(Callback callback,IntPtr arg);
    [DllImport("user32.dll")] static extern int GetWindowThreadProcessId(IntPtr w,out int pid);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr w,StringBuilder text,int n);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr w,StringBuilder text,int n);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr w,out Rect rect);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr w,out Rect rect);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr w);
    [DllImport("user32.dll")] static extern bool ShowWindowAsync(IntPtr w,int command);
    [DllImport("user32.dll")] static extern bool IsZoomed(IntPtr w);
    [DllImport("user32.dll")] static extern bool IsIconic(IntPtr w);
    [DllImport("user32.dll")] static extern bool SystemParametersInfo(uint command,uint arg,out Rect rect,uint flags);
    [DllImport("user32.dll")] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr w,IntPtr after,int x,int y,int width,int height,uint flags);
    [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr w);
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool AllowSetForegroundWindow(int pid);
    [DllImport("user32.dll")] static extern bool PostMessageW(IntPtr w,uint msg,IntPtr a,IntPtr b);

    public static bool Owns(Process p,IntPtr w) {
        return w!=IntPtr.Zero && !p.HasExited && GetWindowThreadProcessId(w,out int pid)!=0 && pid==p.Id;
    }
    public static IntPtr Find(Process p,string expectedClass,string marker) {
        IntPtr found=IntPtr.Zero;
        EnumWindows((w,arg)=>{
            if (!Owns(p,w)) return true;
            var text=new StringBuilder(240);
            GetClassName(w,text,text.Capacity);
            if (text.ToString()!=expectedClass || !GetClientRect(w,out var c) || c.r<200 || c.b<120) return true;
            if (!IsWindowVisible(w) || IsIconic(w) || IsZoomed(w)) {
                ShowWindowAsync(w,9);
                return true;
            }
            GetWindowText(w,text,text.Capacity);
            if (!text.ToString().Contains(marker,StringComparison.OrdinalIgnoreCase)) return true;
            found=w;
            return false;
        },IntPtr.Zero);
        return found;
    }
    public static void Place(Process p,IntPtr w) {
        var old=SetThreadDpiAwarenessContext((IntPtr)(-4));
        try {
            if (!Owns(p,w) || !SystemParametersInfo(48,0,out Rect area,0) ||
                !GetWindowRect(w,out Rect frame) || !GetClientRect(w,out Rect c))
                throw new Exception("Géométrie de test indisponible");
            int width=Math.Min(area.r-area.x,1280+frame.r-frame.x-c.r);
            int height=Math.Min(area.b-area.y,900+frame.b-frame.y-c.b);
            if (!SetWindowPos(w,IntPtr.Zero,(area.x+area.r-width)/2,(area.y+area.b-height)/2,
                              width,height,0x4014)) throw new Exception("Positionnement impossible");
            SetForegroundWindow(w);
        } finally { SetThreadDpiAwarenessContext(old); }
    }
    public static string Describe(Process p,IntPtr w) {
        var old=SetThreadDpiAwarenessContext((IntPtr)(-4));
        try {
            if (!Owns(p,w) || !IsWindowVisible(w) || !GetClientRect(w,out Rect c) || c.r<512 || c.b<384)
                throw new Exception("Fenêtre de test indisponible");
            return $"client={c.r}x{c.b} active={GetForegroundWindow()==w}";
        } finally { SetThreadDpiAwarenessContext(old); }
    }
    public static void Close(Process p,IntPtr w) {
        if (p==null || p.HasExited) return;
        if (!Owns(p,w)) {
            p.Refresh();
            w=p.MainWindowHandle;
        }
        if (Owns(p,w)) PostMessageW(w,0x0010,IntPtr.Zero,IntPtr.Zero);
        if (!p.WaitForExit(12000)) throw new Exception($"Processus de test encore ouvert, PID {p.Id}");
    }
}
'@
}

function Invoke-DesktopFixture([string] $Kind, [string] $Folder) {
    $binary = Find-DesktopFixture $Kind
    $null = New-Item -ItemType Directory -Path $Folder
    $trace = Join-Path $Folder 'source.log'
    $profileDir = Join-Path $Folder 'profile'
    $homeDir = Join-Path $Folder 'home'
    $temp = Join-Path $Folder 'tmp'
    $localDir = Join-Path $homeDir 'AppData\Local'
    $roaming = Join-Path $homeDir 'AppData\Roaming'
    $null = New-Item -ItemType Directory -Path $profileDir,$temp,$localDir,$roaming
    $variables = @{
        APPDATA=$roaming; LOCALAPPDATA=$localDir; USERPROFILE=$homeDir; HOME=$homeDir
        HOMEDRIVE=$homeDir.Substring(0,2); HOMEPATH=$homeDir.Substring(2)
        TEMP=$temp; TMP=$temp; TMPDIR=$temp
    }
    if ($Kind -eq 'browser') {
        $className = 'Chrome_WidgetWin_1'
        $marker = 'DLSS5IT-' + [guid]::NewGuid().ToString('N')
        $page = Join-Path $Folder 'motion.html'
        # Full-page, continuously scrolling two-axis pattern. This covers
        # the central probe even when Windows scales the browser's toolbar.
        @"
<!doctype html>
<html lang="fr"><meta charset="utf-8">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'">
<title>$marker</title>
<style>
html { overflow:hidden; background:#0a2335 }
body { margin:0; position:fixed; inset:-128px;
  background:
    repeating-linear-gradient( 45deg, #fff9 0 1px, transparent 1px 9px),
    repeating-linear-gradient(135deg, #062442aa 0 3px, transparent 3px 21px),
    repeating-linear-gradient(90deg, #103667 0%, #05c6cb 20%, #faf6cb 40%, #fc9646 60%, #c02867 80%, #103667 100%);
  background-size:auto,auto,96px 100%;
  animation:drift 1.37s linear infinite alternate }
@keyframes drift { to { transform:translate(103px,73px) } }
</style><body></body></html>
"@ | Set-Content -LiteralPath $page -Encoding utf8
        $ready = Join-Path $profileDir 'Default'
        $privateMode = if ($binary -like '*msedge.exe') {'--inprivate'} else {'--incognito'}
        $arguments = @(('--user-data-dir="{0}"' -f $profileDir), '--no-first-run', '--no-default-browser-check',
            '--disable-background-networking', '--disable-background-mode', '--disable-extensions', '--disable-sync',
            '--disable-default-apps', '--host-resolver-rules="MAP * ~NOTFOUND"', $privateMode,
            '--window-size=900,600', '--new-window', ('"{0}"' -f ([uri]$page).AbsoluteUri))
    } else {
        $className = 'GHOST_WindowClass'
        $marker = 'Blender'
        $variables.BLENDER_USER_RESOURCES = $profileDir
        foreach ($name in 'CONFIG','SCRIPTS','EXTENSIONS','DATAFILES') {
            $dir = Join-Path $profileDir $name.ToLowerInvariant()
            $null = New-Item -ItemType Directory -Path $dir
            $variables["BLENDER_USER_$name"] = $dir
        }
        foreach ($name in 'SYSTEM_RESOURCES','SYSTEM_SCRIPTS','SYSTEM_EXTENSIONS','SYSTEM_DATAFILES',
                         'SYSTEM_PYTHON','CUSTOM_SPLASH','CUSTOM_SPLASH_BANNER','OCIO') {
            $variables["BLENDER_$name"] = $null
        }
        $variables.OCIO = $null
        $variables.PYTHONHOME = $null
        $variables.PYTHONPATH = $null
        $variables.PYTHONNOUSERSITE = '1'
        $ready = Join-Path $variables.BLENDER_USER_CONFIG 'offline.ready'
        # Only Blender's own command-line API, with no imported scene,
        # external scripts or saved preferences. Confirm offline startup.
        $init = "import bpy, os, pathlib; p=pathlib.Path(os.environ['BLENDER_USER_CONFIG']); " +
            "assert not bpy.app.online_access and not bpy.data.filepath; " +
            "assert pathlib.Path(bpy.utils.user_resource('CONFIG'))==p; " +
            "bpy.context.preferences.view.show_splash=False; (p/'offline.ready').touch()"
        $arguments = @('--factory-startup','--offline-mode','--disable-autoexec','--window-border',
            '--window-geometry','40','40','1280','900','--python-exit-code','17','--python-expr',('"{0}"' -f $init))
    }

    $target = $test = $null
    $window = [IntPtr]::Zero
    try {
        $target = Start-Process -FilePath $binary -ArgumentList $arguments -WorkingDirectory $Folder -WindowStyle Hidden -Environment $variables -PassThru
        "$Kind exe=$binary pid=$($target.Id)" | Tee-Object -FilePath $trace
        $limit = [DateTime]::UtcNow.AddSeconds(45)
        do {
            Start-Sleep -Milliseconds 150
            if ($target.HasExited) { throw "Arrêt imprévu de $Kind ($($target.ExitCode))" }
            $window = [DesktopFixtureWindow]::Find($target,$className,$marker)
        } until (($window -ne [IntPtr]::Zero -and (Test-Path -LiteralPath $ready)) -or [DateTime]::UtcNow -gt $limit)
        if ($window -eq [IntPtr]::Zero -or !(Test-Path -LiteralPath $ready)) { throw "Fenêtre ou profil $Kind non confirmé" }
        [DesktopFixtureWindow]::Place($target,$window)
        Start-Sleep -Milliseconds 1600
        if ([DesktopFixtureWindow]::Find($target,$className,$marker) -ne $window) {
            throw "Fenêtre $Kind remplacée au démarrage"
        }
        "hwnd=$window class=$className $([DesktopFixtureWindow]::Describe($target,$window))" | Tee-Object -FilePath $trace -Append
        if (!$Check) {
            $envs = @{DLSS5IT_TEST_SOURCE=$Kind; DLSS5IT_TEST_PID="$($target.Id)"; DLSS5IT_TEST_HWND="$window"}
            $before = [DateTime]::UtcNow
            $test = Start-Process -FilePath $App -ArgumentList '--desktop-test' -WorkingDirectory $root -WindowStyle Hidden -Environment $envs -PassThru
            $null = [DesktopFixtureWindow]::AllowSetForegroundWindow($test.Id)
            if (!$test.WaitForExit($Timeout*1000)) { throw "Délai dépassé, test $Kind" }
            if (!(Test-Path -LiteralPath $uiLog) -or (Get-Item -LiteralPath $uiLog).LastWriteTimeUtc -lt $before) {
                throw "Aucun nouveau journal du test $Kind"
            }
            Copy-Item -LiteralPath $uiLog -Destination $Folder
            $lines = @(Get-Content -LiteralPath (Join-Path $Folder 'ui-test.log'))
            $start = "^Matrix $($test.Id) dpi=\d+ source=$Kind pid=$($target.Id)$"
            if ($test.ExitCode -ne 0 -or $lines.Count -lt 2 -or $lines[0] -notmatch $start -or $lines[-1] -notmatch '\bOK\s*$') {
                throw "Échec ou journal incompatible $Kind ($($test.ExitCode)) $($lines[-1])"
            }
            if (![DesktopFixtureWindow]::Owns($target,$window)) { throw "Cible $Kind perdue pendant le test" }
        }
    } finally {
        try { [DesktopFixtureWindow]::Close($test,[IntPtr]::Zero) }
        finally { [DesktopFixtureWindow]::Close($target,$window) }
    }
    "OK $Kind" | Tee-Object -FilePath $trace -Append
}

$run = Join-Path $root ("runs/extra-sources-{0:yyyyMMdd-HHmmss-fff}-{1}" -f (Get-Date),$PID)
$null = New-Item -ItemType Directory -Path $run
Write-Output $run
$index = 0
$failures = @()
foreach ($item in $Source) {
    ++$index
    try { Invoke-DesktopFixture $item.ToLowerInvariant() (Join-Path $run "$index-$item") }
    catch {
        $failure = "$item $($_.Exception.Message)"
        $failures += $failure
        Write-Warning $failure
        $failure | Add-Content -LiteralPath (Join-Path $run 'failures.log')
        if ($failure -match 'encore ouvert') { break }
    }
}
if ($failures.Count) { throw "$($failures.Count) échec(s) dans $run" }
