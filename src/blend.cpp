#include "blend.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <stdexcept>
#include <utility>

namespace lens {
namespace {
using Microsoft::WRL::ComPtr;

struct Arguments {
    UINT width, height;
    float weight;
    UINT originalColumns, opaque, halfTarget, badge, protect;
    struct Rect { UINT x0, y0, x1, y1; } regions[maxHudRegions];
    Comparison comparison;
};
constexpr UINT baseCount = offsetof(Arguments, comparison) / sizeof(UINT);
constexpr UINT argumentCount = sizeof(Arguments) / sizeof(UINT);
static_assert(maxHudRegions == 4 && baseCount == 24 && sizeof(Arguments) == 29 * sizeof(UINT));

// Snap edges to presentation pixels, preserving a one-pixel region if the
// user subsequently shrinks the window. Empty slots are zero-sized.
Arguments::Rect pixels(HudRegion r, UINT w, UINT h) {
    if (!r.valid()) throw std::invalid_argument("Invalid HUD coordinates");
    const auto edge = [](float t, UINT size) { return UINT(std::lround(t * float(size))); };
    const UINT left = std::min(edge(r.x0, w), w - 1);
    const UINT top = std::min(edge(r.y0, h), h - 1);
    return {left, top, std::max(edge(r.x1, w), left + 1), std::max(edge(r.y1, h), top + 1)};
}

// blend.hlsl, compiled ahead of time. No frame waits for HLSL when a scale,
// a comparison or the automatic HUD protection changes.
#include "blend_basic.hpp"
#include "blend_compare.hpp"
#include "blend_hud.hpp"
#include "blend_detail.hpp"
#include "blend_detail_compare.hpp"
#include "blend_detail_hud.hpp"
#include "blend_restore.hpp"

void check(HRESULT hr, const char* stage, ID3DBlob* errors = nullptr) {
    if (FAILED(hr)) {
        const char* detail = errors ? static_cast<const char*>(errors->GetBufferPointer()) : "";
        throw std::runtime_error(std::format("Blend {} failed (0x{:08X}) {}",
                                             stage, static_cast<unsigned>(hr), detail));
    }
}

void validate(ID3D12Resource* texture, bool output) {
    if (!texture) throw std::invalid_argument("Null blend texture");
    const auto desc = texture->GetDesc();
    if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || desc.DepthOrArraySize != 1
        || desc.MipLevels != 1 || desc.SampleDesc.Count != 1)
        throw std::invalid_argument("Blend expects a single 2D image");
    if (desc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT && desc.Format != DXGI_FORMAT_R8G8B8A8_UNORM
        && (output || desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM))
        throw std::invalid_argument("Unsupported blend format");
    if (output && !(desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS))
        throw std::invalid_argument("Blend output requires a UAV");
    if (!output && (desc.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE))
        throw std::invalid_argument("Blend input requires an SRV");
}
ComPtr<ID3D12DescriptorHeap> makeViews(ID3D12Device* device,UINT count) {
    D3D12_DESCRIPTOR_HEAP_DESC heap{};
    heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heap.NumDescriptors = count;
    heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    ComPtr<ID3D12DescriptorHeap> views;
    check(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&views)), "view heap");
    return views;
}

enum class Pass { Basic, Compare, Detect, Restore };
D3D12_SHADER_BYTECODE bytecode(Pass pass, bool detail) {
    const auto bytes = [](const auto& code) { return D3D12_SHADER_BYTECODE{code, sizeof(code)}; };
    switch (pass) {
    case Pass::Compare: return detail ? bytes(blend_detail_compare) : bytes(blend_compare);
    case Pass::Detect: return detail ? bytes(blend_detail_hud) : bytes(blend_hud);
    case Pass::Restore: return bytes(blend_restore);
    default: return detail ? bytes(blend_detail) : bytes(blend_basic);
    }
}
struct Pipeline {
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> state;

    static Pipeline create(ID3D12Device* device, Pass pass, bool detail = false) {
        Pipeline result;
        const bool compare=pass==Pass::Compare, detect=pass==Pass::Detect, restore=pass==Pass::Restore;
        const UINT sources = (compare ? 3u : 2u) + UINT(detail);
        const D3D12_DESCRIPTOR_RANGE ranges[] = {
            {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, sources, 0, 0, 0},
            {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, detect ? 2u : 1u, 0, 0, sources},
        };
        D3D12_ROOT_PARAMETER parameters[2]{};
        parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        parameters[0].DescriptorTable = {2, ranges};
        parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        parameters[1].Constants = {0, 0, compare ? argumentCount : baseCount + UINT(detect)};
        D3D12_ROOT_SIGNATURE_DESC signature{};
        signature.NumParameters = restore ? 1u : 2u;
        signature.pParameters = parameters;
        ComPtr<ID3DBlob> bytes, errors;
        const auto hr = D3D12SerializeRootSignature(&signature, D3D_ROOT_SIGNATURE_VERSION_1, &bytes, &errors);
        check(hr, "serialize root", errors.Get());
        check(device->CreateRootSignature(0, bytes->GetBufferPointer(), bytes->GetBufferSize(),
                                          IID_PPV_ARGS(&result.root)), "create root");
        D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = result.root.Get();
        desc.CS = bytecode(pass, detail);
        check(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&result.state)), "create pipeline");
        return result;
    }
};
} // namespace

struct Blend::Impl {
    static constexpr UINT showOffset = 3, reduceOffset = 8;
    Gpu& gpu;
    ComPtr<ID3D12DescriptorHeap> views;
    Texture hudState;
    Pipeline pipeline, comparisonPipeline, hudPipeline;
    HudRestore restore;
    // Variants of the three pipelines above for a result below full size.
    Pipeline detailPipeline, detailComparison, detailHud;
    Texture reduced;

    explicit Impl(Gpu& context) : gpu(context) {
        views = makeViews(gpu.device(), reduceOffset + 3);
        pipeline = Pipeline::create(gpu.device(), Pass::Basic);
        // Adaptive scale can drop below 100 % at any time. Do not wait then.
        detailPipeline = Pipeline::create(gpu.device(), Pass::Basic, true);
    }

    void dispatch(ID3D12Resource* a, ID3D12Resource* b, ID3D12Resource* dst,
                  float weight, float split, UINT opaque, UINT badge,
                  ID3D12GraphicsCommandList* batch = nullptr,
                  std::span<const HudRegion> protectedRegions = {}, Comparison comparison = {},
                  ID3D12Resource* reference = nullptr, UINT hudMode = 0, bool detail = false) {
        if (dst == a || dst == b || dst == reference)
            throw std::invalid_argument("Blend requires a separate output");
        if (!std::isfinite(weight) || !std::isfinite(split) || split < 0 || split > 1)
            throw std::invalid_argument("Invalid blend controls");
        if (!opaque && (weight < 0.f || weight > 1.f))
            throw std::invalid_argument("Feedback must be in [0,1]");
        if (comparison.view > CompareView::Difference ||
            !(comparison.zoom >= 1.f && comparison.zoom <= 16.f) ||
            !(comparison.amplify >= 1.f && comparison.amplify <= 16.f) ||
            !std::isfinite(comparison.centerX) || !std::isfinite(comparison.centerY))
            throw std::invalid_argument("Invalid live comparison controls");
        validate(a, false);
        validate(b, false);
        const bool extra = reference && reference != a && reference != b;
        if (extra) validate(reference, false);
        validate(dst, true);
        const auto size = dst->GetDesc();
        const auto width = static_cast<UINT>(size.Width);
        const auto cut = static_cast<UINT>(std::lround(split * static_cast<float>(width)));
        if (protectedRegions.size() > maxHudRegions)
            throw std::invalid_argument("Too many HUD regions");
        Arguments args{width, size.Height, weight, cut, opaque,
                       UINT(size.Format == DXGI_FORMAT_R16G16B16A16_FLOAT), badge,
                       UINT(!protectedRegions.empty()), {}, comparison};
        for (size_t i = 0; i < protectedRegions.size(); ++i)
            args.regions[i] = pixels(protectedRegions[i], width, size.Height);

        // Preserve the usual shader and upload size for feedback, normal
        // presentation and the unzoomed wipe. No extra texture or dispatch.
        const bool compare = comparison.view != CompareView::Wipe || comparison.zoom != 1.f ||
                             (reference && reference != a);
        if (compare) {
            const float edge = .5f / comparison.zoom;
            args.comparison.centerX = std::clamp(comparison.centerX, edge, 1.f - edge);
            args.comparison.centerY = std::clamp(comparison.centerY, edge, 1.f - edge);
        }
        // Nothing to add at full size, without a model image or at zero gain.
        const auto capture = a->GetDesc(), model = b->GetDesc();
        const bool resized = capture.Width != model.Width || capture.Height != model.Height;
        const bool enlarge = detail && resized && (compare || weight != 0.f);
        if (enlarge) {
            const auto now = reduced ? reduced->GetDesc() : D3D12_RESOURCE_DESC{};
            if (now.Width != model.Width || now.Height != model.Height)
                reduced = gpu.make(UINT(model.Width), model.Height, DXGI_FORMAT_R16G16B16A16_FLOAT, true);
        } else if (opaque && (!detail || (a != b && !resized))) {
            reduced.Reset();
        }
        // Learn at capture resolution, before any split, gain or badge. A
        // changed viewport cannot share screen coordinates with the old mask.
        const bool detect = hudMode && !compare && a->GetDesc().Width == width &&
                            a->GetDesc().Height == size.Height;
        if (detect) {
            if (!hudState || hudState->GetDesc().Width != width || hudState->GetDesc().Height != size.Height) {
                hudState = gpu.make(width, size.Height, DXGI_FORMAT_R32_UINT, true);
                hudMode = UINT(AutoHud::Reset);
            }
        } else if (opaque) {
            hudState.Reset();
        }
        auto& selected = compare ? enlarge ? detailComparison : comparisonPipeline
                       : detect ? enlarge ? detailHud : hudPipeline
                                : enlarge ? detailPipeline : pipeline;
        if (!selected.state)
            selected = Pipeline::create(gpu.device(), compare ? Pass::Compare : detect ? Pass::Detect : Pass::Basic, enlarge);

        auto* cmd = batch ? batch : gpu.begin();
        if (enlarge) dispatch(a, a, reduced.Get(), 0.f, 0.f, 0u, 0u, cmd);

        auto* device = gpu.device();
        const UINT stride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        // The GPU reads descriptors at execution time. An opaque presentation
        // must not overwrite the input mix recorded earlier on the same list,
        // nor the reduction that it depends on.
        const UINT offset = (opaque ? showOffset : dst == reduced.Get() ? reduceOffset : 0) * stride;
        auto slot = views->GetCPUDescriptorHandleForHeapStart();
        auto table = views->GetGPUDescriptorHandleForHeapStart();
        slot.ptr += offset;
        table.ptr += offset;
        for (auto* tex : {a, b}) {
            device->CreateShaderResourceView(tex, nullptr, slot);
            slot.ptr += stride;
        }
        if (compare) {
            device->CreateShaderResourceView(reference ? reference : a, nullptr, slot);
            slot.ptr += stride;
        }
        if (enlarge) {
            device->CreateShaderResourceView(reduced.Get(), nullptr, slot);
            slot.ptr += stride;
        }
        device->CreateUnorderedAccessView(dst, nullptr, nullptr, slot);
        if (detect) {
            slot.ptr += stride;
            device->CreateUnorderedAccessView(hudState.Get(), nullptr, nullptr, slot);
        }

        constexpr auto idle = D3D12_RESOURCE_STATE_COMMON;
        constexpr auto read = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        constexpr auto write = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        transition(cmd, a, idle, read);
        if (a != b) transition(cmd, b, idle, read);
        if (extra) transition(cmd, reference, idle, read);
        if (enlarge) transition(cmd, reduced.Get(), idle, read);
        transition(cmd, dst, idle, write);
        if (detect) transition(cmd, hudState.Get(), idle, write);
        ID3D12DescriptorHeap* heaps[] = {views.Get()};
        cmd->SetDescriptorHeaps(1, heaps);
        cmd->SetComputeRootSignature(selected.root.Get());
        cmd->SetComputeRootDescriptorTable(0, table);
        cmd->SetComputeRoot32BitConstants(1, compare ? argumentCount : baseCount, &args, 0);
        if (detect) cmd->SetComputeRoot32BitConstant(1, hudMode, baseCount);
        cmd->SetPipelineState(selected.state.Get());
        cmd->Dispatch((width + 7) / 8, (size.Height + 7) / 8, 1);
        if (detect) transition(cmd, hudState.Get(), write, idle);
        transition(cmd, dst, write, idle);
        if (enlarge) transition(cmd, reduced.Get(), read, idle);
        if (extra) transition(cmd, reference, read, idle);
        if (a != b) transition(cmd, b, read, idle);
        transition(cmd, a, read, idle);
        if (!batch) gpu.finish();
    }
};

Blend::Blend(Gpu& gpu) : impl_(std::make_unique<Impl>(gpu)) {}
Blend::~Blend() = default;

void Blend::clearAutoHud() noexcept {
    impl_->hudState.Reset();
    impl_->reduced.Reset();
}
ID3D12Resource* Blend::autoHudState() const noexcept { return impl_->hudState.Get(); }

void Blend::recordAutoHud(ID3D12GraphicsCommandList* list, ID3D12Resource* real,
                          ID3D12Resource* generated) {
    impl_->restore.record(impl_->gpu, list, real, generated, autoHudState());
}

void HudRestore::record(Gpu& gpu, ID3D12GraphicsCommandList* list, ID3D12Resource* real,
                        ID3D12Resource* generated, ID3D12Resource* mask) {
    if (!mask) return;
    if (!list || !real || !generated || real==generated)
        throw std::invalid_argument("Invalid automatic HUD copy");
    validate(real,false);
    validate(generated,true);
    const auto src=real->GetDesc(), dst=generated->GetDesc(), bits=mask->GetDesc();
    if (src.Format!=dst.Format || src.Width!=dst.Width || src.Height!=dst.Height ||
        bits.Format!=DXGI_FORMAT_R32_UINT || bits.Width!=src.Width || bits.Height!=src.Height ||
        bits.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D || bits.DepthOrArraySize!=1 ||
        bits.MipLevels!=1 || bits.SampleDesc.Count!=1 || (bits.Flags&D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE))
        throw std::invalid_argument("Mismatched automatic HUD textures");
    auto* device=gpu.device();
    if (!state_) {
        views_=makeViews(device,3);
        auto program=Pipeline::create(device,Pass::Restore);
        root_=std::move(program.root);
        state_=std::move(program.state);
    }
    const auto stride=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    auto slot=views_->GetCPUDescriptorHandleForHeapStart();
    constexpr auto idle=D3D12_RESOURCE_STATE_COMMON;
    constexpr auto read=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    constexpr auto write=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    for (auto* tex:{real,mask}) {
        device->CreateShaderResourceView(tex,nullptr,slot);
        slot.ptr+=stride;
        transition(list,tex,idle,read);
    }
    device->CreateUnorderedAccessView(generated,nullptr,nullptr,slot);
    transition(list,generated,idle,write);
    ID3D12DescriptorHeap* heaps[]{views_.Get()};
    list->SetDescriptorHeaps(1,heaps);
    list->SetComputeRootSignature(root_.Get());
    list->SetComputeRootDescriptorTable(0,views_->GetGPUDescriptorHandleForHeapStart());
    list->SetPipelineState(state_.Get());
    list->Dispatch((UINT(src.Width)+7)/8,(src.Height+7)/8,1);
    transition(list,generated,write,idle);
    for (auto* tex:{real,mask}) transition(list,tex,read,idle);
}

void Blend::restoreHud(ID3D12GraphicsCommandList* list, ID3D12Resource* real,
                       ID3D12Resource* generated, std::span<const HudRegion> regions) {
    if (regions.empty()) return;
    if (regions.size()>maxHudRegions || !list || !real || !generated || real==generated)
        throw std::invalid_argument("Invalid HUD copy");
    const auto src=real->GetDesc(),dst=generated->GetDesc();
    if (src.Width!=dst.Width || src.Height!=dst.Height || src.Format!=dst.Format)
        throw std::invalid_argument("Mismatched HUD textures");

    D3D12_BOX boxes[maxHudRegions]{};
    for (size_t i=0;i<regions.size();++i) {
        const auto r=pixels(regions[i],UINT(src.Width),src.Height);
        boxes[i]={r.x0,r.y0,0,r.x1,r.y1,1};
    }
    const D3D12_TEXTURE_COPY_LOCATION from{real,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,{}};
    const D3D12_TEXTURE_COPY_LOCATION to{generated,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,{}};
    constexpr auto common=D3D12_RESOURCE_STATE_COMMON;
    transition(list,real,common,D3D12_RESOURCE_STATE_COPY_SOURCE);
    transition(list,generated,common,D3D12_RESOURCE_STATE_COPY_DEST);
    for (size_t i=0;i<regions.size();++i)
        list->CopyTextureRegion(&to,boxes[i].left,boxes[i].top,0,&from,&boxes[i]);
    transition(list,generated,D3D12_RESOURCE_STATE_COPY_DEST,common);
    transition(list,real,D3D12_RESOURCE_STATE_COPY_SOURCE,common);
}

void Blend::mix(ID3D12Resource* a, ID3D12Resource* b, ID3D12Resource* dst, float weight) {
    impl_->dispatch(a, b, dst, weight, 0.f, 0u, 0u);
}

void Blend::recordMix(ID3D12GraphicsCommandList* batch, ID3D12Resource* a, ID3D12Resource* b,
                      ID3D12Resource* dst, float weight) {
    if (!batch) throw std::invalid_argument("Invalid mix batch");
    impl_->dispatch(a, b, dst, weight, 0.f, 0u, 0u, batch);
}

void Blend::show(ID3D12Resource* original, ID3D12Resource* result, ID3D12Resource* dst,
                 float gain, float split, unsigned badge,
                 std::span<const HudRegion> protectedRegions, Comparison comparison,
                 ID3D12Resource* reference, bool detail) {
    if (badge > 100) throw std::invalid_argument("Pass badge must be in [0,100]");
    impl_->dispatch(original, result, dst, gain, split, 1u, badge,
                    nullptr, protectedRegions, comparison, reference, 0, detail);
}

void Blend::recordShow(ID3D12GraphicsCommandList* batch, ID3D12Resource* original, ID3D12Resource* result,
                       ID3D12Resource* dst, float gain, float split, unsigned badge,
                       std::span<const HudRegion> protectedRegions, Comparison comparison,
                       ID3D12Resource* reference, AutoHud autoHud, bool detail) {
    if (!batch || badge>100 || autoHud>AutoHud::Hold)
        throw std::invalid_argument("Invalid presentation batch");
    impl_->dispatch(original,result,dst,gain,split,1u,badge,batch,protectedRegions,comparison,reference,
                    UINT(autoHud),detail);
}

} // namespace lens
