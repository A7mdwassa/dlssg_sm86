#pragma once

#include <cstdint>
#include <cstddef>

// Minimal, self-contained NGX ABI surface recovered from sm86_backend.dll and
// docs/ARCHITECTURE.md. The real NVIDIA headers are not redistributed here.

namespace dlssg::ngx {

using NgxResult = uint32_t;
using NgxHandle = uint64_t;

inline constexpr uint32_t kNgxSuccess = 0u;
inline constexpr uint32_t kNgxFailFeatureRefused = 0xbad00001u;
inline constexpr uint32_t kNgxFailInvalidParameter = 0xbad00002u;
inline constexpr uint32_t kNgxFailOutOfDate = 0xbad0000bu;
inline constexpr uint32_t kNgxFailPresetFDriverGate = 0xbad0000cu;

enum class FeatureId : uint32_t {
    SuperResolution = 1,
    FrameGeneration = 11,
    RayReconstruction = 13,
};

struct FeatureDescriptor {
    FeatureId id = FeatureId::SuperResolution;
    void* parameters = nullptr;
    void* feature = nullptr;
};

struct EvaluateCall {
    FeatureId id = FeatureId::SuperResolution;
    NgxHandle handle = 0;
    void* parameters = nullptr;
    void* command_list = nullptr;
    uint32_t multi_frame_index = 0;
    uint32_t multi_frame_count = 0;
};

using CreateFeatureFn = NgxResult (*)(FeatureDescriptor*);
using EvaluateFeatureFn = NgxResult (*)(EvaluateCall*);
using GetFeatureRequirementsFn = NgxResult (*)(FeatureId, void* requirements);

struct NgxCoreExports {
    CreateFeatureFn create_feature = nullptr;
    EvaluateFeatureFn evaluate_feature = nullptr;
    GetFeatureRequirementsFn get_feature_requirements = nullptr;
    void* module = nullptr;
};

// Parameter-store object vtable slot offsets recovered from capture getter
// analysis (ngx param_store object: +0x40/+0x48 same 8-byte getter, etc.).
namespace param_slot {
inline constexpr uint32_t kSetter8 = 0x08;
inline constexpr uint32_t kSetterInt = 0x20;
inline constexpr uint32_t kSetterFloat = 0x30;
inline constexpr uint32_t kGetterPtr8 = 0x40;
inline constexpr uint32_t kGetter8 = 0x48;
inline constexpr uint32_t kGetter50 = 0x50;
inline constexpr uint32_t kGetterInt = 0x58;
inline constexpr uint32_t kGetterUInt = 0x60;
inline constexpr uint32_t kGetterDouble = 0x68;
inline constexpr uint32_t kGetterFloat = 0x70;
inline constexpr uint32_t kGetterBytes = 0x78;
} // namespace param_slot

// Well-known DLSS / DLSS-G parameter names used by the runtime and capture.
namespace param {
inline constexpr const char* Backbuffer = "DLSSG.Backbuffer";
inline constexpr const char* Depth = "DLSSG.Depth";
inline constexpr const char* MVecs = "DLSSG.MVecs";
inline constexpr const char* Hudless = "DLSSG.HUDLess";
inline constexpr const char* Ui = "DLSSG.UI";
inline constexpr const char* OutputInterpolated = "DLSSG.OutputInterpolated";
inline constexpr const char* OutputReal = "DLSSG.OutputReal";
inline constexpr const char* OutputDisableInterpolation = "DLSSG.OutputDisableInterpolation";
inline constexpr const char* Reset = "DLSSG.Reset";
inline constexpr const char* MultiFrameIndex = "DLSSG.MultiFrameIndex";
inline constexpr const char* MultiFrameCount = "DLSSG.MultiFrameCount";
inline constexpr const char* MultiFrameCountMax = "DLSSG.MultiFrameCountMax";
inline constexpr const char* BackbufferFormat = "DLSSG.BackbufferFormat";
inline constexpr const char* MvecJittered = "DLSSG.MvecJittered";
inline constexpr const char* MvecScale = "DLSSG.MvecScale";
inline constexpr const char* Jitter = "DLSSG.Jitter";
inline constexpr const char* CmdQueue = "DLSSG.CmdQueue";
inline constexpr const char* CameraPosY = "DLSSG.CameraPosY";
} // namespace param

} // namespace dlssg::ngx
