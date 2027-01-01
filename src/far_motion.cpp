#include "far_motion.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <stdexcept>

namespace lens {
namespace {
using Microsoft::WRL::ComPtr;

// far_motion.hlsl, compiled ahead of time.
#include "far_motion_prepare.hpp"
#include "far_motion_shrink.hpp"
#include "far_motion_search.hpp"
#include "far_motion_vote.hpp"
#include "far_motion_refine.hpp"
#include "far_motion_spread.hpp"
#include "far_motion_judge.hpp"
#include "far_motion_expand.hpp"

constexpr auto idle = D3D12_RESOURCE_STATE_COMMON;
constexpr auto read = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr auto write = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
constexpr UINT levels = 6, lumas = 2 * levels, maxFields = 16, result = 14, camera = 15;
constexpr UINT inputs = 2 + lumas + maxFields, outputs = lumas + maxFields + 1;
enum Pass { Prepare, Shrink, Search, Vote, Refine, Spread, Judge, Expand, Passes };

// Constants of far_motion.hlsl, in the same order.
struct Arguments {
    UINT size[2], padded[2], grid[2], parents[2];
    UINT level, cell, step, reach, from, to, hint, common;
};
static_assert(sizeof(Arguments) == 16 * sizeof(UINT));

struct Layer {
    Texture texture;
    UINT width = 0, height = 0;
    D3D12_RESOURCE_STATES state = idle;
};

void check(HRESULT hr, const char* stage) {
    if (FAILED(hr)) throw std::runtime_error(std::format("Far motion {} (0x{:08X})", stage, unsigned(hr)));
}
} // namespace

struct FarMotion::Impl {
    Gpu& gpu;
    const UINT stride;
    ComPtr<ID3D12DescriptorHeap> slots;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipelines[Passes];
    Layer luma[lumas]; // Levels of the current capture, then of the previous one.
    Layer fields[maxFields], vectors;
    UINT width = 0, height = 0, top = 0;

    explicit Impl(Gpu& g) : gpu(g),
        stride(g.device()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV)) {
        auto* device = gpu.device();
        const D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, inputs + outputs,
                                              D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
        check(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&slots)), "heap");
        const D3D12_DESCRIPTOR_RANGE ranges[] = {
            {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, inputs, 0, 0, 0},
            {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, outputs, 0, 0, inputs}
        };
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[0].DescriptorTable = {2, ranges};
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[1].Constants = {0, 0, sizeof(Arguments) / sizeof(UINT)};
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        const D3D12_ROOT_SIGNATURE_DESC signature{2, params, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ComPtr<ID3DBlob> bytes, errors;
        check(D3D12SerializeRootSignature(&signature, D3D_ROOT_SIGNATURE_VERSION_1, &bytes, &errors), "root");
        check(device->CreateRootSignature(0, bytes->GetBufferPointer(), bytes->GetBufferSize(),
                                          IID_PPV_ARGS(&root)), "root");
        const D3D12_SHADER_BYTECODE code[Passes] = {
            {far_motion_prepare, sizeof(far_motion_prepare)}, {far_motion_shrink, sizeof(far_motion_shrink)},
            {far_motion_search, sizeof(far_motion_search)}, {far_motion_vote, sizeof(far_motion_vote)},
            {far_motion_refine, sizeof(far_motion_refine)}, {far_motion_spread, sizeof(far_motion_spread)},
            {far_motion_judge, sizeof(far_motion_judge)}, {far_motion_expand, sizeof(far_motion_expand)}
        };
        for (int i = 0; i < Passes; ++i) {
            D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
            desc.pRootSignature = root.Get();
            desc.CS = code[i];
            check(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&pipelines[i])), "pipeline");
        }
    }

    Layer make(UINT w, UINT h, DXGI_FORMAT format) { return {gpu.make(w, h, format, true), w, h}; }
    Layer cells(UINT level, UINT cell) {
        const UINT side = cell << level;
        return make((width + side - 1) / side, (height + side - 1) / side, DXGI_FORMAT_R16G16B16A16_FLOAT);
    }
    UINT padded(UINT v) const { const UINT mask = (1u << top) - 1; return (v + mask) & ~mask; }

    void clear() {
        for (auto& l : luma) l = {};
        for (auto& f : fields) f = {};
        vectors = {};
    }

    void resize(UINT w, UINT h) {
        if (vectors.texture && w == width && h == height) return;
        clear();
        width = w;
        height = h;
        // The coarsest level sets the reach, 16 of its pixels. Keep 160 to 320
        // of them along the longer side, and at least two windows across.
        top = UINT(std::clamp(int(std::lround(std::log2(std::max(w, h) / 224.))), 1, int(levels) - 1));
        while (top > 1 && (std::min(w, h) >> top) < 16) --top;
        for (UINT i = 0; i < lumas; ++i)
            if (const UINT l = i % levels; l <= top) luma[i] = make(padded(w) >> l, padded(h) >> l, DXGI_FORMAT_R16_FLOAT);
        for (UINT i : {0u, camera}) fields[i] = make(1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT);
        fields[result] = cells(0, 8);
        fields[1] = cells(top, 4);
        fields[2] = cells(top, 4);
        fields[3] = cells(top - 1, 8);
        for (UINT i = 4; i < 4 + 2 * top; ++i) fields[i] = cells(top - 1 - (i - 4) / 2, 8);
        auto slot = slots->GetCPUDescriptorHandleForHeapStart();
        slot.ptr += 2 * stride;
        // An unused slot repeats the first layer of its kind. No pass reads it.
        const auto each = [&](auto view) {
            for (auto& l : luma) { view(l.texture ? l.texture.Get() : luma[0].texture.Get()); slot.ptr += stride; }
            for (auto& f : fields) { view(f.texture ? f.texture.Get() : fields[0].texture.Get()); slot.ptr += stride; }
        };
        each([&](ID3D12Resource* t) { gpu.device()->CreateShaderResourceView(t, nullptr, slot); });
        each([&](ID3D12Resource* t) { gpu.device()->CreateUnorderedAccessView(t, nullptr, nullptr, slot); });
        // Last, so that a failed allocation above starts over next time.
        vectors = make(w, h, DXGI_FORMAT_R16G16_FLOAT);
        gpu.device()->CreateUnorderedAccessView(vectors.texture.Get(), nullptr, nullptr, slot);
    }

    ID3D12Resource* record(ID3D12GraphicsCommandList* cmd, ID3D12Resource* previous, ID3D12Resource* current,
                           UINT w, UINT h) {
        resize(w, h);
        auto slot = slots->GetCPUDescriptorHandleForHeapStart();
        for (auto* capture : {current, previous}) {
            gpu.device()->CreateShaderResourceView(capture, nullptr, slot);
            slot.ptr += stride;
            transition(cmd, capture, idle, read);
        }
        ID3D12DescriptorHeap* heaps[] = {slots.Get()};
        cmd->SetDescriptorHeaps(1, heaps);
        cmd->SetComputeRootSignature(root.Get());
        cmd->SetComputeRootDescriptorTable(0, slots->GetGPUDescriptorHandleForHeapStart());
        const auto set = [&](Layer& l, D3D12_RESOURCE_STATES state) {
            transition(cmd, l.texture.Get(), l.state, state);
            l.state = state;
        };
        Arguments args{{w, h}, {padded(w), padded(h)}};
        const auto run = [&](Pass pass, UINT x, UINT y) {
            cmd->SetPipelineState(pipelines[pass].Get());
            cmd->SetComputeRoot32BitConstants(1, sizeof(args) / sizeof(UINT), &args, 0);
            cmd->Dispatch(x, y, 1);
        };
        // One pass from field to field. The search takes a group per cell.
        const auto pass = [&](Pass kind, UINT from, UINT to) {
            args.from = from;
            args.to = to;
            std::copy_n(&fields[from].width, 2, args.parents);
            std::copy_n(&fields[to].width, 2, args.grid);
            const UINT size = kind == Search ? 1 : 8;
            set(fields[to], write);
            const bool whole = kind == Vote; // One group reads every cell.
            run(kind, whole ? 1 : (args.grid[0] + size - 1) / size,
                      whole ? 1 : (args.grid[1] + size - 1) / size);
            set(fields[to], read);
        };

        for (auto& l : luma) if (l.texture) set(l, write);
        run(Prepare, (args.padded[0] + 7) / 8, (args.padded[1] + 7) / 8);
        for (;; ++args.level) {
            set(luma[args.level], read);
            set(luma[levels + args.level], read);
            if (args.level == top) break;
            std::copy_n(&luma[args.level + 1].width, 2, args.grid);
            run(Shrink, (args.grid[0] + 7) / 8, (args.grid[1] + 7) / 8);
        }
        // The first search elects the common motion and the brightness of a
        // fade. The second one uses them, also to settle repeated patterns,
        // and measures the brightness better.
        args.cell = 4;
        pass(Search, 1, 1);
        pass(Vote, 1, 0);
        args.common = 1;
        pass(Search, 0, 1);
        pass(Vote, 1, 0);
        UINT last = 1;
        for (args.reach = 16; args.reach; args.reach /= 2, last = 3 - last) pass(Spread, last, 3 - last);
        // Search one level finer around the common motion, for objects too
        // small to show in the coarse windows.
        --args.level;
        args.cell = 8;
        args.common = 2;
        pass(Search, 0, 3);
        args.hint = 3;
        args.step = 8; // Four pixels of the level above.
        args.reach = 1;
        for (UINT next = 4;; next += 2, --args.level) {
            pass(Refine, last, next);
            pass(Spread, next, next + 1);
            last = next + 1;
            args.hint = 0;
            args.step = 16;
            if (!args.level) break;
        }
        args.reach = std::max(1u, (1u << top) / 8);
        pass(Vote, last, camera);
        pass(Judge, last, result);
        args.from = result;
        set(vectors, write);
        run(Expand, (w + 7) / 8, (h + 7) / 8);
        set(vectors, idle);
        for (auto& l : luma) if (l.texture) set(l, idle);
        for (auto& f : fields) if (f.texture) set(f, idle);
        for (auto* capture : {current, previous}) transition(cmd, capture, read, idle);
        return vectors.texture.Get();
    }
};

FarMotion::FarMotion(Gpu& gpu) : impl_(std::make_unique<Impl>(gpu)) {}
FarMotion::~FarMotion() = default;

ID3D12Resource* FarMotion::record(ID3D12GraphicsCommandList* cmd, ID3D12Resource* previous, ID3D12Resource* current,
                                  unsigned width, unsigned height) {
    if (!cmd || !previous || !current || previous == current || !width || !height)
        throw std::invalid_argument("Far motion needs two captures and a size");
    return impl_->record(cmd, previous, current, width, height);
}

void FarMotion::clear() { impl_->clear(); }

} // namespace lens
