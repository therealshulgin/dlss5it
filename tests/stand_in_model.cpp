// Inert stand-in for the private model, complete enough for the real adapter.
// It counts features, records the network that each creation asks for and
// refuses the step named in DLSS5IT_TEST_REFUSE: init, fast or evaluate.
// It holds no weights and records no GPU work.
#include <d3d12.h>
#include <iterator>
#include <nvsdk_ngx_defs.h>
#include <nvsdk_ngx_params.h>

struct NVSDK_NGX_Handle { bool live; }; // Opaque in the SDK.
namespace {
NVSDK_NGX_Handle handles[64]{};
bool refuses(const wchar_t* step) {
    wchar_t refused[16]{};
    GetEnvironmentVariableW(L"DLSS5IT_TEST_REFUSE",refused,DWORD(std::size(refused)));
    return !lstrcmpW(refused,step);
}
}
extern "C" {
__declspec(dllexport) int requests[std::size(handles)]{};
__declspec(dllexport) int requestCount=0, liveFeatures=0;

__declspec(dllexport) NVSDK_NGX_Result NVSDK_CONV NVSDK_NGX_D3D12_Init_Ext(
    unsigned long long,const wchar_t*,ID3D12Device*,NVSDK_NGX_Version,const NVSDK_NGX_Parameter*) {
    return refuses(L"init") ? NVSDK_NGX_Result_FAIL_FeatureNotSupported : NVSDK_NGX_Result_Success;
}
__declspec(dllexport) NVSDK_NGX_Result NVSDK_CONV NVSDK_NGX_D3D12_CreateFeature(
    ID3D12GraphicsCommandList*,NVSDK_NGX_Feature,const NVSDK_NGX_Parameter* params,NVSDK_NGX_Handle** out) {
    int network=0;
    if (requestCount>=int(std::size(handles)) ||
        params->Get("DLSSNR.Hint.Render.Preset",&network)!=NVSDK_NGX_Result_Success)
        return NVSDK_NGX_Result_FAIL_InvalidParameter;
    auto& handle=handles[requestCount];
    requests[requestCount++]=network;
    if (network==2 && refuses(L"fast")) return NVSDK_NGX_Result_FAIL_FeatureNotSupported;
    handle.live=true;
    ++liveFeatures;
    *out=&handle;
    return NVSDK_NGX_Result_Success;
}
__declspec(dllexport) NVSDK_NGX_Result NVSDK_CONV NVSDK_NGX_D3D12_EvaluateFeature(
    ID3D12GraphicsCommandList*,const NVSDK_NGX_Handle* handle,const NVSDK_NGX_Parameter*,void*) {
    if (refuses(L"evaluate")) return NVSDK_NGX_Result_FAIL_FeatureNotSupported;
    return handle && handle->live ? NVSDK_NGX_Result_Success : NVSDK_NGX_Result_FAIL_InvalidParameter;
}
__declspec(dllexport) NVSDK_NGX_Result NVSDK_CONV NVSDK_NGX_D3D12_ReleaseFeature(NVSDK_NGX_Handle* handle) {
    if (!handle || !handle->live) return NVSDK_NGX_Result_FAIL_InvalidParameter;
    handle->live=false;
    --liveFeatures;
    return NVSDK_NGX_Result_Success;
}
__declspec(dllexport) NVSDK_NGX_Result NVSDK_CONV NVSDK_NGX_D3D12_Shutdown1(ID3D12Device*) {
    return NVSDK_NGX_Result_Success;
}
}
