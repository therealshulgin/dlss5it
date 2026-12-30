// Only --regions runs without a desktop. No test saves frames or sends input.
#include "capture.hpp"
#include "desktop_damage.hpp"
#include "clip_counter.hpp"
#include <dwmapi.h>
#include <roapi.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <format>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
constexpr int width = 240, height = 160;
constexpr RECT marker{96, 64, 144, 96};
constexpr int stripX = 56, stripY = 44, stripWidth = 128;
constexpr wchar_t windowClass[] = L"DLSS5IT.CaptureTest";

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

// Exercise the same metadata reader as a real output without WGC, a driver
// or an interactive session. A transient failure must never reuse old boxes.
void regionTests() {
    struct Output {
        std::vector<RECT> dirty;
        std::vector<DXGI_OUTDUPL_MOVE_RECT> moves;
        HRESULT moveResult=S_OK,dirtyResult=S_OK;
        HRESULT GetFrameMoveRects(UINT size,DXGI_OUTDUPL_MOVE_RECT* buffer,UINT* used) {
            *used=UINT(moves.size()*sizeof(*buffer));
            if (*used>size) return DXGI_ERROR_MORE_DATA;
            std::copy(moves.begin(),moves.end(),buffer);
            return moveResult;
        }
        HRESULT GetFrameDirtyRects(UINT size,RECT* buffer,UINT* used) {
            *used=UINT(dirty.size()*sizeof(*buffer));
            if (*used>size) return DXGI_ERROR_MORE_DATA;
            std::copy(dirty.begin(),dirty.end(),buffer);
            return dirtyResult;
        }
        DXGI_OUTDUPL_FRAME_INFO frame() const {
            DXGI_OUTDUPL_FRAME_INFO value{};
            value.AccumulatedFrames=1;
            value.TotalMetadataBufferSize=UINT(dirty.size()*sizeof(RECT)+moves.size()*sizeof(DXGI_OUTDUPL_MOVE_RECT));
            return value;
        }
    } output;
    lens::DesktopDamage delta;
    const RECT roi{100,80,300,180};
    auto read=[&](DXGI_OUTDUPL_FRAME_INFO info) { return delta.read(output,info,3840,2160); };
    auto fallback=[&](DXGI_OUTDUPL_FRAME_INFO info) {
        require(read(info) && delta.regions().empty() && delta.touches(roi),"Unsafe metadata skipped a crop");
    };
    fallback(output.frame());
    output.dirty={{0,0,100,100},{300,80,360,120},{100,180,200,190},{100,70,200,80}};
    require(read(output.frame()) && delta.count==4 && !delta.touches(roi),"Adjacent edits touched crop");
    output.dirty.push_back({299,179,300,180});
    require(read(output.frame()) && delta.touches(roi) && delta.pixels==14401,"Last changed pixel missed");
    output.dirty.clear();
    output.moves={{{500,200},{100,80,120,100}}};
    require(read(output.frame()) && delta.count==2 && delta.pixels==800 &&
            delta.touches(roi) && delta.touches({500,200,520,220}),"Move source or destination missing");
    output.moves={{{501,201},{500,200,510,210}}};
    output.dirty={{503,202,509,208}};
    require(read(output.frame()) && delta.count==3 && !delta.touches(roi) &&
            delta.touches({510,210,511,211}),"Off-crop move or overlap lost");
    auto info=output.frame();
    info.AccumulatedFrames=2;
    fallback(info);
    info=output.frame();
    info.RectsCoalesced=TRUE;
    fallback(info);
    info=output.frame();
    info.ProtectedContentMaskedOut=TRUE;
    fallback(info);
    info=output.frame();
    ++info.TotalMetadataBufferSize;
    fallback(info);
    output.moveResult=DXGI_ERROR_MORE_DATA;
    fallback(output.frame());
    output.moveResult=S_OK;
    output.dirtyResult=DXGI_ERROR_ACCESS_LOST;
    require(!read(output.frame()) && !delta.count,"Lost session not invalidated");
    output.dirtyResult=S_OK;
    output.moves[0].SourcePoint.x=LONG_MAX;
    fallback(output.frame());
    output.moves.clear();
    output.dirty={{0,0,2,2},{3,0,3,1}};
    fallback(output.frame());
    output.dirty={{-1,0,1,1}};
    fallback(output.frame());
    output.dirty={{0,0,3840,2161}};
    fallback(output.frame());
    output.dirty.assign(lens::DesktopDamage::capacity+1,RECT{0,0,2,2});
    fallback(output.frame());
    std::cout<<"PASS | desktop regions, one pixel, moves, overlap, loss and conservative fallback\n";
}

int duration(int argc, char** argv) {
    if (argc == 1) return 2;
    if (argc == 2 && std::string_view(argv[1]) == "--long") return 60;
    if (argc == 3 && std::string_view(argv[1]) == "--seconds") {
        std::string_view arg(argv[2]);
        int n = 0;
        const auto end = arg.data() + arg.size();
        const auto [pos, ec] = std::from_chars(arg.data(), end, n);
        if (pos == end && ec == std::errc{} && n >= 1 && n <= 600) return n;
    }
    throw std::invalid_argument("Usage: capture-tests [--regions | --long | --seconds 1..600 | --lifecycle | --duplication | --video-latency | --monitor-latency | --duplication-latency]");
}

// Run via tools/sources.ps1 with the same instrumented video as the direct
// benchmark. No presentation window or neural processing in this control.
void videoLatency(bool monitor,bool duplication) {
    std::ofstream log("local/ui-test.log");
    log.exceptions(std::ios::badbit | std::ios::failbit);
    auto variable=[](const wchar_t* name) {
        wchar_t value[64]{};
        const auto n=GetEnvironmentVariableW(name,value,64);
        require(n>0 && n<64,"Run with tools/sources.ps1 -Source video");
        return std::wstring(value);
    };
    try {
        const auto target=reinterpret_cast<HWND>(std::stoull(variable(L"DLSS5IT_TEST_HWND")));
        const DWORD pid=std::stoul(variable(L"DLSS5IT_TEST_PID"));
        wchar_t cls[64]{};
        require(variable(L"DLSS5IT_TEST_SOURCE")==L"video" && GetClassNameW(target,cls,64)
                && std::wstring_view(cls)==L"DLSS5IT.Source","Expected controlled video window");
        auto client=[&] {
            DWORD owner=0;
            RECT area{};
            require(GetWindowThreadProcessId(target,&owner) && owner==pid && IsWindowVisible(target) &&
                    !IsIconic(target) && GetClientRect(target,&area),"Controlled video unavailable");
            MapWindowPoints(target,nullptr,reinterpret_cast<POINT*>(&area),2);
            return area;
        };
        const auto bounds=client();
        const auto name=std::format(L"Local\\DLSS5ITClip-{}",pid);
        const auto mapping=OpenFileMappingW(FILE_MAP_READ,FALSE,name.c_str());
        require(mapping!=nullptr,"Missing video time code table");
        struct Handle { HANDLE h; ~Handle() { CloseHandle(h); } } close{mapping};
        const auto view=MapViewOfFile(mapping,FILE_MAP_READ,0,0,65536*sizeof(LONG64));
        require(view!=nullptr,"Cannot map video time code table");
        struct View { void* ptr; ~View() { UnmapViewOfFile(ptr); } } unmap{view};
        const auto* ticks=static_cast<const volatile LONG64*>(view);
        LARGE_INTEGER frequency{};
        QueryPerformanceFrequency(&frequency);
        const auto tick=[] { LARGE_INTEGER n{}; QueryPerformanceCounter(&n); return n.QuadPart; };
        const double ms=1000./double(frequency.QuadPart);
        lens::Gpu gpu(false);
        lens::CaptureContext bridge(gpu);
        lens::ClipCounter counter;
        auto capture=monitor ? std::make_unique<lens::Capture>(bridge,MonitorFromWindow(target,MONITOR_DEFAULTTONULL),duplication)
                             : std::make_unique<lens::Capture>(bridge,target);
        require(capture->desktopDuplication()==duplication,"Requested capture path unavailable");
        const auto start=Clock::now()+2s, end=start+5s;
        std::vector<double> acquire, complete, transfer;
        int previous=-1;
        unsigned changes=0;
        while (Clock::now()<end) {
            capture->waitForFrame(8);
            const auto rect=client();
            require(EqualRect(&bounds,&rect),"Video window moved during measurement");
            const bool fresh=capture->poll(rect);
            require(capture->desktopDuplication()==duplication,"Capture method changed during measurement");
            if (!fresh) continue;
            const auto received=tick();
            counter.record(gpu,gpu.begin(),capture->texture(),0,0);
            gpu.finish();
            const auto copied=tick();
            const int code=counter.read();
            const auto source=ticks[code];
            const auto now=Clock::now();
            if (now<start || now>=end) continue;
            require(source>0 && received>=source,"Invalid video code or clock");
            if (code!=previous) ++changes;
            previous=code;
            acquire.push_back(double(received-source)*ms);
            complete.push_back(double(copied-source)*ms);
            transfer.push_back(double(copied-received)*ms);
        }
        require(changes>=15,"Video time codes stalled");
        log<<"Video control "<<(monitor ? "monitor " : "window ")<<bounds.right-bounds.left<<"x"<<bounds.bottom-bounds.top
           <<" pid="<<pid<<" warmup=2s sample=5s observations="<<acquire.size()<<" changes="<<changes<<"\n";
        const auto report=[&](const char* label,std::vector<double>& values) {
            std::sort(values.begin(),values.end());
            const auto n=values.size();
            log<<std::format("{} median={:.3f} ms p95={:.3f} ms\n",label,
                (values[n/2]+values[(n-1)/2])/2,values[(95*n-1)/100]);
        };
        report(duplication ? "Source Present to DXGI poll" : "Source Present to WGC poll",acquire);
        report(duplication ? "DXGI poll to GPU fence" : "WGC poll to GPU fence",transfer);
        report("Source Present to GPU fence",complete);
        log<<"OK\n";
    } catch (const std::exception& e) {
        log<<"FAIL "<<e.what()<<"\n";
        throw;
    }
}

// RGB values are written into a top-down 32-bit DIB in BGRA byte order.
// The two grids use different periods, making a one-pixel error detectable.
uint32_t pattern(int x, int y) {
    return 0xff000000u | ((x / 9 % 2 ? 110u : 37u) << 16)
         | ((y / 7 % 2 ? 146u : 74u) << 8) | (x / 32 % 2 ? 153u : 112u);
}

uint32_t witness(int x, int y) {
    return (x / 8 + y / 8) % 2 ? 0xffed238cu : 0xffffaa52u;
}

struct TestWindow {
    HWND hwnd = nullptr;
    BITMAPINFO dib{};
    std::vector<uint32_t> pixels;

    static LRESULT CALLBACK proc(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }
        if (msg == WM_PAINT) {
            auto* self = reinterpret_cast<TestWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
            PAINTSTRUCT ps{};
            const auto dc = BeginPaint(window, &ps);
            const auto w = self->dib.bmiHeader.biWidth, h = -self->dib.bmiHeader.biHeight;
            SetDIBitsToDevice(dc, 0, 0, w, h, 0, 0, 0, h, self->pixels.data(), &self->dib, DIB_RGB_COLORS);
            EndPaint(window, &ps);
            return 0;
        }
        return DefWindowProcW(window, msg, wp, lp);
    }

    TestWindow(int x, int y, bool overlay) {
        const int w = overlay ? marker.right - marker.left : width;
        const int h = overlay ? marker.bottom - marker.top : height;
        dib.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
        pixels.resize(size_t(w) * h);
        for (int j = 0; j < h; ++j)
            for (int i = 0; i < w; ++i)
                pixels[size_t(j) * w + i] = overlay ? witness(i, j) : pattern(i, j);
        const DWORD extra = overlay ? WS_EX_LAYERED | WS_EX_TRANSPARENT : 0;
        hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | extra,
            windowClass, overlay ? L"DLSS5IT witness" : L"DLSS5IT WGC test",
            WS_POPUP | WS_DISABLED, x, y, w, h, nullptr, nullptr, GetModuleHandleW(nullptr), this);
        require(hwnd != nullptr, "Cannot create test window");
        if (overlay && !SetLayeredWindowAttributes(hwnd, 0, 255, LWA_ALPHA)) {
            DestroyWindow(hwnd);
            throw std::runtime_error("Cannot configure the layered witness window");
        }
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        UpdateWindow(hwnd);
    }

    ~TestWindow() { DestroyWindow(hwnd); }
    TestWindow(const TestWindow&) = delete;
    TestWindow& operator=(const TestWindow&) = delete;

    void animate(int phase) {
        for (int y = stripY; y < stripY + 6; ++y)
            for (int x = 0; x < stripWidth; ++x)
                pixels[size_t(y) * width + stripX + x] = x / 8 == phase ? 0xffe6f4f6u : 0xff263844u;
        const RECT region{stripX, stripY, stripX + stripWidth, stripY + 6};
        InvalidateRect(hwnd, &region, FALSE);
        UpdateWindow(hwnd);
    }
};

struct Sample {
    int errors = 0, visible = 0, maxError = 0, phase = -1;
};

Sample verify(lens::Gpu& gpu, ID3D12Resource* tex, RECT area, bool expectMarker) {
    const auto desc = tex->GetDesc();
    const UINT w = UINT(area.right - area.left), h = UINT(area.bottom - area.top);
    require(desc.Width == w && desc.Height == h && desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM,
            "Crop dimensions or format mismatch");
    const auto bytes = gpu.read(tex);
    Sample s;
    for (int y = area.top; y < area.bottom; ++y) {
        for (int x = area.left; x < area.right; ++x) {
            const auto* pixel = bytes.data() + 4 * (size_t(y - area.top) * w + (x - area.left));
            if (y >= stripY && y < stripY + 6 && x >= stripX && x < stripX + stripWidth) {
                if (y == stripY && pixel[2] > 170) s.phase = (x - stripX) / 8;
                continue;
            }
            const bool underMarker = PtInRect(&marker, POINT{x, y}) != FALSE;
            if (underMarker && pixel[2] > 170) ++s.visible;
            const auto color = underMarker && expectMarker
                ? witness(x - marker.left, y - marker.top) : pattern(x, y);
            int error = 0;
            for (int c = 0; c < 3; ++c)
                error = std::max(error, std::abs(int(pixel[c]) - int((color >> (c * 8)) & 255)));
            if (error > 3) ++s.errors;
            s.maxError = std::max(s.maxError, error);
        }
    }
    return s;
}

void test(int seconds,bool lifecycle,bool duplication) {
    lens::Gpu gpu(false);
    const auto display = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    require(GetMonitorInfoW(display, &info) != FALSE, "Primary monitor missing");
    RECT work = info.rcWork;
    require(work.right - work.left >= width + 64 && work.bottom - work.top >= height + 64,
            "Desktop too small for test");
    const int left = work.right - width - 32, top = work.top + 32;
    WNDCLASSW cls{};
    cls.lpfnWndProc = TestWindow::proc;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = windowClass;
    require(RegisterClassW(&cls) != 0, "Test window registration failed");
    TestWindow board(left, top, false);
    TestWindow overlay(left + marker.left, top + marker.top, true);
    require(SUCCEEDED(DwmFlush()), "DWM unavailable");
    const UINT dpi = GetDpiForWindow(board.hwnd);
    std::cout << gpu.info() << "\nDPI " << dpi << " (" << MulDiv(int(dpi), 100, 96)
              << "%) | duration " << seconds << " s\n";

    lens::CaptureContext bridge(gpu);
    if (lifecycle) {
        RECT area{left+16,top+16,left+224,top+144};
        DWORD warm=0,last=0;
        for (int i=0;i<32;++i) {
            const bool window=i%2!=0;
            {
                auto session=window ? std::make_unique<lens::Capture>(bridge,board.hwnd)
                                    : std::make_unique<lens::Capture>(bridge,display);
                require(session->contentSerial()==0,"A new session inherited a content serial");
                RECT region=area;
                if (window) require(GetWindowRect(board.hwnd,&region)!=FALSE,"Missing fixture");
                auto limit=Clock::now()+5s;
                while (!session->poll(region)) {
                    MSG msg{};
                    while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
                        TranslateMessage(&msg);
                        DispatchMessageW(&msg);
                    }
                    if (Clock::now()>=limit) throw std::runtime_error("No capture during lifecycle test");
                    board.animate(i%16);
                    Sleep(15);
                }
                require(session->contentSerial()==1,"First capture must publish exactly one crop");
                session->refreshPending();
                require(session->contentSerial()==1,"Pending frame replaced the published crop");
                gpu.begin();
                gpu.finish();
            }
            Sleep(150);
            require(GetProcessHandleCount(GetCurrentProcess(),&last),"Handle count unavailable");
            if (i==7) warm=last;
            std::cout<<"close "<<i+1<<(window ? " HWND" : " monitor")<<" handles="<<last<<"\n";
        }
        // The driver returns a few handles asynchronously. One handle per
        // new capture would produce +24 between these two identical states.
        require(last<=warm+12,"Repeated capture handle growth");
        std::cout<<"PASS | 32 sessions | handles after warmup "<<warm<<" -> "<<last<<"\n";
        return;
    }
    lens::Capture capture(bridge, display, duplication);
    require(capture.desktopDuplication()==duplication,"Requested capture path unavailable");
    std::cout << "Capture " << (duplication ? "DXGI Desktop Duplication" : "WGC") << '\n';
    auto animateAt = Clock::now();
    int phase = 0;
    auto poll = [&](RECT local, bool expectMarker, Sample& result) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        RECT screen = local;
        OffsetRect(&screen, left, top);
        const RECT expected{left, top, left + width, top + height};
        RECT actual{}, intersection{};
        require(IsWindowVisible(board.hwnd) && IsWindowVisible(overlay.hwnd)
                && GetWindowRect(board.hwnd, &actual) && EqualRect(&expected, &actual)
                && IntersectRect(&intersection, &screen, &actual) && EqualRect(&intersection, &screen),
                "Test window moved, closed or invalid crop");
        if (Clock::now() >= animateAt) {
            board.animate(phase++ % 16);
            animateAt = Clock::now() + 33ms;
        }
        const auto serial=capture.contentSerial();
        if (!capture.poll(screen)) {
            require(capture.contentSerial()==serial,"Idle monitor poll advanced the content serial");
            capture.waitForFrame(2);
            return false;
        }
        require(capture.contentSerial()==serial+1,"Monitor frame or recrop missed a content serial");
        result = verify(gpu, capture.texture(), local, expectMarker);
        return true;
    };

    auto awaitMatch = [&](RECT local, bool visible, const char* label) {
        const auto until = Clock::now() + 5s;
        Sample sample;
        while (Clock::now() < until) {
            if (!poll(local, visible, sample)) continue;
            if (sample.errors == 0 && (visible ? sample.visible == 48 * 32 : sample.visible == 0)) {
                std::cout << label << " | max channel error " << sample.maxError
                          << " | witness pixels " << sample.visible << '\n';
                return;
            }
        }
        throw std::runtime_error(std::format("{} timed out: {} mismatches, {} witness pixels, max error {}",
                                             label, sample.errors, sample.visible, sample.maxError));
    };
    const RECT base{16, 16, 224, 144};
    awaitMatch(base, true, "Positive control");
    require(SetWindowDisplayAffinity(overlay.hwnd, WDA_EXCLUDEFROMCAPTURE) != FALSE,
            "SetWindowDisplayAffinity failed");
    DWORD affinity = 0;
    require(GetWindowDisplayAffinity(overlay.hwnd, &affinity) && affinity == WDA_EXCLUDEFROMCAPTURE,
            "WDA_EXCLUDEFROMCAPTURE not active");
    require(SUCCEEDED(DwmFlush()), "DWM unavailable after exclusion");
    awaitMatch(base, false, "Excluded overlay");
    awaitMatch(RECT{17, 17, 225, 145}, false, "One-pixel x/y offset");
    awaitMatch(RECT{29, 27, 212, 134}, false, "Resized 183x107");
    awaitMatch(base, false, "Restored 208x128");

    const auto start = Clock::now();
    int frames = 0, changes = 0, previousPhase = -1, maxError = 0;
    int64_t previousTimestamp = 0;
    while (Clock::now() - start < std::chrono::seconds(seconds)) {
        Sample s;
        if (!poll(base, false, s)) continue;
        require(s.visible == 0, "Excluded witness leaked into capture");
        require(s.errors == 0, "Animated test pixel mismatch (check SDR and occlusion)");
        require(capture.time100ns() >= previousTimestamp, "Non-monotonic capture timestamp");
        if (capture.time100ns() > previousTimestamp) ++frames;
        previousTimestamp = capture.time100ns();
        if (s.phase >= 0 && s.phase != previousPhase) ++changes;
        previousPhase = s.phase;
        maxError = std::max(maxError, s.maxError);
    }
    require(changes >= seconds * 3 && frames >= changes, "Animation or frame timestamps stalled");
    require(capture.desktopDuplication()==duplication,"Unexpected backend switch");
    if (duplication) {
        // Stop animating the board. Exercise the single-copy full output
        // and recrop it immediately without depending on another redraw.
        // Only the test board's crop is ever read back from the GPU.
        RECT area=base;
        OffsetRect(&area,left,top);
        if (work.left+width+64<=left) {
            // A second board animates outside the first crop. DWM may still
            // report overlapping or whole-screen damage, so log suppression
            // separately from the required pixel and publication invariants.
            const int otherLeft=work.left+32;
            TestWindow other(otherLeft,top,false);
            const auto prior=capture.desktopStats();
            for (int step=0;step<12;++step) {
                other.animate(step);
                require(SUCCEEDED(DwmFlush()),"DWM unavailable for off-crop edit");
                const auto deadline=Clock::now()+30ms;
                do {
                    const auto serial=capture.contentSerial();
                    const auto stamp=capture.time100ns();
                    auto* const texture=capture.texture();
                    capture.waitForFrame(4);
                    if (step%2) (void)capture.framePending();
                    require(capture.contentSerial()==serial && capture.time100ns()==stamp &&
                            capture.texture()==texture,"Off-crop scheduling probe replaced source");
                    if (capture.poll(area)) {
                        require(capture.contentSerial()==serial+1 && verify(gpu,capture.texture(),base,false).errors==0,
                                "Off-crop edits damaged source");
                    } else require(capture.contentSerial()==serial && capture.time100ns()==stamp &&
                                   capture.texture()==texture,"Suppressed edit changed source");
                } while (Clock::now()<deadline);
            }
            const auto after=capture.desktopStats();
            std::cout<<"Outside animation | full snapshots "<<after.fullCopies-prior.fullCopies
                     <<" partial "<<after.partialCopies-prior.partialCopies<<" skipped "<<after.outside-prior.outside<<'\n';
            RECT area2=base;
            OffsetRect(&area2,otherLeft,top);
            require(capture.poll(area2),"Cannot move to the idle second board");
            const auto last=verify(gpu,capture.texture(),base,false);
            require(last.errors==0 && last.phase==11,"Last off-crop animation was not cached");
            require(capture.poll(area) && verify(gpu,capture.texture(),base,false).errors==0,
                    "Original board lost after off-crop animation");
        }
        const auto beforeFull=capture.contentSerial();
        require(capture.poll(info.rcMonitor) && capture.contentSerial()==beforeFull+1 &&
                capture.texture()->GetDesc().Width==UINT(info.rcMonitor.right-info.rcMonitor.left) &&
                capture.texture()->GetDesc().Height==UINT(info.rcMonitor.bottom-info.rcMonitor.top),
                "Full desktop crop missing");
        require(capture.poll(area) && capture.contentSerial()==beforeFull+2 &&
                verify(gpu,capture.texture(),base,false).errors==0,"Static recrop failed");
        const auto serial=capture.contentSerial();
        const auto stamp=capture.time100ns();
        auto* const texture=capture.texture();
        board.animate(phase++ % 16);
        const auto until=Clock::now()+2s;
        while (!capture.framePending() && Clock::now()<until) capture.waitForFrame(8);
        require(capture.framePending(),"No pending desktop update");
        capture.refreshPending();
        Sleep(25);
        require(capture.texture()==texture && capture.contentSerial()==serial && capture.time100ns()==stamp,
                "Scheduling probe overwrote published crop");
        require(capture.poll(area) && capture.contentSerial()==serial+1 && capture.time100ns()>=stamp &&
                verify(gpu,capture.texture(),base,false).errors==0,"Lost held DXGI image");
        require(!capture.directGpu(),"Desktop duplication reported as shared GPU input");
        require(capture.desktopDuplication(),"Duplication stopped before simulated loss");
        const auto stats=capture.desktopStats();
        const auto fullPixels=uint64_t(info.rcMonitor.right-info.rcMonitor.left)*(info.rcMonitor.bottom-info.rcMonitor.top);
        std::cout<<"DXGI snapshot | full "<<stats.fullCopies<<" partial "<<stats.partialCopies
                 <<" outside "<<stats.outside<<" copied_pixels "<<stats.fullCopies*fullPixels+stats.partialPixels
                 <<" full_equivalent_pixels "<<(stats.fullCopies+stats.partialCopies)*fullPixels<<'\n';
        capture.simulateDuplicationLoss();
        require(!capture.poll(area) && !capture.desktopDuplication() && !capture.texture() &&
                !capture.time100ns() && capture.contentSerial()==serial+1,"Stale pixels after duplication loss");
        awaitMatch(base,false,"WGC after simulated duplication loss");
        require(!capture.desktopDuplication() && !capture.directGpu(),"WGC fallback did not persist");
    }
    std::cout << "PASS | " << frames << " distinct frames | " << changes
              << " animation changes | max channel error " << maxError << " | 0 leaked witness pixels\n";
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc==2 && std::string_view(argv[1])=="--regions") {
            regionTests();
            return 0;
        }
        const bool lifecycle=argc==2 && std::string_view(argv[1])=="--lifecycle";
        const bool duplication=argc==2 && std::string_view(argv[1])=="--duplication";
        const bool duplicateVideo=argc==2 && std::string_view(argv[1])=="--duplication-latency";
        const bool desktop=duplicateVideo || (argc==2 && std::string_view(argv[1])=="--monitor-latency");
        const bool video=desktop || (argc==2 && std::string_view(argv[1])=="--video-latency");
        const int seconds = lifecycle || video ? 0 : duplication ? 2 : duration(argc, argv);
        require(SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)
                || AreDpiAwarenessContextsEqual(GetThreadDpiAwarenessContext(),
                                                DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2),
                "PerMonitorV2 unavailable");
        require(SUCCEEDED(RoInitialize(RO_INIT_MULTITHREADED)), "WinRT MTA initialization failed");
        struct Apartment { ~Apartment() { RoUninitialize(); } } apartment;
        std::cout << std::unitbuf;
        if (video) videoLatency(desktop,duplicateVideo);
        else test(seconds,lifecycle,duplication);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
