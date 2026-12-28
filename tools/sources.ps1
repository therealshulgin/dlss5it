#requires -Version 7.4
param(
    [ValidateSet('photo','text','win32','video','emulator','chart','animated','d3d','gpu','game')]
    [string[]] $Source = @('photo','text','win32','video','emulator','chart','animated','d3d'),
    [string] $App,
    [string] $Argument = '--source-test',
    [string] $Emulator = $env:DLSS5IT_SNES9X,
    [ValidateSet(1280,1920)] [int] $VideoWidth = 1280,
    [ValidateRange(1,10800)] [int] $Timeout = $(switch -Wildcard ($Argument) { '--benchmark*' {1800} '--soak*' {2200} default {180} }),
    [switch] $Prepare,
    [switch] $FixtureMouse,
    [switch] $DirectGpu,
    [switch] $WindowsFirst,
    [switch] $LegacyGpuSource,
    [ValidateSet('Direct','Async','Depth','Windows','Decoupled','DecoupledWindows')] [string] $OrbitInput='Direct',
    [ValidateSet(1,2)] [int] $OrbitSync=1,
    [ValidateSet(0,30)] [int] $OrbitFps=0,
    [switch] $LongOrbit,
    [switch] $Check,
    [string] $CompareApp,
    [string] $GameDirectory,
    [ValidateSet('DX11','DX12','Vulkan')] [string] $GameApi='DX11',
    [switch] $VulkanMailbox,
    [ValidateRange(30,240)] [int] $VulkanFps=60
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$src = Join-Path $root 'tests/sources'
$build = Join-Path $root 'build/Sources'
$cache = Join-Path $root 'local/sources'
$clip = Join-Path $cache 'charts.y4m'
$fixture = Join-Path $build 'Release/source-fixture.exe'
$player = Join-Path $cache 'snes9x-x64.exe'
$playerHash = 'C843D906C1FA1FEFA672E99CFD218041D229EF7598BCE720465FE7A0905F3A4B'
$null = New-Item -ItemType Directory -Force $cache
$shortFloating = $Argument -cin @('--benchmark-float-latency-quick','--benchmark-float-latency-single-quick')
if ($DirectGpu -and ($Source.Count -ne 1 -or $Source[0] -ne 'video')) { throw 'DirectGpu nécessite -Source video.' }
if ($VulkanMailbox -and ($Source -notcontains 'game' -or $GameApi -ne 'Vulkan')) { throw 'VulkanMailbox nécessite -Source game -GameApi Vulkan.' }
if ($PSBoundParameters.ContainsKey('VulkanFps') -and !$VulkanMailbox) { throw 'VulkanFps nécessite -VulkanMailbox.' }
if ($WindowsFirst -and !($CompareApp -and $DirectGpu)) { throw 'WindowsFirst nécessite -CompareApp et -DirectGpu.' }
if ('gpu' -in $Source -and ($Check -or $Argument -notin '--gpu-source-test','--rate-test','--pipeline-test','--orbit-latency-test')) { throw 'Utiliser -Source gpu avec un scénario GPU.' }
if (($Argument -eq '--orbit-latency-test' -or $LegacyGpuSource) -and ($Source.Count -ne 1 -or $Source[0] -ne 'gpu')) {throw 'Utiliser -Source gpu pour Orbit.'}
if (($LongOrbit -or $PSBoundParameters.ContainsKey('OrbitInput') -or $PSBoundParameters.ContainsKey('OrbitSync') -or $PSBoundParameters.ContainsKey('OrbitFps')) -and $Argument -ne '--orbit-latency-test') {throw 'Utiliser -Argument --orbit-latency-test.'}
if ($LongOrbit -and !$PSBoundParameters.ContainsKey('Timeout')) { $Timeout=360 }
if ('game' -in $Source -and ($Check -or $Source.Count -ne 1 -or $Argument -notin '--game-capture-test','--game-benchmark' -or !$GameDirectory)) {
    throw 'Utiliser -Source game -Argument --game-capture-test ou --game-benchmark -GameDirectory <dossier de Gate Run avec ReShade>.'
}
if ($CompareApp) {
    if ($Check -or $Prepare -or $Source.Count -ne 1 -or $Source[0] -ne 'video' -or !$shortFloating) {
        throw 'La comparaison nécessite uniquement le test vidéo court en fenêtre flottante.'
    }
    $CompareApp = (Resolve-Path -LiteralPath $CompareApp).Path
}

if ($Prepare) {
    $vswhere = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $cmake = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
    & $cmake -S $src -B $build -G 'Visual Studio 17 2022' -A x64
    if ($LASTEXITCODE) {throw 'Configuration CMake des sources'}
    & $cmake --build $build --config Release --parallel 1
    if ($LASTEXITCODE) {throw 'Compilation des sources'}
    if ('video' -in $Source -and !(Test-Path -LiteralPath $clip)) {
        & ffmpeg -loglevel error -nostdin -n -f lavfi -i 'testsrc2=s=1920x1080:r=60:d=4' -f lavfi -i 'smptebars=s=1920x1080:r=60:d=4' -filter_complex '[1:v]scroll=horizontal=0.004[b];[0:v][b]concat=n=2:v=1:a=0,format=yuv420p[out]' -map '[out]' -r 60 -f yuv4mpegpipe $clip
        if ($LASTEXITCODE) {throw 'Génération du clip local'}
    }
    if ('emulator' -in $Source -and !(Test-Path -LiteralPath $player)) {
        if (!$Emulator -or (Get-FileHash -LiteralPath $Emulator).Hash -ne $playerHash) {
            throw 'Fournir le chemin de Snes9x x64 1.63 via -Emulator pour le premier essai.'
        }
        Copy-Item -LiteralPath $Emulator -Destination $player
    }
    if (!$Check -and !$App) {return}
}
if (!$Check) {
    if (!$App) { $App = Join-Path $root 'build/Release-ON/Release/DLSS5IT.exe' }
    $App = (Resolve-Path -LiteralPath $App).Path
    if (!$Argument.StartsWith('--')) {throw 'Argument de test attendu'}
}

# Resolve only a window belonging to the process just created by this run.
if (!('LensTestTarget' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Text;
using System.Collections.Generic;
public static class LensTestTarget {
    delegate bool Callback(IntPtr window, IntPtr param);
    [StructLayout(LayoutKind.Sequential)] struct Rect { public int x,y,w,h; }
    [StructLayout(LayoutKind.Sequential)] struct Point { public int x,y; }
    [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr w,ref Point point);
    [DllImport("user32.dll")] static extern IntPtr WindowFromPoint(Point point);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr w,StringBuilder text,int size);
    public static string Caption(IntPtr w) {
        var title=new StringBuilder(160);
        GetWindowText(w,title,160);
        return title.ToString();
    }
    [DllImport("user32.dll")] static extern bool EnumWindows(Callback callback, IntPtr param);
    [DllImport("user32.dll")] static extern int GetWindowThreadProcessId(IntPtr w,out int pid);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr w,StringBuilder cls,int size);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr w,out Rect rect);
    [DllImport("user32.dll")] static extern bool ShowWindowAsync(IntPtr w,int command);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr w);
    [DllImport("user32.dll")] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr w);
    [DllImport("user32.dll")] public static extern bool AllowSetForegroundWindow(int pid);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] static extern IntPtr GetDC(IntPtr w);
    [DllImport("user32.dll")] static extern int ReleaseDC(IntPtr w,IntPtr dc);
    [DllImport("gdi32.dll")] static extern uint GetPixel(IntPtr dc,int x,int y);
    [DllImport("user32.dll")] static extern IntPtr SendMessageTimeout(IntPtr w,int msg,IntPtr a,IntPtr b,uint flags,uint timeout,out IntPtr result);
    public static bool Owned(IntPtr w,int id) {
        GetWindowThreadProcessId(w,out int pid);
        return pid==id;
    }
    public static IntPtr Find(int id,bool emulator) {
        IntPtr found=IntPtr.Zero;
        EnumWindows((w,param) => {
            if (!Owned(w,id)) return true;
            StringBuilder cls=new StringBuilder(160);
            GetClassName(w,cls,160);
            if (emulator ? !cls.ToString().ToLowerInvariant().Contains("snes9x") : cls.ToString()!="DLSS5IT.Source") return true;
            if (!GetClientRect(w,out var r) || r.w<160 || r.h<90) return true;
            if (!IsWindowVisible(w)) {
                if (emulator) ShowWindowAsync(w,5);
                return true;
            }
            found=w;
            return false;
        },IntPtr.Zero);
        return found;
    }
    public static string Describe(IntPtr w) {
        var previous=SetThreadDpiAwarenessContext((IntPtr)(-4));
        try {
            GetClientRect(w,out var r);
            return $"{r.w}x{r.h} active={GetForegroundWindow()==w}";
        } finally { SetThreadDpiAwarenessContext(previous); }
    }
    public static int Video(IntPtr w,int code) {
        if (SendMessageTimeout(w,0x8000+123,(IntPtr)code,IntPtr.Zero,2,2000,out var result)==IntPtr.Zero) throw new Exception("WM_APP timeout");
        return result.ToInt32()-1;
    }
    // Sample only visible points of the exact source PID. No pixels are saved.
    public static int[] Animation(IntPtr w,int id) {
        return Sample(w,id,false);
    }
    public static int[] CentreAnimation(IntPtr w,int id) {
        var previous=SetThreadDpiAwarenessContext((IntPtr)(-4));
        if (previous==IntPtr.Zero) throw new Exception("DPI context");
        try { return Sample(w,id,true); }
        finally { SetThreadDpiAwarenessContext(previous); }
    }
    static int ChannelChange(uint a,uint b,int shift) {
        return Math.Abs((int)((a>>shift)&255u)-(int)((b>>shift)&255u));
    }
    static int[] Sample(IntPtr w,int id,bool centre) {
        var colours=new HashSet<uint>();
        var last=new uint[6];
        var seen=new bool[6];
        int changes=0, samples=0;
        for(int i=0;i<20;i++) {
            if (Owned(w,id) && GetForegroundWindow()==w && GetClientRect(w,out var r)) {
                IntPtr dc=GetDC(IntPtr.Zero);
                if (dc!=IntPtr.Zero) {
                    try {
                        for (int j=0;j<last.Length;j++) {
                            var pt=centre ? new Point{x=r.w/2+(j-3)*36,y=r.h/2+(j-3)*21}
                                          : new Point{x=r.w*(j+3)/12,y=r.h/2+j*13};
                            if (!ClientToScreen(w,ref pt) || WindowFromPoint(pt)!=w) continue;
                            var colour=GetPixel(dc,pt.x,pt.y);
                            if (colour==0xffffffffu) continue;
                            colours.Add(colour);
                            if (seen[j] && last[j]!=colour && (!centre ||
                                ChannelChange(last[j],colour,0)>=24 || ChannelChange(last[j],colour,8)>=24 ||
                                ChannelChange(last[j],colour,16)>=24)) changes++;
                            last[j]=colour;
                            seen[j]=true;
                        }
                        samples++;
                    } finally { ReleaseDC(IntPtr.Zero,dc); }
                }
            }
            System.Threading.Thread.Sleep(51);
        }
        return new int[]{samples,colours.Count,changes};
    }
}
'@
}

$run = Join-Path $root ("runs/sources-{0:yyyyMMdd-HHmmss-fff}-{1}" -f (Get-Date),$PID)
$null = New-Item -ItemType Directory $run
Write-Output $run
$uiLog = Join-Path $root 'local/ui-test.log'

function Close-LensTestProcess([Diagnostics.Process]$Process) {
    if (!$Process -or $Process.HasExited) {return}
    $Process.Refresh()
    $null=$Process.CloseMainWindow()
    if (!$Process.WaitForExit(8000)) {throw "Processus de test encore ouvert, PID $($Process.Id)"}
}

function Invoke-LensSource([string]$Kind,[string]$Folder) {
    $null = New-Item -ItemType Directory $Folder
    $isEmulator = $Kind -eq 'emulator'
    $binary = $fixture
    $media = switch ($Kind) {
        photo {Join-Path $root 'local/corpus/curiosity.png'}
        text {Join-Path $root 'local/corpus/wesnoth.png'}
        video {$clip}
        default {'unused'}
    }
    $arguments = @($Kind, ('"{0}"' -f $media), $VideoWidth)
    if ($Kind -eq 'gpu') {
        $binary=Join-Path (Split-Path $App) 'DLSS5IT-Source.exe'
        $arguments=@(('"{0}"' -f (Join-Path $root 'docs/images/live.png')))
    }
    if ($Kind -eq 'game') {
        $gameExe=switch ($GameApi) { DX11 {'GateRun.exe'} DX12 {'GateRun12.exe'} Vulkan {'GateRunVk.exe'} }
        $binary=(Resolve-Path -LiteralPath (Join-Path $GameDirectory $gameExe)).Path
        foreach ($name in $gameExe,'DLSS5IT-Game.addon64') {
            $expected=Get-FileHash -LiteralPath (Join-Path (Split-Path $App) $name)
            if ((Get-FileHash -LiteralPath (Join-Path $GameDirectory $name)).Hash -ne $expected.Hash) {
                throw "Version de test différente de la compilation indiquée pour $name"
            }
        }
        $arguments=if ($Argument -eq '--game-benchmark') { '--benchmark' } else { '--test' }
    }
    $variables = @{}
    if ($Kind -eq 'gpu') { $variables.DLSS5IT_TEST_ORBIT_LEGACY=[string][int][bool]$LegacyGpuSource }
    if ($Kind -eq 'game' -and $GameApi -eq 'Vulkan') {
        # Restrict the optional layer to this fixture process. Never register
        # the layer system-wide or change the environment of the reader.
        foreach ($file in 'ReShade64.json','ReShade64.dll','ReShade.ini') {
            if (!(Test-Path -LiteralPath (Join-Path $GameDirectory $file) -PathType Leaf)) {
                throw "Gate Run Vulkan nécessite $file dans $GameDirectory."
            }
        }
        $variables.VK_LAYER_PATH=(Resolve-Path -LiteralPath $GameDirectory).Path
        $variables.VK_INSTANCE_LAYERS='VK_LAYER_reshade'
        $variables.DLSS5IT_TEST_MAILBOX=if ($VulkanMailbox) { '1' } else { $null }
        $variables.DLSS5IT_TEST_MAILBOX_FPS=if ($VulkanMailbox) { "$VulkanFps" } else { $null }
    }
    if ($DirectGpu) { $variables.DLSS5IT_TEST_SOURCE_GPU='1' }
    if ($FixtureMouse) { $variables.DLSS5IT_FIXTURE_MOUSE='1' }
    if ($Kind -eq 'video' -and !$Check -and $shortFloating) {
        $variables.DLSS5IT_TEST_SOURCE_TRACE='1'
    }
    if ($isEmulator) {
        if ((Get-FileHash -LiteralPath $player).Hash -ne $playerHash) {throw 'Snes9x inattendu'}
        & (Join-Path $src 'chart.ps1') -Destination (Join-Path $Folder 'grid.sfc')
        $binary = Join-Path $Folder 'snes9x-x64.exe'
        Copy-Item -LiteralPath $player -Destination $binary
        $arguments = @(('"{0}"' -f (Join-Path $Folder 'grid.sfc')))
        $variables = @{APPDATA=$Folder;LOCALAPPDATA=$Folder;USERPROFILE=$Folder;TEMP=$Folder;TMP=$Folder}
        @'
[Config]
Lock = TRUE
[Sound]
Mute = TRUE
[Settings\Win]
PauseWhenInactive = FALSE
AddToRegistry = FALSE
[Controls\Win]
Input:Background = OFF
Input:BackgroundKeyHotkeys = OFF
[Display\Win]
Window:Left = 250
Window:Top = 250
Window:Width = 960
Window:Height = 720
Window:Maximized = FALSE
OutputMethod = 1
Stretch:Enabled = TRUE
Stretch:BilinearFilter = FALSE
Fullscreen:Enabled = FALSE
Fullscreen:FullscreenOnOpen = FALSE
HideMenu = TRUE
'@ | Set-Content -LiteralPath (Join-Path $Folder 'snes9x.conf') -Encoding ascii
    }

    $target = $test = $null
    try {
        $target = Start-Process -FilePath $binary -ArgumentList $arguments -WorkingDirectory $Folder -WindowStyle Hidden -Environment $variables -PassThru
        $limit = [DateTime]::UtcNow.AddSeconds(12)
        do {
            Start-Sleep -Milliseconds 100
            if ($target.HasExited) {throw "Arrêt imprévu de $Kind ($($target.ExitCode))"}
            $window = [LensTestTarget]::Find($target.Id,$isEmulator)
        } until ($window -ne [IntPtr]::Zero -or [DateTime]::UtcNow -gt $limit)
        if ($window -eq [IntPtr]::Zero) {throw "Fenêtre $Kind absente"}
        if ($Argument -notin '--rate-test','--pipeline-test','--orbit-latency-test') { $null = [LensTestTarget]::SetForegroundWindow($window) }
        Start-Sleep -Milliseconds $(if ($isEmulator) {1700} else {300})
        $target.Refresh()
        if ($target.HasExited) {throw "Cible fermée $($target.Id) code=$($target.ExitCode)"}
        if (![LensTestTarget]::Owned($window,$target.Id)) {
            # Some Direct3D programs replace the initial HWND during start-up.
            $window = [LensTestTarget]::Find($target.Id,$isEmulator)
            if ($window -eq [IntPtr]::Zero) {throw "Fenêtre fermée $($target.Id) autre=$($target.MainWindowHandle)"}
            $null = [LensTestTarget]::SetForegroundWindow($window)
        }
        $trace = Join-Path $Folder 'source.log'
        "$Kind pid=$($target.Id) hwnd=$window $([LensTestTarget]::Describe($window))" | Tee-Object -FilePath $trace
        if ($Kind -eq 'game') { "Gate Run $GameApi $arguments" | Tee-Object -FilePath $trace -Append }
        if ($isEmulator -and [LensTestTarget]::Caption($window) -notlike 'grid - Snes9x*') {
            throw 'Snes9x démarré sans la carte de test'
        }
        if ($Check) {
            if ($Kind -eq 'video') {
                $start = [LensTestTarget]::Video($window,4)
                Start-Sleep -Milliseconds 1000
                $pause = [LensTestTarget]::Video($window,1)
                Start-Sleep -Milliseconds 280
                $held = [LensTestTarget]::Video($window,4)
                $seek = [LensTestTarget]::Video($window,2)
                $resume = [LensTestTarget]::Video($window,3)
                Start-Sleep -Milliseconds 500
                $end = [LensTestTarget]::Video($window,4)
                "start=$start pause=$pause held=$held seek=$seek resume=$resume end=$end" | Tee-Object -FilePath $trace -Append
                if ($start -lt 0 -or $pause -le $start -or $held -ne $pause -or $seek -ne 240 -or $resume -ne 240 -or $end -le $resume) {throw 'Échec commandes vidéo'}
            }
            if ($isEmulator -or $Kind -in 'animated','d3d') {
                if ($isEmulator) {
                    $count,$colours,$changes = [LensTestTarget]::Animation($window,$target.Id)
                } else {
                    $count,$colours,$changes = [LensTestTarget]::CentreAnimation($window,$target.Id)
                }
                "samples=$count colors=$colours changes=$changes" | Tee-Object -FilePath $trace -Append
                if ($colours -lt 3 -or $changes -lt 4) {throw 'Animation non confirmée'}
            }
        } else {
            $envs = @{DLSS5IT_TEST_SOURCE=$Kind;DLSS5IT_TEST_PID="$($target.Id)";DLSS5IT_TEST_HWND="$window"}
            if ($Argument -eq '--orbit-latency-test') {
                $envs.DLSS5IT_TEST_ORBIT_INPUT=$OrbitInput
                $envs.DLSS5IT_TEST_ORBIT_SYNC=[string]$OrbitSync
                $envs.DLSS5IT_TEST_ORBIT_CAP=[string]$OrbitFps
                $envs.DLSS5IT_TEST_ORBIT_LEGACY=$variables.DLSS5IT_TEST_ORBIT_LEGACY
                $envs.DLSS5IT_TEST_ORBIT_LONG=[string][int][bool]$LongOrbit
            }
            # Keep the same player and presentation clock across both builds.
            $destination = $Folder
            foreach ($binaryPath in @($App,$CompareApp)) {
                if (!$binaryPath) {continue}
                if ($test) {
                    $destination = Join-Path $run '2-video'
                    $null = New-Item -ItemType Directory $destination
                    Copy-Item -LiteralPath $trace -Destination $destination
                }
                if ($DirectGpu) {
                    $useWindows = $CompareApp -and ([bool]$WindowsFirst -ne [bool]$test)
                    $envs.DLSS5IT_TEST_INPUT = if ($useWindows) { 'windows' } else { 'gpu' }
                }
                $before = [DateTime]::UtcNow
                $test = Start-Process -FilePath $binaryPath -ArgumentList $Argument -Environment $envs -WorkingDirectory $root -WindowStyle Hidden -PassThru
                $null = [LensTestTarget]::AllowSetForegroundWindow($test.Id)
                if (!$test.WaitForExit($Timeout*1000)) {throw "Délai dépassé, test $Kind"}
                if (!(Test-Path -LiteralPath $uiLog) -or (Get-Item -LiteralPath $uiLog).LastWriteTimeUtc -lt $before) {
                    throw "Aucun nouveau journal du test $Kind"
                }
                Copy-Item -LiteralPath $uiLog -Destination $destination
                $last=Get-Content -LiteralPath $uiLog -Tail 1
                if ($test.ExitCode -ne 0 -or $last -notmatch '\bOK\s*$') {throw "Échec $Kind ($($test.ExitCode)) $last"}
                if ($CompareApp) {
                    $id = (Get-Content -LiteralPath $uiLog -TotalCount 1).Split(' ')[0]
                    $adapter = Join-Path (Split-Path $binaryPath) 'lens-nvngx.dll'
                    "$id $((Get-FileHash -LiteralPath $binaryPath).Hash) $((Get-FileHash -LiteralPath $adapter).Hash)" |
                        Tee-Object -FilePath (Join-Path $destination 'build.log')
                }
            }
        }
    } finally {
        try { Close-LensTestProcess $test } finally { Close-LensTestProcess $target }
    }
    if ($CompareApp) {
        Copy-Item -LiteralPath (Join-Path $Folder 'video.log') -Destination $destination
        $presentTrace = Join-Path $Folder 'video-present.csv'
        if (Test-Path -LiteralPath $presentTrace) {
            Copy-Item -LiteralPath $presentTrace -Destination $destination
        }
    }
    "OK $Kind" | Tee-Object -FilePath $trace -Append
}
$index=0
$errors=@()
foreach ($item in $Source) {
    ++$index
    try { Invoke-LensSource $item (Join-Path $run "$index-$item") }
    catch {
        $failure = "$item $($_.Exception.Message)"
        $errors += $failure
        Write-Warning $failure
        $failure | Add-Content -LiteralPath (Join-Path $run 'failures.log')
        if ($failure -match 'encore ouvert') {break}
    }
}
if ($errors.Count) {throw "$($errors.Count) échec(s) dans $run"}
