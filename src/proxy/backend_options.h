#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "common/bridge.h"
#include "common/mod_api.h"
#include "common/rr_options.h"
#include "common/sr_options.h"

// Wire-format option structures and pure builders for the shipped compiled
// backend (sm86_backend.dll). Layouts and flag bits are recovered from the
// shipped proxy/backend pair (docs/ARCHITECTURE.md and IDA evidence); the
// compiled backend consumes these structs for its optimized kernel routes.
// Python-free / OS-free so Linux and Windows tests can pin the exact ABI.

namespace dlssg::proxy::backendOptions {

struct FgRouteFlagInput {
    uint32_t optimized_tier = 0;
    uint32_t disable_fusions = 0;
    int image_patches = -1; // -1 absent (tier default), 0 off, 1 on
    int image_approx = -1;  // -1 absent (tier default), 0 off, 1 on
    uint32_t catmull_rom_warp = 0; // 0 off, 1 five-tap, 2 nine-tap
};

// Mirrors version.dll sub_18003B5E0 exactly.
inline constexpr uint32_t optimizedRouteFlags(const FgRouteFlagInput& in) noexcept {
    uint32_t flags;
    bool image_approx_default;
    bool patches_enabled;
    uint32_t optimized_only;
    if (in.optimized_tier != 0) {
        flags = bridge::kFlagOptimized | bridge::kFlagImagePatches;
        image_approx_default = in.optimized_tier != 1;
        patches_enabled = true;
        optimized_only = bridge::kFlagOptimized;
    } else {
        flags = bridge::kFlagImagePatches;
        image_approx_default = false;
        patches_enabled = false;
        optimized_only = 0;
    }
    if (in.image_patches >= 0) patches_enabled = in.image_patches != 0;
    if (patches_enabled) flags = optimized_only;

    flags |= (in.disable_fusions & 0x3fu) << bridge::kFlagDisableFusionsShift;

    bool image_approx = image_approx_default;
    if (in.image_approx >= 0) image_approx = in.image_approx != 0;
    if (image_approx) flags |= bridge::kFlagImageApprox;
    if (in.catmull_rom_warp != 0) flags |= bridge::kFlagCatmullRomWarp;
    return flags;
}

inline constexpr uint32_t presetRouteFlags(char preset) noexcept {
    if (preset == 'A') return bridge::kFlagPresetA;
    if (preset == 'B') return bridge::kFlagPresetB;
    if (preset == 'C') return bridge::kFlagPresetC;
    return 0;
}

// Wire enum values recovered from version.dll sub_180042AD0 / off_18009F3B0.
// Note: this order differs from the reconstructed sr::Mode enum.
inline constexpr uint32_t srWireMode(sr::Mode mode) noexcept {
    switch (mode) {
        case sr::Mode::Off: return 0;
        case sr::Mode::MInt8: return 1;
        case sr::Mode::LInt8: return 2;
        case sr::Mode::MFp16: return 3;
        case sr::Mode::LFp16: return 4;
        case sr::Mode::MPerf: return 6;
        case sr::Mode::LPerf: return 7;
        case sr::Mode::AutoInt8: return 8;
        case sr::Mode::AutoPerf: return 9;
    }
    return 0;
}

// Per-tier action wire values recovered from version.dll off_18009F540.
inline constexpr uint32_t srWireTierAction(sr::TierAction action) noexcept {
    switch (action) {
        case sr::TierAction::Auto: return 0;
        case sr::TierAction::Native: return 1;
        case sr::TierAction::Off: return 1; // Off and Native share "no preset/row"
        case sr::TierAction::MInt8: return 2;
        case sr::TierAction::LInt8: return 3;
        case sr::TierAction::MPerf: return 4;
        case sr::TierAction::LPerf: return 5;
        case sr::TierAction::MFp16: return 6;
        case sr::TierAction::LFp16: return 7;
    }
    return 0;
}

inline constexpr uint32_t srKernelSetSmCode(sr::KernelSetSM sm) noexcept {
    switch (sm) {
        case sr::KernelSetSM::Auto: return 0;
        case sr::KernelSetSM::Sm75: return 75;
        case sr::KernelSetSM::Sm86: return 86;
        case sr::KernelSetSM::Sm120: return 120;
    }
    return 0;
}

inline constexpr bool hasSrTierOverrides(const sr::Options& options) noexcept {
    for (const auto action : options.tiers) {
        if (action != sr::TierAction::Auto) return true;
    }
    return false;
}

// DlssgMod_ConfigureSrTiers: 32 bytes, abi 1, six tier actions.
struct SrTiersOptions {
    uint32_t size = 32;
    uint32_t abi = 1;
    std::array<uint32_t, 6> actions{};
};
static_assert(sizeof(SrTiersOptions) == 32);

inline SrTiersOptions makeSrTiersOptions(const sr::Options& options) {
    SrTiersOptions out;
    for (std::size_t i = 0; i < out.actions.size(); ++i) {
        out.actions[i] = srWireTierAction(options.tiers[i]);
    }
    return out;
}

// DlssgMod_ConfigureSr: 56 bytes, abi 2.
struct SrOptions {
    uint32_t size = 56;
    uint32_t abi = 2;
    uint32_t mode = 0;
    uint32_t reserved12 = 0;
    uint32_t auxiliary = 1;
    uint32_t kernel_image = 0;
    uint32_t observe_frames = 1;
    uint32_t reserved28 = 0;
    const wchar_t* kernel_set_path = nullptr;
    const wchar_t* ini_path = nullptr;
    uint32_t kernel_set_sm = 0;
    uint32_t reserved52 = 0;
};
static_assert(sizeof(SrOptions) == 56);
static_assert(offsetof(SrOptions, kernel_set_path) == 32);
static_assert(offsetof(SrOptions, ini_path) == 40);
static_assert(offsetof(SrOptions, kernel_set_sm) == 48);

inline SrOptions makeSrOptions(const sr::Options& options,
                               const wchar_t* kernel_set_path,
                               const wchar_t* ini_path) {
    SrOptions out;
    out.mode = srWireMode(options.mode);
    out.auxiliary = options.auxiliary ? 1u : 0u;
    out.kernel_image = static_cast<uint32_t>(options.kernel_image);
    out.observe_frames = options.observe_frames;
    out.kernel_set_path = kernel_set_path;
    out.ini_path = ini_path;
    out.kernel_set_sm = srKernelSetSmCode(options.kernel_set_sm);
    return out;
}

// DlssgMod_ConfigureRr: 48 bytes, abi 2.
struct RrOptions {
    uint32_t size = 48;
    uint32_t abi = 2;
    uint32_t mode = 0;
    uint32_t reserved12 = 0;
    const wchar_t* ini_path = nullptr;
    const wchar_t* kernel_set_path = nullptr;
    uint32_t kernel_image = 0;
    uint32_t observe_frames = 1;
    uint32_t observe = 0;
    uint32_t reserved44 = 0;
};
static_assert(sizeof(RrOptions) == 48);
static_assert(offsetof(RrOptions, ini_path) == 16);
static_assert(offsetof(RrOptions, kernel_set_path) == 24);
static_assert(offsetof(RrOptions, kernel_image) == 32);
static_assert(offsetof(RrOptions, observe_frames) == 36);
static_assert(offsetof(RrOptions, observe) == 40);

inline RrOptions makeRrOptions(const rr::Options& options,
                               const wchar_t* ini_path,
                               const wchar_t* kernel_set_path) {
    RrOptions out;
    out.mode = static_cast<uint32_t>(options.mode);
    out.ini_path = ini_path;
    out.kernel_set_path = kernel_set_path;
    out.kernel_image = static_cast<uint32_t>(options.kernel_image);
    out.observe_frames = options.observe_frames;
    out.observe = options.observe;
    return out;
}

// DlssgMod_ConfigureXefg: 32 bytes, abi 1.
struct XefgOptions {
    uint32_t size = 32;
    uint32_t abi = 1;
    uint32_t requested = 1;
    uint32_t flow_resolution = 0x408;
    uint32_t use_hudless = 2;
    uint32_t reserved20 = 0;
    uint32_t reserved24 = 18;
    uint32_t mode_performance = 0;
};
static_assert(sizeof(XefgOptions) == 32);

inline constexpr XefgOptions makeXefgOptions(uint32_t flow_resolution_code,
                                             uint32_t use_hudless_code,
                                             bool mode_performance) noexcept {
    XefgOptions out;
    out.flow_resolution = flow_resolution_code;
    out.use_hudless = use_hudless_code;
    out.mode_performance = mode_performance ? 1u : 0u;
    return out;
}

// DlssgMod_ConfigureImageApprox: 24 bytes, abi 1 (append-only tail carries
// the DLSSG Mode=Performance INT8 fast-path flag at +20).
struct ImageApproxOptions {
    uint32_t size = 24;
    uint32_t abi = 1;
    uint32_t optimized_tier = 0;
    uint32_t mask = 0;
    uint32_t mask_present = 0;
    uint32_t fg_performance_mode = 0;
};
static_assert(sizeof(ImageApproxOptions) == 24);

inline constexpr ImageApproxOptions makeImageApproxOptions(uint32_t optimized_tier,
                                                           bool mask_present,
                                                           uint32_t mask,
                                                           bool fg_performance_mode) noexcept {
    ImageApproxOptions out;
    out.optimized_tier = optimized_tier;
    out.mask = mask;
    out.mask_present = mask_present ? 1u : 0u;
    out.fg_performance_mode = fg_performance_mode ? 1u : 0u;
    return out;
}

// DlssgMod_ConfigureDetailRestore: 36 bytes, abi 1.
struct DetailRestoreOptions {
    uint32_t size = 36;
    uint32_t abi = 1;
    uint32_t field8 = 0;
    uint32_t catmull_rom_warp = 0; // 0 off, 5 five-tap, 9 nine-tap
    uint32_t field16 = 500;
    uint32_t field20 = 100;
    uint32_t field24 = 900;
    uint32_t field28 = 0;
    uint32_t optimized_tier = 0;
};
static_assert(sizeof(DetailRestoreOptions) == 36);

inline constexpr DetailRestoreOptions makeDetailRestoreOptions(uint32_t optimized_tier,
                                                               uint32_t catmull_rom_warp) noexcept {
    DetailRestoreOptions out;
    out.catmull_rom_warp = catmull_rom_warp == 1 ? 5u
                            : catmull_rom_warp == 2 ? 9u
                                                    : 0u;
    out.optimized_tier = optimized_tier;
    return out;
}

// DlssgMod_InstallSr / DlssgMod_InstallRr: 80 bytes, abi 1. The tuning block
// sits at offset 16, followed by the module handle at 64 and the wide snippet
// path at 72.
struct FeatureInstallOptions {
    uint32_t size = 80;
    uint32_t abi = 1;
    const wchar_t* log_path = nullptr;
    DlssgModTuningOptions tuning{};
    uint32_t reserved60 = 0;
    void* module = nullptr;
    const wchar_t* runtime_path = nullptr;
};
static_assert(sizeof(FeatureInstallOptions) == 80);
static_assert(offsetof(FeatureInstallOptions, log_path) == 8);
static_assert(offsetof(FeatureInstallOptions, tuning) == 16);
static_assert(offsetof(FeatureInstallOptions, reserved60) == 60);
static_assert(offsetof(FeatureInstallOptions, module) == 64);
static_assert(offsetof(FeatureInstallOptions, runtime_path) == 72);

inline FeatureInstallOptions makeFeatureInstallOptions(
    const wchar_t* log_path, const DlssgModTuningOptions& tuning,
    void* module, const wchar_t* runtime_path) {
    FeatureInstallOptions out;
    out.log_path = log_path;
    out.tuning = tuning;
    out.module = module;
    out.runtime_path = runtime_path;
    return out;
}

} // namespace dlssg::proxy::backendOptions
