param([string]$Build='build/FG-Tests')
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../../../../..").Path
$libs=(Resolve-Path "$root/$Build/Release").Path
$dir=Join-Path $root 'build/review-f55-arbitrage/worker'
New-Item $dir -ItemType Directory -Force | Out-Null
$vs=& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products '*' -property installationPath
& "$vs/Common7/Tools/Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Host
Push-Location $dir
try {
    $test=Get-Content "$root/tests/live_worker_tests.cpp" -Raw
    $s=$test.Substring(0,$test.IndexOf('void publications(')).Replace("`r","")
    $s=$s.Replace('testWidth=128,testHeight=96','testWidth=960,testHeight=540')
    $s=$s.Replace('struct ProbeContext {',@'
Pixels fixture(int number) {
    Pixels p(testWidth*testHeight*4,255);
    for (unsigned y=0;y<testHeight;y++) for(unsigned x=0;x<testWidth;x++) {
        const int center=200+number*16;
        const int offset=int(x)-center;
        const bool bar=std::abs(offset)<40 && y>=158 && y<248;
        unsigned value=bar ? ((offset+80)%16<6 ? 176 : 242) : (x%80 && y%40 ? 24 : 38);
        for(unsigned k=0;k<3;k++)p[4*(y*testWidth+x)+k]=uint8_t(value);
    }
    return p;
}
struct ProbeContext {
'@)
    $s=$s.Replace('if (number>=allowed) return moved;', 'if (number>=allowed) {++emptyReads;return moved;}')
    $s=$s.Replace('std::vector<uint8_t>(4*testWidth*testHeight,uint8_t(value))','fixture(number)')
    $sink=@'
std::atomic<int> spikeMs{}, delayed{};
struct ProbeSink {
    Gpu& gpu;
    Texture t;
    std::shared_ptr<Pixels> prepared;
    ProbeSink(Gpu& g,HWND,NativeFg*):gpu(g),t(gpu.make(testWidth,testHeight,testFormat,true)){}
    ID3D12Resource* target(unsigned,unsigned){return t.Get();}
    Gpu::Submission submit(ID3D12GraphicsCommandList*) {throw std::runtime_error("unexpected async");}
    double copy(ID3D12GraphicsCommandList*,ID3D12Resource* frame=nullptr) {
        const auto ms=gpu.finish();
        prepared=std::make_shared<Pixels>(gpu.read(frame ? frame : t.Get()));
        // Include exactly one stall in the measured interpolation + copy cost.
        if (flipCalls==4 && spikeMs && !delayed.exchange(1)) Sleep(spikeMs.load());
        return ms;
    }
    HRESULT lastStatus() const {return S_OK;}
    UINT lastPresentId() const { return 0; }
    UINT observedId(UINT* =nullptr) const { return 0; }
    bool flip(bool=false) {
        if (!prepared) throw std::runtime_error("no image");
        displayed.store(prepared);
        if (++flipCalls==holdAt) {
            inHold=true;
            const auto deadline=GetTickCount64()+4000;
            while (holdAt && GetTickCount64()<deadline) Sleep(1);
            inHold=false;
            if (holdAt) throw std::runtime_error("hold timeout");
        }
        return true;
    }
};

'@
    $s=$s.Substring(0,$s.IndexOf('struct ProbeSink {'))+$sink+$s.Substring($s.IndexOf('BOOL fakeAffinity'))
    [IO.File]::WriteAllText("$dir/review_doubles.hpp",$s)
    $flags=@('/nologo','/EHsc','/MD','/std:c++20','/utf-8','/O2','/DNDEBUG','/DWIN32','/D_WINDOWS','/DUNICODE','/D_UNICODE','/DNOMINMAX','/DWIN32_LEAN_AND_MEAN','/D_WIN32_WINNT=0x0A00','/DLENS_DLSSG=1',"/I$root/src",'/I.')
    & cl.exe @flags "$PSScriptRoot/worker.cpp" /link "/LIBPATH:$libs" d3d11.lib dwmapi.lib windowsapp.lib native-fg.lib "$root/local/ngx/lib/nvsdk_ngx_d.lib" render.lib images.lib d3d12.lib dxgi.lib d3dcompiler.lib bcrypt.lib ole32.lib windowscodecs.lib shlwapi.lib wintrust.lib crypt32.lib setupapi.lib user32.lib gdi32.lib shell32.lib oleaut32.lib uuid.lib comdlg32.lib advapi32.lib | Out-Host
    if ($LASTEXITCODE) {throw 'Compilation failed'}
    & ./worker.exe "$root"
    if ($LASTEXITCODE) {throw 'Check the runtime and control results'}
} finally {Pop-Location}
