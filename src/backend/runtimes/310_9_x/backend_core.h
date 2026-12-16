#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "common/bridge.h"
#include "common/device_class.h"
#include "common/device_sm.h"
#include "common/kernel_selection.h"
#include "common/mod_api.h"
#include "common/runtime_identity.h"
#include "backend/runtimes/310_9_x/profile.h"

namespace dlssg::backend {

struct InstallInput {
    uint32_t actual_sm = 0;
    uint32_t arch_code = 0;
    std::string_view gpu_name;
    bool cuda_available = true;
    uint32_t cuda_version = sm::kMinCudaVersion;
    bool force_sm86_route = false;
    bool simulate_ampere = false;
    bool target_sm75 = false;
    bool pin_target = false;
    bool kernel_image_ptx = false;
    bool kernel_image_cubin = false;
    bool kernel_image_original = false;
    bool pack_found = false;
    bool pack_accepted = false;
    bool pack_has_cubin = false;
    uint32_t max_generated_frames = 3;
    std::string_view pack_model;
    std::string_view pack_schema;
    std::string_view pack_manifest;
    std::string_view pack_reason;
    std::string_view runtime_model = runtime::kDefaultRuntimeModel;
    std::string_view runtime_version = runtime::kDefaultRuntimeVersion;
};

struct InstallDecision {
    bool ok = false;
    bool active = false;
    bool newer_route = false;
    bool arch_bridge = false;
    bool turing_host = false;
    uint32_t actual_sm = 0;
    uint32_t target_sm = 86;
    uint32_t arch_after_hook = 0;
    kernels::RequestedImage requested_image = kernels::RequestedImage::Auto;
    kernels::SelectedImage image = kernels::SelectedImage::Original;
    std::string kernel_pack_outcome = "not_needed";
    std::string reason; // refusal reason, empty when ok
};

inline constexpr bool isNewerRouteSm(uint32_t sm) noexcept {
    return sm == sm::kSm89 || sm >= sm::kSm120;
}

inline bool profileCompatibleWithPack(const profile::RuntimeProfile& profile,
                                      std::string_view pack_model,
                                      std::string_view runtime_model) noexcept {
    if (!profileConsistent(profile)) return false;
    return pack_model == runtime_model;
}

// Pure install decision. Mirrors the 2026-10-26 rules:
// - R580 / CUDA 13.0 floor;
// - family choose(sm): 75 -> sm75, 86 -> sm86, else PTX;
// - pinned target must not be above physical SM;
// - Original conflicts with explicit PTX/Cubin;
// - RTX 40/50 run through PTX unless KernelImage=Original, and Original on
//   RTX 40 cannot serve MaxGeneratedFrames > 1;
// - a selected project kernel route never falls back to runtime kernels when
//   the pack is missing/rejected.
inline InstallDecision decideInstall(const InstallInput& in) {
    InstallDecision out;
    out.actual_sm = in.actual_sm;
    out.turing_host = (in.actual_sm == sm::kSm75) && sm::isRtxName(in.gpu_name);
    out.arch_after_hook = out.turing_host ? sm::kArchAda : sm::kArchAmpere;

    if (!in.cuda_available || !sm::driverMeetsFloor(in.cuda_version)) {
        out.reason = "driver_below_floor";
        return out;
    }

    if (in.kernel_image_original && (in.kernel_image_ptx || in.kernel_image_cubin)) {
        out.reason = "kernel_image_requested_conflict";
        return out;
    }

    out.target_sm = kernels::targetSmFor(in.actual_sm, in.pin_target, in.target_sm75);
    if (in.actual_sm < out.target_sm) {
        out.reason = "GPU is below the selected kernel target";
        return out;
    }

    const bool native_route = in.actual_sm == sm::kSm75 || in.actual_sm == sm::kSm86 ||
                              in.force_sm86_route;
    const bool newer_gpu = !native_route && isNewerRouteSm(in.actual_sm) &&
                           sm::isRtxName(in.gpu_name);
    const bool newer_route = newer_gpu && !in.kernel_image_original;
    out.arch_bridge = native_route;
    out.newer_route = newer_route;
    const bool route_active = native_route || newer_gpu;
    if (!route_active) {
        out.reason = "not_rtx40_or_rtx50_architecture";
        return out;
    }

    if (in.kernel_image_original) {
        out.requested_image = kernels::RequestedImage::Original;
    } else if (in.kernel_image_ptx) {
        out.requested_image = kernels::RequestedImage::Ptx;
    } else if (in.kernel_image_cubin) {
        out.requested_image = kernels::RequestedImage::Cubin;
    } else {
        out.requested_image = kernels::RequestedImage::Auto;
    }

    const auto selection = kernels::select(
        out.requested_image, in.actual_sm, out.target_sm, true, in.pack_has_cubin);
    if (!selection.ok) {
        out.reason = std::string(selection.reason);
        return out;
    }
    out.image = selection.image;

    if (out.image == kernels::SelectedImage::Original) {
        if (in.actual_sm == sm::kSm89 && in.max_generated_frames > 1) {
            out.reason = "max_generated_frames_unsupported:runtime_kernels";
            return out;
        }
        out.kernel_pack_outcome = "not_needed";
        out.active = true;
        out.ok = true;
        return out;
    }

    if (!in.pack_found) {
        out.kernel_pack_outcome = "missing";
        out.reason = "kernel_pack_missing";
        return out;
    }
    if (!in.pack_accepted) {
        out.kernel_pack_outcome = "rejected";
        out.reason = in.pack_reason.empty() ? "kernel_pack_rejected" : std::string(in.pack_reason);
        return out;
    }
    if (!in.pack_model.empty() && in.pack_model != in.runtime_model) {
        out.kernel_pack_outcome = "rejected";
        out.reason = "model";
        return out;
    }
    if (in.kernel_image_cubin && !in.pack_has_cubin) {
        out.reason = "pack_has_no_cubin";
        return out;
    }
    out.kernel_pack_outcome = "accepted";
    out.active = true;
    out.ok = true;
    return out;
}

struct BackendState {
    bool installed = false;
    bool turing_host = false;
    uint32_t max_generated_frames = 5;
    std::string runtime_version = "pending";
    bool kernel_pack_found = false;
    uint32_t kernel_pack_outcome = 0; // 0 not_needed, 1 accepted, 2 missing, 3 rejected
    std::string kernel_pack_model;
    std::string kernel_pack_schema;
    std::string kernel_pack_manifest;
    InstallDecision last_decision;
};

inline BackendState& state() {
    static BackendState value;
    return value;
}

inline uint32_t outcomeCodeFromName(std::string_view name) noexcept {
    if (name == "accepted") return 1;
    if (name == "missing") return 2;
    if (name == "rejected") return 3;
    return 0; // not_needed
}

inline void applyInstallDecision(BackendState& state, const InstallDecision& decision,
                                 const InstallInput& input) {
    state.installed = decision.ok;
    state.turing_host = decision.turing_host;
    state.last_decision = decision;
    state.runtime_version = std::string(input.runtime_version);
    state.kernel_pack_found = input.pack_found;
    state.kernel_pack_outcome = outcomeCodeFromName(decision.kernel_pack_outcome);
    state.kernel_pack_model = std::string(input.pack_model);
    state.kernel_pack_schema = std::string(input.pack_schema);
    state.kernel_pack_manifest = std::string(input.pack_manifest);
}

inline void resetState(BackendState& state) {
    state = BackendState{};
}

} // namespace dlssg::backend
