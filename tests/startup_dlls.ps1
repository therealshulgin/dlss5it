# Interactive Windows smoke test. Run with PowerShell 7 on the built folder.
param([Parameter(Mandatory)][string]$Bin, [string]$IncompatibleBin)
$ErrorActionPreference = 'Stop'
$Bin = (Resolve-Path -LiteralPath $Bin).Path
$scratch = Join-Path $PSScriptRoot "../build/Validation/Dlls-$([guid]::NewGuid().ToString('N'))"
New-Item -ItemType Directory -Path $scratch | Out-Null
$scratch = (Resolve-Path -LiteralPath $scratch).Path

Add-Type -TypeDefinition @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class StartupDialog {
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    static extern IntPtr FindWindowEx(IntPtr parent, IntPtr prev, string type, string title);
    [DllImport("user32.dll")]
    static extern uint GetWindowThreadProcessId(IntPtr window, out int pid);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    static extern IntPtr SendMessageTimeout(IntPtr w, uint msg, int size, StringBuilder text, uint flags, uint ms, out IntPtr result);
    [DllImport("user32.dll")]
    public static extern bool PostMessage(IntPtr w, uint msg, int command, IntPtr data);
    [DllImport("user32.dll")]
    public static extern IntPtr GetDlgItem(IntPtr dialog, int id);
    public static IntPtr Find(int pid, string type) {
        IntPtr w=IntPtr.Zero;
        while ((w=FindWindowEx(IntPtr.Zero,w,type,"DLSS5IT"))!=IntPtr.Zero) {
            GetWindowThreadProcessId(w,out int owner);
            if (owner==pid) return w;
        }
        return IntPtr.Zero;
    }
    public static string Text(IntPtr dialog) {
        IntPtr w=IntPtr.Zero;
        var buffer=new StringBuilder(4096);
        while ((w=FindWindowEx(dialog,w,"Static",null))!=IntPtr.Zero) {
            if (SendMessageTimeout(w,13,buffer.Capacity,buffer,2,500,out IntPtr count)!=IntPtr.Zero &&
                count.ToInt64()>0) return buffer.ToString();
        }
        return "";
    }
}
'@

function Wait-StartupWindow($Process, $Type) {
    for ($i=0; $i -lt 200 -and !$Process.HasExited; $i++) {
        $window = [StartupDialog]::Find($Process.Id,$Type)
        # FindWindowEx can see a dialog before Windows creates its controls.
        if ($window -ne [IntPtr]::Zero -and ($Type -ne '#32770' -or [StartupDialog]::Text($window))) {
            return $window
        }
        Start-Sleep -Milliseconds 50
    }
    $dialog = [StartupDialog]::Find($Process.Id,'#32770')
    if ($dialog -ne [IntPtr]::Zero) { throw [StartupDialog]::Text($dialog) }
    if ($Process.HasExited) { throw "Process $($Process.Id) exited with code $($Process.ExitCode) before $Type appeared" }
    throw "Timed out waiting for $Type from process $($Process.Id)"
}

$cases = 'both','adapter','model','retry','broken','ready'
if ($IncompatibleBin) {
    $oldAdapter = (Resolve-Path -LiteralPath "$IncompatibleBin/lens-nvngx.dll").Path
    $cases += 'mixed'
}
# A portable installation must ignore a model in a parent folder, even if
# the parent looks like a source checkout.
New-Item -ItemType Directory -Path "$scratch/local/model","$scratch/tools" | Out-Null
New-Item -ItemType File -Path "$scratch/local/model/nvngx_dlssnr.dll","$scratch/tools/lab.ps1","$scratch/CMakeLists.txt" | Out-Null
foreach ($case in $cases) {
    $dir = Join-Path $scratch $case
    $folder = if ($case -eq 'model') { $dir } else { "$dir/local/model" }
    New-Item -ItemType Directory -Path $folder | Out-Null
    Copy-Item -LiteralPath "$Bin/DLSS5IT.exe" -Destination $dir
    $adapter = Join-Path $dir 'lens-nvngx.dll'
    $model = Join-Path $dir 'local\model\nvngx_dlssnr.dll'
    if ($case -in 'model','ready') { Copy-Item -LiteralPath "$Bin/lens-nvngx.dll" -Destination $dir }
    if ($case -eq 'broken') { Set-Content -LiteralPath $adapter -Value 'invalid' }
    if ($case -eq 'mixed') { Copy-Item -LiteralPath $oldAdapter -Destination $dir }
    # Inert placeholder. Startup must not load a model before inference.
    if ($case -in 'adapter','ready') { New-Item -ItemType File -Path $model | Out-Null }
    if ($case -eq 'both') {
        $row = "0 1 1 1 0 1 0.25 1 0.5 0.5 10 5 5 1 0 1 1 0 0.5 1 0 1 0.75 1 2 0 0 0.3 0.2 0.4 0.6 1 1`n"
        Set-Content -LiteralPath "$dir/local/preferences-v3.txt" -NoNewline -Value (
            "DLSS5IT 3`n2 1 0 0 2 0`n-3210 -10 -1920 710`n" + $row*4 + "end`n")
    }
    # Deliberately use a working directory containing a valid adapter.
    $options = @{FilePath="$dir/DLSS5IT.exe"; WorkingDirectory=$Bin; WindowStyle='Hidden'; PassThru=$true}
    if ($case -eq 'model') { $options.ArgumentList='--direct' }
    $app = Start-Process @options
    try {
        if ($case -ne 'ready') {
            $dialog = Wait-StartupWindow $app '#32770'
            $text = [StartupDialog]::Text($dialog)
            if ($text.Contains($adapter) -ne ($case -ne 'model') -or
                $text.Contains($model) -ne ($case -ne 'adapter') -or
                ($case -eq 'both' -and !$text.Contains('Modèle manquant')) -or
                ($case -eq 'model' -and !$text.Contains('Missing model')) -or
                ($case -in 'broken','mixed' -and !$text.Contains('Cannot load'))) {
                throw "Unexpected message for $case. $text"
            }
            $command = 2 # IDCANCEL
            if ($case -in 'model','broken','mixed') { $command = 1 } # IDOK
            if ($case -eq 'retry') {
                Copy-Item -LiteralPath "$Bin/lens-nvngx.dll" -Destination $dir
                New-Item -ItemType File -Path $model | Out-Null
                $command = 4 # IDRETRY
            }
            if ($command -eq 1) {
                # Windows can assign IDCANCEL to the only button of an OK box.
                if (![StartupDialog]::PostMessage($dialog,0x10,0,0)) { throw "Cannot close dialog in $case" }
            } else {
                # BM_CLICK can fail on an inactive dialog. Dispatch the button's
                # WM_COMMAND / BN_CLICKED notification without taking focus.
                $button = [StartupDialog]::GetDlgItem($dialog,$command)
                if ($button -eq [IntPtr]::Zero -or ![StartupDialog]::PostMessage($dialog,0x111,$command,$button)) {
                    throw "Cannot click button $command in $case"
                }
            }
        }
        $opens = $case -in 'model','retry','ready'
        if ($opens) {
            $panel = Wait-StartupWindow $app 'DLSS5IT.Studio'
            if (![StartupDialog]::PostMessage($panel,0x10,0,0)) { throw "Cannot close panel in $case" }
        }
        if (!$app.WaitForExit(10000)) {
            $dialog = [StartupDialog]::Find($app.Id,'#32770')
            $details = if ($dialog -ne [IntPtr]::Zero) { [StartupDialog]::Text($dialog) } else { 'No dialog found.' }
            throw "Timed out after 10 s waiting for $case (PID $($app.Id)) to exit. $details"
        }
        if ($app.ExitCode -ne [int](!$opens)) {
            throw "Unexpected exit in $case. Code $($app.ExitCode)"
        }
        "PASS $case"
    } finally {
        if (!$app.HasExited) { $app.Kill() }
        $app.Dispose()
    }
}
