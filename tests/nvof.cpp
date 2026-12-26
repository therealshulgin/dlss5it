#include "nvof.hpp"
#include <nvOpticalFlowCuda.h>
#include <DirectXPackedVector.h>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>
#include <iostream>
#include <stdexcept>

namespace lens::test {
namespace {

void check(CUresult status, const char* where) {
    if (status == CUDA_SUCCESS) return;
    const char* name = nullptr;
    cuGetErrorName(status,&name);
    throw std::runtime_error(std::format("{} failed: {} ({})",where,name ? name : "CUDA",int(status)));
}

void check(NV_OF_STATUS status, const char* where) {
    if (status != NV_OF_SUCCESS)
        throw std::runtime_error(std::format("{} failed: NVOF status {}",where,int(status)));
}

CUdevice matchingDevice(LUID adapter) {
    check(cuInit(0),"cuInit");
    int count = 0;
    check(cuDeviceGetCount(&count),"cuDeviceGetCount");
    for (int i=0; i<count; ++i) {
        CUdevice dev;
        check(cuDeviceGet(&dev,i),"cuDeviceGet");
        char luid[8]{};
        unsigned node = 0;
        check(cuDeviceGetLuid(luid,&node,dev),"cuDeviceGetLuid");
        if (std::memcmp(&adapter,luid,sizeof(adapter))==0 && (node & 1u)) return dev;
    }
    throw std::runtime_error("No CUDA device matches the D3D12 adapter LUID");
}

template<class T>
T resolve(HMODULE lib, const char* symbol) {
    const auto address = GetProcAddress(lib,symbol);
    if (!address) throw std::runtime_error(std::format("Missing Optical Flow API {}",symbol));
    return std::bit_cast<T>(address);
}

struct Buffer {
    NvOFGPUBufferHandle handle{};
    CUdeviceptr ptr{};
    size_t pitch{};
};

// A near-integer displacement alone is not evidence that the scene moved
// on a pixel grid. Require exact agreement on a 3x3 neighbourhood too.
bool matches(const Image& a, const Image& b, int x, int y, int dx, int dy) {
    const int w = int(a.width), h = int(a.height);
    if (x<1 || y<1 || x>=w-1 || y>=h-1 ||
        x+dx<1 || y+dy<1 || x+dx>=w-1 || y+dy>=h-1) return false;
    for (int row=y-1; row<=y+1; ++row) {
        const auto src = size_t(row)*w+x-1, dst = size_t(row+dy)*w+x+dx-1;
        if (std::memcmp(&a.rgba[4*src],&b.rgba[4*dst],12)!=0) return false;
    }
    return true;
}

} // namespace

struct OpticalFlow::State {
    Gpu& gpu;
    const unsigned w, h;
    Texture field;
    const CUdevice dev;
    CUcontext context{};
    bool pushed = false;
    HMODULE library{};
    NvOFHandle session{};
    NV_OF_CUDA_API_FUNCTION_LIST api{};
    std::array<Buffer,3> buffers{};
    std::vector<NV_OF_FLOW_VECTOR> raw;
    std::vector<DirectX::PackedVector::HALF> half;

    State(Gpu& g, unsigned width, unsigned height) :
        gpu(g), w(width), h(height), field(g.make(w,h,DXGI_FORMAT_R16G16_FLOAT)),
        dev(matchingDevice(g.device()->GetAdapterLuid())), raw(size_t(w)*h), half(2*raw.size()) {}

    void init() {
        check(cuDevicePrimaryCtxRetain(&context,dev),"cuDevicePrimaryCtxRetain");
        check(cuCtxPushCurrent(context),"cuCtxPushCurrent");
        pushed = true;
        library = LoadLibraryExW(L"nvofapi64.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!library) throw std::runtime_error("System32/nvofapi64.dll unavailable");
        auto version = resolve<decltype(&NvOFGetMaxSupportedApiVersion)>(library,"NvOFGetMaxSupportedApiVersion");
        uint32_t driver = 0;
        check(version(&driver),"NvOFGetMaxSupportedApiVersion");
        std::cout << std::format("NVOF driver API 0x{:x}, headers 0x{:x}, CUDA ordinal {}\n",
                                 driver,NV_OF_API_VERSION,dev);
        if (driver < NV_OF_API_VERSION) throw std::runtime_error("Optical Flow API version too old");
        auto create = resolve<decltype(&NvOFAPICreateInstanceCuda)>(library,"NvOFAPICreateInstanceCuda");
        check(create(NV_OF_API_VERSION,&api),"NvOFAPICreateInstanceCuda");
        check(api.nvCreateOpticalFlowCuda(context,&session),"nvCreateOpticalFlowCuda");
        NV_OF_INIT_PARAMS options{};
        options.width = w;
        options.height = h;
        options.outGridSize = NV_OF_OUTPUT_VECTOR_GRID_SIZE_1;
        options.mode = NV_OF_MODE_OPTICALFLOW;
        options.perfLevel = NV_OF_PERF_LEVEL_SLOW;
        check(api.nvOFInit(session,&options),"nvOFInit grid 1");
        for (size_t i=0; i<buffers.size(); ++i) {
            auto& b = buffers[i];
            const bool output = i==2;
            const NV_OF_BUFFER_DESCRIPTOR desc{w,h,
                output ? NV_OF_BUFFER_USAGE_OUTPUT : NV_OF_BUFFER_USAGE_INPUT,
                output ? NV_OF_BUFFER_FORMAT_SHORT2 : NV_OF_BUFFER_FORMAT_ABGR8};
            check(api.nvOFCreateGPUBufferCuda(session,&desc,NV_OF_CUDA_BUFFER_TYPE_CUDEVICEPTR,&b.handle),
                  "nvOFCreateGPUBufferCuda");
            b.ptr = api.nvOFGPUBufferGetCUdeviceptr(b.handle);
            NV_OF_CUDA_BUFFER_STRIDE_INFO layout{};
            check(api.nvOFGPUBufferGetStrideInfo(b.handle,&layout),"nvOFGPUBufferGetStrideInfo");
            b.pitch = layout.strideInfo[0].strideXInBytes;
            if (!b.ptr || b.pitch < size_t(w)*4) throw std::runtime_error("Invalid CUDA buffer layout");
        }
    }

    ~State() {
        if (pushed) cuCtxSynchronize();
        for (auto& b : buffers) if (b.handle) api.nvOFDestroyGPUBufferCuda(b.handle);
        if (session) api.nvOFDestroy(session);
        if (library) FreeLibrary(library);
        if (pushed) {
            CUcontext popped{};
            cuCtxPopCurrent(&popped);
        }
        if (context) cuDevicePrimaryCtxRelease(dev);
    }

    void push(const Image& image, const Buffer& b) {
        const auto row = size_t(w)*4;
        if (image.width!=w || image.height!=h || image.rgba.size()!=row*h)
            throw std::invalid_argument("Optical flow input dimensions");
        CUDA_MEMCPY2D copy{};
        copy.srcMemoryType = CU_MEMORYTYPE_HOST;
        copy.srcHost = image.rgba.data(); // ABGR8 packed, RGBA byte order on x64
        copy.srcPitch = row;
        copy.dstMemoryType = CU_MEMORYTYPE_DEVICE;
        copy.dstDevice = b.ptr;
        copy.dstPitch = b.pitch;
        copy.WidthInBytes = row;
        copy.Height = h;
        check(cuMemcpy2D(&copy),"cuMemcpy2D input");
    }

    void estimate(const Image& current, const Image& previous, bool lockExact) {
        push(current,buffers[0]);
        push(previous,buffers[1]);
        NV_OF_EXECUTE_INPUT_PARAMS in{};
        in.inputFrame = buffers[0].handle;
        in.referenceFrame = buffers[1].handle;
        in.disableTemporalHints = NV_OF_TRUE; // Independent pairs for the comparison.
        NV_OF_EXECUTE_OUTPUT_PARAMS out{};
        out.outputBuffer = buffers[2].handle;
        check(api.nvOFExecute(session,&in,&out),"nvOFExecute");
        check(cuCtxSynchronize(),"cuCtxSynchronize");
        static_assert(sizeof(NV_OF_FLOW_VECTOR)==4);
        CUDA_MEMCPY2D copy{};
        copy.srcMemoryType = CU_MEMORYTYPE_DEVICE;
        copy.srcDevice = buffers[2].ptr;
        copy.srcPitch = buffers[2].pitch;
        copy.dstMemoryType = CU_MEMORYTYPE_HOST;
        copy.dstHost = raw.data();
        copy.WidthInBytes = copy.dstPitch = size_t(w)*sizeof(NV_OF_FLOW_VECTOR);
        copy.Height = h;
        check(cuMemcpy2D(&copy),"cuMemcpy2D flow");
        using DirectX::PackedVector::XMConvertFloatToHalf;
        for (size_t i=0; i<raw.size(); ++i) {
            float dx = raw[i].flowx/32.f, dy = raw[i].flowy/32.f;
            if (lockExact) {
                const float ix = std::round(dx), iy = std::round(dy);
                if (std::abs(dx-ix)<=0.25f && std::abs(dy-iy)<=0.25f &&
                    matches(current,previous,int(i%w),int(i/w),int(ix),int(iy))) {
                    dx = ix;
                    dy = iy;
                }
            }
            const float px = float(i%w)+dx, py = float(i/w)+dy;
            const bool valid = px>=0 && px<float(w) && py>=0 && py<float(h);
            half[2*i]   = XMConvertFloatToHalf(valid ? dx : 0.f);
            half[2*i+1] = XMConvertFloatToHalf(valid ? dy : 0.f);
        }
        gpu.upload(field.Get(),{reinterpret_cast<const uint8_t*>(half.data()),half.size()*sizeof(half[0])});
    }
};

OpticalFlow::OpticalFlow(Gpu& gpu, unsigned w, unsigned h) : state_(std::make_unique<State>(gpu,w,h)) {
    state_->init();
}
OpticalFlow::~OpticalFlow() = default;
void OpticalFlow::estimate(const Image& current, const Image& previous, bool lockExact) {
    state_->estimate(current,previous,lockExact);
}
ID3D12Resource* OpticalFlow::vectors() const { return state_->field.Get(); }

} // namespace lens::test
