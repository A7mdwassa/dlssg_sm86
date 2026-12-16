#include "backend/runtimes/310_9_x/backend_core.h"
#include "common/mod_api.h"

#ifdef _WIN32
#define DLSSG_EXPORT extern "C" __declspec(dllexport)
#else
#define DLSSG_EXPORT extern "C"
#endif

using namespace dlssg::backend;

DLSSG_EXPORT uint32_t DlssgMod_GetInfo(DlssgModBackendInfo* info) {
    if (info == nullptr || info->size != DLSSG_MOD_BACKEND_INFO_SIZE ||
        info->abi != DLSSG_MOD_ABI) {
        return 0xFFFFFFFFu;
    }
    BackendState& s = state();
    info->max_generated_frames = s.max_generated_frames;
    info->id = dlssg::abi::kBackendId;
    info->runtime_sha256 = dlssg::runtime::kDefaultRuntimeSha256.data();
    if (!s.installed && s.runtime_version == "pending") {
        info->runtime_version = "pending";
        info->kernel_pack_found = 0;
        info->kernel_pack_outcome = 0;
        info->kernel_pack_model = nullptr;
        info->kernel_pack_schema = nullptr;
        info->kernel_pack_manifest = nullptr;
        return 0;
    }
    info->runtime_version = s.runtime_version.empty() ? "pending" : s.runtime_version.c_str();
    info->kernel_pack_found = s.kernel_pack_found ? 1u : 0u;
    info->kernel_pack_outcome = s.kernel_pack_outcome;
    info->kernel_pack_model = s.kernel_pack_model.empty() ? nullptr : s.kernel_pack_model.c_str();
    info->kernel_pack_schema = s.kernel_pack_schema.empty() ? nullptr : s.kernel_pack_schema.c_str();
    info->kernel_pack_manifest =
        s.kernel_pack_manifest.empty() ? nullptr : s.kernel_pack_manifest.c_str();
    return 0;
}

DLSSG_EXPORT int32_t DlssgMod_Install(const DlssgModOptions* options) {
    if (options == nullptr || options->size != DLSSG_MOD_OPTIONS_SIZE ||
        options->abi != DLSSG_MOD_ABI || options->module == nullptr ||
        options->tuning.size != DLSSG_MOD_TUNING_SIZE ||
        options->tuning.abi != DLSSG_MOD_ABI) {
        return -1;
    }
    // Hardware detection and hook installation live in the Windows adapter.
    // On a host without the D3D12/NVAPI runtime, install fails closed.
    state().installed = false;
    return -1;
}

DLSSG_EXPORT int32_t DlssgMod_TuringHost(void) {
    const BackendState& s = state();
    return (s.installed && s.turing_host) ? 1 : 0;
}
