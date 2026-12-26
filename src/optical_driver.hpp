#pragma once
#include "gpu.hpp"
#include <nvOpticalFlowCuda.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <format>
#include <stdexcept>

namespace lens::optical {

inline void check(HRESULT hr, const char* stage, const char* detail = "") {
    if (FAILED(hr)) throw std::runtime_error(std::format("Optical Flow · {} (0x{:08X}) {}",
                                                         stage, unsigned(hr), detail));
}

inline void check(CUresult status, const char* stage) {
    if (status != CUDA_SUCCESS)
        throw std::runtime_error(std::format("Optical Flow · {} (CUDA {})",stage,int(status)));
}

inline void check(NV_OF_STATUS status, const char* stage) {
    if (status != NV_OF_SUCCESS)
        throw std::runtime_error(std::format("Optical Flow · {} (NVOF {})",stage,int(status)));
}

class DriverModule {
    HMODULE library;
public:
    explicit DriverModule(const wchar_t* name) :
        library(LoadLibraryExW(name,nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32)) {
        if (!library)
            throw std::runtime_error("Optical Flow · pilote NVIDIA CUDA ou NVOF indisponible.");
    }
    DriverModule(const DriverModule&) = delete;
    ~DriverModule() { FreeLibrary(library); }
    template<class T> T get(const char* name) const {
        const auto address = GetProcAddress(library,name);
        if (!address) throw std::runtime_error(std::format("Optical Flow · {} indisponible.",name));
        return std::bit_cast<T>(address);
    }
};

// Resolve the CUDA driver directly. No CUDA runtime, import library, kernel
// compiler or SDK installation is required on the machine running the app.
class Driver {
    DriverModule cuda{L"nvcuda.dll"}, nvof{L"nvofapi64.dll"};
    CUdevice device{};
    CUcontext context{};
    const decltype(&cuDevicePrimaryCtxRelease) release =
        cuda.get<decltype(release)>("cuDevicePrimaryCtxRelease_v2");
    const decltype(&cuCtxPushCurrent) push = cuda.get<decltype(push)>("cuCtxPushCurrent_v2");
    const decltype(&cuCtxPopCurrent) pop = cuda.get<decltype(pop)>("cuCtxPopCurrent_v2");
public:
    const decltype(&cuImportExternalMemory) importMemory =
        cuda.get<decltype(importMemory)>("cuImportExternalMemory");
    const decltype(&cuExternalMemoryGetMappedBuffer) map =
        cuda.get<decltype(map)>("cuExternalMemoryGetMappedBuffer");
    const decltype(&cuMemFree) unmap = cuda.get<decltype(unmap)>("cuMemFree_v2");
    const decltype(&cuDestroyExternalMemory) destroyMemory =
        cuda.get<decltype(destroyMemory)>("cuDestroyExternalMemory");
    const decltype(&cuStreamCreate) createStream = cuda.get<decltype(createStream)>("cuStreamCreate");
    const decltype(&cuStreamDestroy) destroyStream = cuda.get<decltype(destroyStream)>("cuStreamDestroy_v2");
    const decltype(&cuStreamSynchronize) wait = cuda.get<decltype(wait)>("cuStreamSynchronize");
    const decltype(&cuMemcpy2DAsync) copy = cuda.get<decltype(copy)>("cuMemcpy2DAsync_v2");
    NV_OF_CUDA_API_FUNCTION_LIST api{};

    explicit Driver(LUID adapter) {
        check(cuda.get<decltype(&cuInit)>("cuInit")(0),"cuInit");
        int count = 0;
        check(cuda.get<decltype(&cuDeviceGetCount)>("cuDeviceGetCount")(&count),"cuDeviceGetCount");
        const auto get = cuda.get<decltype(&cuDeviceGet)>("cuDeviceGet");
        const auto luid = cuda.get<decltype(&cuDeviceGetLuid)>("cuDeviceGetLuid");
        bool found = false;
        for (int i=0; i<count; ++i) {
            check(get(&device,i),"cuDeviceGet");
            char id[sizeof(LUID)]{};
            unsigned node = 0;
            check(luid(id,&node,device),"cuDeviceGetLuid");
            if (std::memcmp(&adapter,id,sizeof(id))==0 && (node & 1u)) {
                found = true;
                break;
            }
        }
        if (!found) throw std::runtime_error("Optical Flow · adaptateur CUDA différent de D3D12.");
        const auto version = nvof.get<decltype(&NvOFGetMaxSupportedApiVersion)>("NvOFGetMaxSupportedApiVersion");
        uint32_t driver = 0;
        check(version(&driver),"NvOFGetMaxSupportedApiVersion");
        if (driver < NV_OF_API_VERSION) throw std::runtime_error("Optical Flow · pilote NVIDIA trop ancien.");
        const auto create = nvof.get<decltype(&NvOFAPICreateInstanceCuda)>("NvOFAPICreateInstanceCuda");
        check(create(NV_OF_API_VERSION,&api),"NvOFAPICreateInstanceCuda");
        const auto retain = cuda.get<decltype(&cuDevicePrimaryCtxRetain)>("cuDevicePrimaryCtxRetain");
        check(retain(&context,device),"cuDevicePrimaryCtxRetain");
    }
    ~Driver() { if (context) release(device); }
    class ScopedContext {
        const Driver& owner;
    public:
        explicit ScopedContext(const Driver& driver) : owner(driver) {
            check(owner.push(owner.context),"cuCtxPushCurrent");
        }
        ScopedContext(const ScopedContext&) = delete;
        ~ScopedContext() {
            CUcontext popped{};
            owner.pop(&popped);
        }
    };
    void create(NvOFHandle* h) {
        check(api.nvCreateOpticalFlowCuda(context,h),"nvCreateOpticalFlowCuda");
    }
};

// Each buffer has an NVOF allocation and a committed D3D12 resource directly
// accessible to CUDA. Neither side allocates or maps a host staging image.
struct Plane {
    Texture buffer;
    CUexternalMemory memory{};
    CUdeviceptr mapped{};
    NvOFGPUBufferHandle native{};
    CUdeviceptr ptr{};
    size_t pitch = 0;

    void make(ID3D12Device* device, Driver& driver, NvOFHandle session,
              unsigned w, unsigned h, bool output) {
        const NV_OF_BUFFER_DESCRIPTOR desc{w,h,
            output ? NV_OF_BUFFER_USAGE_OUTPUT : NV_OF_BUFFER_USAGE_INPUT,
            output ? NV_OF_BUFFER_FORMAT_SHORT2 : NV_OF_BUFFER_FORMAT_ABGR8};
        auto& api = driver.api;
        check(api.nvOFCreateGPUBufferCuda(session,&desc,NV_OF_CUDA_BUFFER_TYPE_CUDEVICEPTR,&native),
              "nvOFCreateGPUBufferCuda");
        ptr = api.nvOFGPUBufferGetCUdeviceptr(native);
        NV_OF_CUDA_BUFFER_STRIDE_INFO layout{};
        check(api.nvOFGPUBufferGetStrideInfo(native,&layout),"nvOFGPUBufferGetStrideInfo");
        pitch = layout.strideInfo[0].strideXInBytes;
        if (!ptr || pitch < size_t(w)*4) throw std::runtime_error("Optical Flow · pas de ligne incorrect.");

        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        heap.CreationNodeMask = heap.VisibleNodeMask = 1;
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width = uint64_t(w)*h*4;
        d.Height = d.SampleDesc.Count = 1;
        d.DepthOrArraySize = d.MipLevels = 1;
        d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (!output) d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        check(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_SHARED,&d,
              D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&buffer)),"D3D12 shared buffer");
        CUDA_EXTERNAL_MEMORY_HANDLE_DESC external{};
        external.type = CU_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_RESOURCE;
        external.size = device->GetResourceAllocationInfo(0,1,&d).SizeInBytes;
        external.flags = CUDA_EXTERNAL_MEMORY_DEDICATED;
        check(device->CreateSharedHandle(buffer.Get(),nullptr,GENERIC_ALL,nullptr,&external.handle.win32.handle),
              "CreateSharedHandle");
        const auto status = driver.importMemory(&memory,&external);
        CloseHandle(external.handle.win32.handle);
        check(status,"cuImportExternalMemory");
        CUDA_EXTERNAL_MEMORY_BUFFER_DESC mapping{};
        mapping.size = d.Width;
        check(driver.map(&mapped,memory,&mapping),"cuExternalMemoryGetMappedBuffer");
    }

    void transfer(Driver& driver, CUstream stream, unsigned w, unsigned h, bool output) const {
        CUDA_MEMCPY2D desc{};
        desc.srcMemoryType = desc.dstMemoryType = CU_MEMORYTYPE_DEVICE;
        desc.srcDevice = output ? ptr : mapped;
        desc.dstDevice = output ? mapped : ptr;
        desc.WidthInBytes = size_t(w)*4;
        desc.Height = h;
        desc.srcPitch = output ? pitch : desc.WidthInBytes;
        desc.dstPitch = output ? desc.WidthInBytes : pitch;
        check(driver.copy(&desc,stream),"cuMemcpy2DAsync");
    }

    void free(Driver& driver) noexcept {
        if (mapped) driver.unmap(mapped);
        if (memory) driver.destroyMemory(memory);
        if (native) driver.api.nvOFDestroyGPUBufferCuda(native);
    }
};

// Lifetime is nested in a Driver::ScopedContext, including on partial init.
struct Session {
    Driver& driver;
    NvOFHandle session{};
    CUstream input{}, output{};
    unsigned w = 0, h = 0, paddedW = 0, paddedH = 0;
    const unsigned cell;
    std::array<Plane,2> frames{};
    Plane field;
    Texture vectors;
    unsigned current = 0;
    bool valid = false;
    explicit Session(Driver& d, unsigned grid) : driver(d), cell(grid) {}

    void init(Gpu& gpu, unsigned width, unsigned height) {
        driver.create(&session);
        check(driver.createStream(&input,CU_STREAM_NON_BLOCKING),"cuStreamCreate input");
        check(driver.createStream(&output,CU_STREAM_NON_BLOCKING),"cuStreamCreate output");
        check(driver.api.nvOFSetIOCudaStreams(session,input,output),"nvOFSetIOCudaStreams");
        const auto cap = [&](NV_OF_CAPS id) {
            uint32_t value = 0, size = 1;
            check(driver.api.nvOFGetCaps(session,id,&value,&size),"nvOFGetCaps");
            return value;
        };
        w = width;
        h = height;
        const auto mask = std::max(cell,2u)-1u;
        paddedW = (std::max(w,cap(NV_OF_CAPS_WIDTH_MIN))+mask) & ~mask;
        paddedH = (std::max(h,cap(NV_OF_CAPS_HEIGHT_MIN))+mask) & ~mask;
        const auto maxWidth = cap(NV_OF_CAPS_WIDTH_MAX), maxHeight = cap(NV_OF_CAPS_HEIGHT_MAX);
        if (paddedW>maxWidth || paddedH>maxHeight)
            throw std::runtime_error(std::format("Optical Flow · maximum {} × {}. Réduire l’échelle.",
                                                maxWidth,maxHeight));
        NV_OF_INIT_PARAMS options{};
        options.width = paddedW;
        options.height = paddedH;
        options.outGridSize = static_cast<NV_OF_OUTPUT_VECTOR_GRID_SIZE>(cell);
        options.mode = NV_OF_MODE_OPTICALFLOW;
        options.perfLevel = cell==1 ? NV_OF_PERF_LEVEL_SLOW : NV_OF_PERF_LEVEL_MEDIUM;
        check(driver.api.nvOFInit(session,&options),cell==1 ? "nvOFInit grid 1" : "nvOFInit grid 4");
        for (auto& plane : frames) plane.make(gpu.device(),driver,session,paddedW,paddedH,false);
        field.make(gpu.device(),driver,session,paddedW/cell,paddedH/cell,true);
        vectors = gpu.make(w,h,DXGI_FORMAT_R16G16_FLOAT,true);
    }

    ~Session() {
        if (input) driver.wait(input);
        if (output) driver.wait(output);
        field.free(driver);
        for (auto& plane : frames) plane.free(driver);
        if (session) driver.api.nvOFDestroy(session);
        if (input) driver.destroyStream(input);
        if (output) driver.destroyStream(output);
    }

    void run(bool reset) {
        // D3D12 has finished packing this frame. Keep the previous input
        // resident in the other NVOF allocation, including after a cut.
        frames[current].transfer(driver,input,paddedW,paddedH,false);
        if (reset) {
            check(driver.wait(input),"cuStreamSynchronize input");
            return;
        }
        NV_OF_EXECUTE_INPUT_PARAMS in{};
        in.inputFrame = frames[current].native;
        in.referenceFrame = frames[1-current].native;
        in.disableTemporalHints = NV_OF_TRUE; // Independent current-to-previous pairs as in J5.
        NV_OF_EXECUTE_OUTPUT_PARAMS out{};
        out.outputBuffer = field.native;
        check(driver.api.nvOFExecute(session,&in,&out),"nvOFExecute");
        field.transfer(driver,output,paddedW/cell,paddedH/cell,true);
        check(driver.wait(output),"cuStreamSynchronize output");
    }
};

} // namespace lens::optical
