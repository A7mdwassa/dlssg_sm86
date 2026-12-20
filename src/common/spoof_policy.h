#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "common/device_sm.h"

namespace dlssg::spoof {

enum class ArchSpoofValue : uint8_t {
    Auto = 0,
    Ada,       // 0x190
    Blackwell, // 0x1b0
};

struct Policy {
    bool install = true;      // SpoofArchToGame != 0
    bool automatic = true;    // key absent or invalid at early peek
    // Absent/invalid SpoofArchValue matches sdli1995 0.4.3-bugfix2 Auto:
    // Turing reports Blackwell, Ampere reports Ada. Ada/Blackwell stay explicit.
    ArchSpoofValue value = ArchSpoofValue::Auto;
    bool explicit_value_key = false;
};

struct Peek {
    bool enabled = true;              // [General] Enabled
    bool install_spoof = true;        // SpoofArchToGame != 0
    bool explicit_spoof_key = false;  // key present and != auto
    ArchSpoofValue value = ArchSpoofValue::Auto;
    bool explicit_value_key = false;
};

inline std::string trimAscii(std::string_view input) {
    std::size_t begin = 0;
    std::size_t end = input.size();
    while (begin < end && (input[begin] == ' ' || input[begin] == '\t' ||
                           input[begin] == '\r' || input[begin] == '\n')) {
        ++begin;
    }
    while (end > begin && (input[end - 1] == ' ' || input[end - 1] == '\t' ||
                           input[end - 1] == '\r' || input[end - 1] == '\n')) {
        --end;
    }
    return std::string(input.substr(begin, end - begin));
}

inline std::string lowerAscii(std::string_view input) {
    std::string out(input);
    for (char& c : out) c = sm::lowerAscii(c);
    return out;
}

inline std::string normalizePath(std::string_view path) {
    std::string out = lowerAscii(path);
    for (char& c : out) {
        if (c == '/') c = '\\';
    }
    return out;
}

inline std::string_view leafName(std::string_view path) {
    const auto slash = path.find_last_of("\\/");
    return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

inline bool startsWith(std::string_view s, std::string_view prefix) noexcept {
    return s.size() >= prefix.size() && s.substr(0, prefix.size()) == prefix;
}

inline bool endsWith(std::string_view s, std::string_view suffix) noexcept {
    return s.size() >= suffix.size() && s.substr(s.size() - suffix.size()) == suffix;
}

// Recovered from docs/INSTALL.en.md SpoofArchToGame/SpoofArchValue rows and
// src/common/spoof_policy.h description: NVIDIA components, driver-store
// components, NGX model-store snippets except sl_*, and .bin modules see truth.
inline bool isExcludedModule(std::string_view module_path) {
    const std::string path = normalizePath(module_path);
    const std::string_view leaf = leafName(path);

    if (leaf == "_nvngx.dll" || startsWith(leaf, "nvngx_") ||
        startsWith(leaf, "nvapi") || leaf == "sm86_backend.dll") {
        return true;
    }
    if (path.find("\\driverstore\\filerepository\\") != std::string::npos) {
        return true;
    }
    static constexpr std::string_view kModels = "\\nvidia\\ngx\\models\\";
    const auto models_pos = path.find(kModels);
    if (models_pos != std::string::npos) {
        const std::string_view under_models = std::string_view(path).substr(models_pos + kModels.size());
        // models\sl_* (Streamline OTA plugins) is deliberately rewritten and
        // may be a .bin; every other component under NGX models sees truth.
        if (!startsWith(under_models, "sl_")) return true;
        return false;
    }
    if (endsWith(leaf, ".bin")) return true;
    return false;
}

inline std::optional<ArchSpoofValue> parseArchSpoofValueStrict(std::string_view raw) {
    const std::string v = lowerAscii(trimAscii(raw));
    if (v == "auto") return ArchSpoofValue::Auto;
    if (v == "ada" || v == "0x190") return ArchSpoofValue::Ada;
    if (v == "blackwell" || v == "0x1b0") return ArchSpoofValue::Blackwell;
    return std::nullopt;
}

inline std::optional<bool> parseFlagStrict(std::string_view raw) {
    const std::string v = trimAscii(raw);
    if (v == "0") return false;
    if (v == "1") return true;
    return std::nullopt;
}

// Kernel32-only early peek: absent/invalid values count as Auto (Turing -> Blackwell, Ampere -> Ada).
inline Peek parsePeek(std::string_view enabled,
                      std::string_view spoof_to_game,
                      std::string_view spoof_value) {
    Peek p;
    const std::string e = lowerAscii(trimAscii(enabled));
    p.enabled = !(e == "0");
    const std::string s = lowerAscii(trimAscii(spoof_to_game));
    if (s.empty() || s == "auto") {
        p.install_spoof = true;
        p.explicit_spoof_key = false;
    } else if (s == "0") {
        p.install_spoof = false;
        p.explicit_spoof_key = true;
    } else if (s == "1") {
        p.install_spoof = true;
        p.explicit_spoof_key = true;
    } else {
        p.install_spoof = true;
        p.explicit_spoof_key = false;
    }
    if (auto v = parseArchSpoofValueStrict(spoof_value); v) {
        p.value = *v;
        p.explicit_value_key = *v != ArchSpoofValue::Auto;
    } else {
        p.value = ArchSpoofValue::Auto;
        p.explicit_value_key = false;
    }
    return p;
}

inline Policy policyFromPeek(const Peek& p) {
    Policy policy;
    policy.install = p.install_spoof;
    policy.automatic = !p.explicit_spoof_key;
    policy.value = p.value;
    policy.explicit_value_key = p.explicit_value_key;
    return policy;
}

inline bool peekMatchesParsed(const Peek& peek, bool enabled, bool install_spoof,
                              ArchSpoofValue value) {
    return peek.enabled == enabled && peek.install_spoof == install_spoof &&
           peek.value == value;
}

inline uint32_t reportedArch(uint32_t real_arch, const Policy& policy) noexcept {
    if (!policy.install) return real_arch;
    if (real_arch != sm::kArchTuring && real_arch != sm::kArchAmpere) return real_arch;
    if (policy.value == ArchSpoofValue::Ada) return sm::kArchAda;
    if (policy.value == ArchSpoofValue::Blackwell) return sm::kArchBlackwell;
    return real_arch == sm::kArchTuring ? sm::kArchBlackwell : sm::kArchAda;
}

// Automatic spoofing stays silent on non-Turing hardware until either a
// rewrite happened or the backend confirmed the Turing host. Explicit 1
// always releases its queued records.
inline bool releaseRecords(const Policy& policy, bool turing_host, bool applied) noexcept {
    if (!policy.install) return false;
    if (!policy.automatic) return true;
    return turing_host && applied;
}

inline bool applySpoofForCaller(uint32_t real_arch, std::string_view caller_path,
                                const Policy& policy, uint32_t& out_arch) noexcept {
    out_arch = real_arch;
    if (!policy.install) return false;
    if (real_arch != sm::kArchTuring && real_arch != sm::kArchAmpere) return false;
    if (isExcludedModule(caller_path)) return false;
    out_arch = reportedArch(real_arch, policy);
    return out_arch != real_arch;
}

} // namespace dlssg::spoof
