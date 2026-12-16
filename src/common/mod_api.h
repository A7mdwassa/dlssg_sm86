#pragma once

#include <cstdint>
#include <cstddef>

// Loader / backend ABI recovered from version.dll (DlssgMod_GetInfo caller,
// sub_180018AF0 and sub_180037800) and sm86_backend.dll (DlssgMod_GetInfo at
// RVA 0x5d480, DlssgMod_Install at RVA 0x5d5a0).
//
// Both structs are append-only and validated by exact size and ABI at handshake.
// Layouts below match the x64 MSVC builds shipped in v0.4.3-bugfix2.

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32) && defined(DLSSG_BACKEND_EXPORTS)
#define DLSSG_BACKEND_API __declspec(dllexport)
#else
#define DLSSG_BACKEND_API
#endif

enum {
    DLSSG_MOD_ABI = 1,
    DLSSG_MOD_BACKEND_INFO_SIZE = 72,
    DLSSG_MOD_OPTIONS_SIZE = 80,
    DLSSG_MOD_TUNING_SIZE = 44
};

typedef struct DlssgModTuningOptions {
    uint32_t size;                 // 44
    uint32_t abi;                  // 1
    uint32_t max_generated_frames; // default 3, allowed 0..5
    uint32_t log_level;            // default 2, 0..3
    uint32_t log_to_file;          // default 1
    uint32_t reserved0;            // default 0, skipped on wire
    uint32_t evaluate_every;       // default 120
    uint32_t marker_enabled;       // MarkGeneratedFrames / legacy DebugHud union
    uint32_t marker_x;             // default 8
    uint32_t marker_y;             // default 8
    uint32_t marker_scale;         // default 3 (binary default; docs prose says 2)
} DlssgModTuningOptions;

typedef struct DlssgModOptions {
    uint32_t size;                 // 80
    uint32_t abi;                  // 1
    void* module;                  // loaded original runtime HMODULE (hashed by backend)
    uint32_t route_flags;          // SM86_BRIDGE_* / loader policy flags
    uint32_t reserved0;
    const wchar_t* log_path;       // absolute log file path, may be null
    DlssgModTuningOptions tuning;  // 44 bytes
    uint32_t reserved1;            // tail padding to 80 bytes
} DlssgModOptions;

typedef struct DlssgModBackendInfo {
    uint32_t size;                 // 72
    uint32_t abi;                  // 1
    uint32_t max_generated_frames; // backend ceiling (5 in 310.9.16 build)
    uint32_t reserved0;
    const char* id;                // "dlssg-310.9.16-d3d12-sm86"
    const char* runtime_sha256;    // 64 lowercase hex characters
    const char* runtime_version;   // "pending" before install, then version
    uint32_t kernel_pack_found;    // bool in first byte, zero-extended dword
    uint32_t kernel_pack_outcome;  // enum encoded as dword
    const char* kernel_pack_model;
    const char* kernel_pack_schema;
    const char* kernel_pack_manifest;
} DlssgModBackendInfo;

typedef uint32_t (*DlssgModGetInfoFn)(DlssgModBackendInfo* info);
typedef int32_t (*DlssgModInstallFn)(const DlssgModOptions* options);
typedef int32_t (*DlssgModTuringHostFn)(void);
typedef int32_t (*DlssgModConfigureSrTiersFn)(const void* options);
typedef int32_t (*DlssgModConfigureSrFn)(const void* options);
typedef int32_t (*DlssgModInstallSrFn)(const void* options);
typedef int32_t (*DlssgModConfigureRrFn)(const void* options);
typedef int32_t (*DlssgModInstallRrFn)(const void* options);
typedef int32_t (*DlssgModConfigureXefgFn)(const void* options);
typedef int32_t (*DlssgModConfigureImageApproxFn)(const void* options);
typedef int32_t (*DlssgModConfigureDetailRestoreFn)(const void* options);

DLSSG_BACKEND_API uint32_t DlssgMod_GetInfo(DlssgModBackendInfo* info);
DLSSG_BACKEND_API int32_t DlssgMod_Install(const DlssgModOptions* options);
DLSSG_BACKEND_API int32_t DlssgMod_TuringHost(void);
DLSSG_BACKEND_API int32_t DlssgMod_ConfigureCapture(const void* options);
DLSSG_BACKEND_API int32_t DlssgMod_ConfigureCaptureSr(const void* options);
DLSSG_BACKEND_API int32_t DlssgMod_ConfigureCrashRecord(const void* options);
DLSSG_BACKEND_API int32_t DlssgMod_ConfigureDebugOverlay(const void* options);
DLSSG_BACKEND_API int32_t DlssgMod_ConfigureDetailRestore(const void* options);
DLSSG_BACKEND_API int32_t DlssgMod_ConfigureImageApprox(const void* options);
DLSSG_BACKEND_API int32_t DlssgMod_ConfigureProbe(const void* options);
DLSSG_BACKEND_API int32_t DlssgMod_ConfigureRr(const void* options);
DLSSG_BACKEND_API int32_t DlssgMod_ConfigureSr(const void* options);
DLSSG_BACKEND_API int32_t DlssgMod_ConfigureSrTiers(const void* options);
DLSSG_BACKEND_API int32_t DlssgMod_ConfigureXefg(const void* options);
DLSSG_BACKEND_API int32_t DlssgMod_InstallCaptureSr(const void* options);
DLSSG_BACKEND_API int32_t DlssgMod_InstallDebugOverlay(const void* options);
DLSSG_BACKEND_API int32_t DlssgMod_InstallFrameTiming(const void* options);
DLSSG_BACKEND_API int32_t DlssgMod_InstallRr(const void* options);
DLSSG_BACKEND_API int32_t DlssgMod_InstallSr(const void* options);
DLSSG_BACKEND_API int32_t SM86Bridge_GetStats(void* out);
DLSSG_BACKEND_API int32_t SM86Bridge_SetObserver(void* observer);
DLSSG_BACKEND_API int32_t SM86Bridge_ProbeRequirements(void* handle, uint32_t* bridge_flags,
                                                        uint32_t* status_out);

#ifdef __cplusplus
}

namespace dlssg::abi {

inline constexpr uint32_t kModAbi = DLSSG_MOD_ABI;
inline constexpr uint32_t kBackendInfoSize = DLSSG_MOD_BACKEND_INFO_SIZE;
inline constexpr uint32_t kOptionsSize = DLSSG_MOD_OPTIONS_SIZE;
inline constexpr uint32_t kTuningSize = DLSSG_MOD_TUNING_SIZE;
inline constexpr uint32_t kDefaultMaxGeneratedFrames = 3;
inline constexpr uint32_t kDefaultLogLevel = 2;
inline constexpr uint32_t kDefaultEvaluateEvery = 120;
inline constexpr uint32_t kDefaultMarkerX = 8;
inline constexpr uint32_t kDefaultMarkerY = 8;
inline constexpr uint32_t kDefaultMarkerScale = 3;
inline constexpr const char* kBackendId = "dlssg-310.9.16-d3d12-sm86";

inline DlssgModTuningOptions defaultTuning() noexcept {
    DlssgModTuningOptions t{};
    t.size = kTuningSize;
    t.abi = kModAbi;
    t.max_generated_frames = kDefaultMaxGeneratedFrames;
    t.log_level = kDefaultLogLevel;
    t.log_to_file = 1;
    t.reserved0 = 0;
    t.evaluate_every = kDefaultEvaluateEvery;
    t.marker_enabled = 0;
    t.marker_x = kDefaultMarkerX;
    t.marker_y = kDefaultMarkerY;
    t.marker_scale = kDefaultMarkerScale;
    return t;
}

inline DlssgModOptions defaultOptions() noexcept {
    DlssgModOptions o{};
    o.size = kOptionsSize;
    o.abi = kModAbi;
    o.module = nullptr;
    o.route_flags = 0;
    o.reserved0 = 0;
    o.log_path = nullptr;
    o.tuning = defaultTuning();
    o.reserved1 = 0;
    return o;
}

inline bool handshakeValid(const DlssgModBackendInfo& info) noexcept {
    return info.size == kBackendInfoSize && info.abi == kModAbi;
}

} // namespace dlssg::abi
#endif
