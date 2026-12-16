#include "common/mod_api.h"
#include "common/bridge.h"
#include "backend/runtimes/310_9_x/backend_core.h"

#include <array>
#include <cstdint>
#include <cstring>

namespace {

std::array<uint32_t, 6> g_sr_tiers{};
uint32_t g_crash_record_enabled = 0;
uint32_t g_marker_enabled = 0;
void* g_bridge_observer = nullptr;

bool headerOk(const void* ptr, uint32_t expected_size, uint32_t expected_abi = 1) noexcept {
    if (ptr == nullptr) return false;
    const auto* words = static_cast<const uint32_t*>(ptr);
    return words[0] == expected_size && words[1] == expected_abi;
}

} // namespace

extern "C" {

DLSSG_BACKEND_API int32_t DlssgMod_ConfigureCapture(const void* options) {
    return headerOk(options, 88, 1) ? 0 : -1;
}

DLSSG_BACKEND_API int32_t DlssgMod_ConfigureCaptureSr(const void* options) {
    return headerOk(options, 96, 1) ? 0 : -1;
}

DLSSG_BACKEND_API int32_t DlssgMod_ConfigureCrashRecord(const void* options) {
    if (!headerOk(options, 12, 1)) return -2;
    g_crash_record_enabled = static_cast<const uint32_t*>(options)[2];
    return 0;
}

DLSSG_BACKEND_API int32_t DlssgMod_ConfigureDebugOverlay(const void* options) {
    if (!headerOk(options, 36, 1)) return -1;
    g_marker_enabled = static_cast<const uint32_t*>(options)[3];
    return 0;
}

DLSSG_BACKEND_API int32_t DlssgMod_ConfigureDetailRestore(const void* options) {
    return headerOk(options, 36, 1) ? 0 : -2;
}

DLSSG_BACKEND_API int32_t DlssgMod_ConfigureImageApprox(const void* options) {
    if (options == nullptr) return -2;
    const auto* words = static_cast<const uint32_t*>(options);
    const bool size_ok = words[0] == 20 || words[0] == 24;
    return (size_ok && words[1] == 1) ? 0 : -2;
}

DLSSG_BACKEND_API int32_t DlssgMod_ConfigureProbe(const void* options) {
    return headerOk(options, 16, 1) ? 0 : -1;
}

DLSSG_BACKEND_API int32_t DlssgMod_ConfigureRr(const void* options) {
    return headerOk(options, 48, 2) ? 0 : -1;
}

DLSSG_BACKEND_API int32_t DlssgMod_ConfigureSr(const void* options) {
    return headerOk(options, 56, 2) ? 0 : -1;
}

DLSSG_BACKEND_API int32_t DlssgMod_ConfigureSrTiers(const void* options) {
    if (!headerOk(options, 32, 1)) return -1;
    const auto* words = static_cast<const uint32_t*>(options);
    for (int i = 0; i < 6; ++i) {
        if (words[2 + i] > 7) return -3;
    }
    for (int i = 0; i < 6; ++i) g_sr_tiers[static_cast<std::size_t>(i)] = words[2 + i];
    return 0;
}

DLSSG_BACKEND_API int32_t DlssgMod_ConfigureXefg(const void* options) {
    if (options == nullptr) return -2;
    const auto* words = static_cast<const uint32_t*>(options);
    const bool size_ok = words[0] == 28 || words[0] == 32;
    return (size_ok && words[1] == 1) ? 0 : -2;
}

DLSSG_BACKEND_API int32_t DlssgMod_InstallCaptureSr(const void* options) {
    if (!headerOk(options, 64, 1)) return -1;
    const auto* bytes = static_cast<const uint8_t*>(options);
    return headerOk(bytes + 16, 44, 1) ? 0 : -1;
}

DLSSG_BACKEND_API int32_t DlssgMod_InstallDebugOverlay(const void* options) {
    if (!headerOk(options, 96, 1)) return -1;
    const auto* bytes = static_cast<const uint8_t*>(options);
    return headerOk(bytes + 16, 44, 1) ? 0 : -1;
}

DLSSG_BACKEND_API int32_t DlssgMod_InstallFrameTiming(const void* options) {
    if (!headerOk(options, 80, 1)) return -1;
    const auto* bytes = static_cast<const uint8_t*>(options);
    if (bytes[8] == 0) return -1;
    return headerOk(bytes + 24, 44, 1) ? 0 : -1;
}

DLSSG_BACKEND_API int32_t DlssgMod_InstallRr(const void* options) {
    return headerOk(options, 80, 1) ? 0 : -1;
}

DLSSG_BACKEND_API int32_t DlssgMod_InstallSr(const void* options) {
    return headerOk(options, 80, 1) ? 0 : -1;
}

DLSSG_BACKEND_API int32_t SM86Bridge_GetStats(void* out) {
    if (out == nullptr) return -1;
    auto* stats = static_cast<dlssg::bridge::SM86BridgeStats*>(out);
    if (stats->size != dlssg::bridge::kStatsSize) return -1;
    const auto& st = dlssg::backend::state();
    std::memset(stats, 0, sizeof(*stats));
    stats->size = dlssg::bridge::kStatsSize;
    stats->active = st.installed ? 1u : 0u;
    stats->actualSM = st.last_decision.actual_sm;
    stats->targetSM = st.last_decision.target_sm;
    stats->realCopiesSkipped = 0; // retired flag, always zero
    return 0;
}

DLSSG_BACKEND_API int32_t SM86Bridge_SetObserver(void* observer) {
    g_bridge_observer = observer;
    return 0;
}

DLSSG_BACKEND_API int32_t SM86Bridge_ProbeRequirements(void* handle, uint32_t* bridge_flags,
                                                        uint32_t* status_out) {
    if (handle == nullptr) return static_cast<int32_t>(0xbad00005u);
    if (bridge_flags != nullptr) *bridge_flags = 0;
    if (status_out != nullptr) *status_out = 0;
    if (!dlssg::backend::state().installed) return static_cast<int32_t>(0xbad00002u);
    return 1; // NVAPI_OK-style success code expected by the probe
}

} // extern "C"
