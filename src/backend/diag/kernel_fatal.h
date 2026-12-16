#pragma once

#include <cstdint>
#include <string_view>

namespace dlssg::diag {

// Synthetic exception code used by kernelFatal::raise(); the crash filter
// writes fg_gate_crash with name "dlssg_kernel_fatal" then TerminateProcess.
inline constexpr uint32_t kKernelFatalExceptionCode = 0xE0D55001u;

enum class FatalKind : uint8_t {
    Kernel,
    CuEntryMismatch,
    RefusedImage,
    Generic,
};

inline constexpr std::string_view fatalKindName(FatalKind kind) noexcept {
    switch (kind) {
        case FatalKind::Kernel: return "kernel";
        case FatalKind::CuEntryMismatch: return "cu_entry_mismatch";
        case FatalKind::RefusedImage: return "refused_image";
        case FatalKind::Generic: return "generic";
    }
    return "generic";
}

inline constexpr std::string_view fatalModuleName(bool sr) noexcept {
    return sr ? "sr_kernel_fatal" : "fg_kernel_fatal";
}

} // namespace dlssg::diag
