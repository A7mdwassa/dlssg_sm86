#pragma once

#include <array>
#include <string_view>

namespace dlssg::diag {

// Event names recovered from sm86_backend.dll strings by the backend scout.
// Keeping them here pins the external log surface without needing the binary
// at runtime.
inline constexpr std::string_view kDiagEvents[] = {
    "install", "backend_install", "kernel_pack", "kernel_pack_missing",
    "kernel_pack_rejected", "driver_below_floor", "kernel_image_unavailable",
    "optimized_create", "image_approx", "feature_create",
    "feature_kernels_recreated", "kernel_create", "kernel_handle_recycled",
    "stale_variant_rejected", "evaluate", "fg_kernel_fatal",
    "fg_kernels_unavailable", "fg_feature_refused", "sr_kernel_fatal",
    "sr_kernels_unavailable", "sr_feature_refused", "sr_kernel_image_unavailable",
    "rr_kernel_set", "rr_kernel_replacements", "rr_requested", "rr_gate",
    "fg_gate_environment", "fg_gate_requirements", "fg_gate_capability",
    "fg_gate_create_feature", "fg_gate_summary", "fg_gate_exit", "fg_gate_crash",
    "foreign_fg_mod", "max_generated_frames_unsupported",
    "frame_timing_install", "frame_timing_device", "frame_timing_unavailable",
    "frame_timing_exit", "frame_timing_requested",
    "debug_overlay_install", "debug_hud", "mark_generated_frames",
    "toggle_official_key", "debug_toggle_official",
    "capture_requested", "capture_started", "capture_slot_dropped",
    "capture_plane_skipped", "capture_plane_inline", "capture_group_skipped",
    "capture_prewarm", "capture_finishing", "capture_done",
    "capture_waiting_for_key", "capture_start_key", "capture_waiting_for_reset",
    "capture_start_armed", "capture_start_timeout",
    "capture_sr_requested", "capture_sr_install", "capture_sr_hooks",
    "capture_sr_options", "capture_sr_feature", "capture_sr_prewarm",
    "capture_sr_waiting_for_key", "capture_sr_start", "capture_sr_burst",
    "capture_sr_frame", "capture_sr_skipped", "capture_sr_done",
    "xefg_requested", "xefg_model", "xefg_unavailable", "xefg_feature_refused",
    "xefg_kernel_fatal", "drs_dlssg", "mfg_drs_override", "preset_pinned",
    "preset_ineffective", "preset_layout_unexpected",
};

inline constexpr bool hasDiagEvent(std::string_view name) noexcept {
    for (const auto e : kDiagEvents) {
        if (e == name) return true;
    }
    return false;
}

} // namespace dlssg::diag
