// Deliberately omit CreateFeature. All entry points must be resolved before
// calling Init_Ext, so none of these functions should run.
extern "C" {
__declspec(dllexport) unsigned NVSDK_NGX_D3D12_Init_Ext() { return 0xBAD00001u; }
__declspec(dllexport) unsigned NVSDK_NGX_D3D12_EvaluateFeature() { return 0xBAD00001u; }
__declspec(dllexport) unsigned NVSDK_NGX_D3D12_ReleaseFeature() { return 0xBAD00001u; }
__declspec(dllexport) unsigned NVSDK_NGX_D3D12_Shutdown1() { return 0xBAD00001u; }
}
