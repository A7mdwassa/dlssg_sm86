#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace dlssg::plugins {

enum class FgModKind : uint8_t {
    None = 0,
    RtxEncore,
    DlssgTransfusion,
    MfgUnlock,
    OptiScaler,
    DlssgToFsr3,
    DlssgSm86OtherCopy,
    ReshadeFgAddon,
    SecondBackend,
    SecondDlssgRuntime,
    NgxWrapper,
};

inline constexpr std::string_view kindName(FgModKind kind) noexcept {
    switch (kind) {
        case FgModKind::None: return "";
        case FgModKind::RtxEncore: return "rtx_encore";
        case FgModKind::DlssgTransfusion: return "dlssg_transfusion";
        case FgModKind::MfgUnlock: return "mfg_unlock";
        case FgModKind::OptiScaler: return "optiscaler";
        case FgModKind::DlssgToFsr3: return "dlssg_to_fsr3";
        case FgModKind::DlssgSm86OtherCopy: return "dlssg_sm86_other_copy";
        case FgModKind::ReshadeFgAddon: return "reshade_fg_addon";
        case FgModKind::SecondBackend: return "second_backend";
        case FgModKind::SecondDlssgRuntime: return "second_dlssg_runtime";
        case FgModKind::NgxWrapper: return "ngx_wrapper";
    }
    return "";
}

inline std::string lower(std::string_view input) {
    std::string out(input);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        if (c == '/') c = '\\';
    }
    return out;
}

inline bool contains(std::string_view haystack, std::string_view needle) noexcept {
    return haystack.find(needle) != std::string_view::npos;
}

// Name-based portion of the foreign-frame-generation-mod scan. The backend
// additionally checks exports, version strings and sibling config files.
inline std::optional<FgModKind> classifyModuleName(std::string_view module_name) {
    const std::string n = lower(module_name);
    const std::string_view leaf = [&] {
        const auto p = n.find_last_of('\\');
        return p == std::string::npos ? std::string_view(n) : std::string_view(n).substr(p + 1);
    }();

    if (contains(leaf, "rtx.encore") || contains(leaf, "rtxencore") ||
        contains(leaf, "rtx_encore")) {
        return FgModKind::RtxEncore;
    }
    if (contains(leaf, "dlssg.transfusion") || contains(leaf, "dlssg_transfusion")) return FgModKind::DlssgTransfusion;
    if (contains(leaf, "mfg.unlock") || contains(leaf, "mfg_unlock") ||
        contains(leaf, "mfg-unlock")) {
        return FgModKind::MfgUnlock;
    }
    if (contains(leaf, "optiscaler")) return FgModKind::OptiScaler;
    if (contains(leaf, "dlssg.to.fsr3") || contains(leaf, "dlssg_to_fsr3") || contains(leaf, "dlssg-to-fsr3")) {
        return FgModKind::DlssgToFsr3;
    }
    if (contains(leaf, "sm86_backend") && contains(n, "other")) return FgModKind::DlssgSm86OtherCopy;
    if (contains(leaf, "reshade") && contains(leaf, "fg")) return FgModKind::ReshadeFgAddon;
    return std::nullopt;
}

inline bool isNvidiaNgxModule(std::string_view module_name) noexcept {
    const std::string n = lower(module_name);
    const std::string_view leaf = [&] {
        const auto p = n.find_last_of('\\');
        return p == std::string::npos ? std::string_view(n) : std::string_view(n).substr(p + 1);
    }();
    return leaf == "nvngx.dll" || leaf == "_nvngx.dll" || leaf.rfind("nvngx_", 0) == 0;
}

} // namespace dlssg::plugins
