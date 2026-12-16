#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Portable helpers shared by the generated forwarder tables and loader.cpp.

namespace dlssg::proxy {

inline constexpr uint32_t kRoleActive = 1;
inline constexpr uint32_t kRoleStandby = 2;

enum class Role : uint32_t {
    Active = kRoleActive,
    Standby = kRoleStandby,
};

// The first proxy loaded in a process creates a process-wide named mutex
// (Local\DlssgSm86.Proxy.<pid>) and becomes active; later ones see
// ERROR_ALREADY_EXISTS and become standby (forward-only, no hooks/INI/log).
inline constexpr Role electRole(bool mutexAlreadyExisted) noexcept {
    return mutexAlreadyExisted ? Role::Standby : Role::Active;
}

inline constexpr uint32_t roleValue(Role role) noexcept {
    return static_cast<uint32_t>(role);
}

inline constexpr const char* roleName(Role role) noexcept {
    return role == Role::Standby ? "standby" : "active";
}

struct ExportSpec {
    uint16_t ordinal;
    const char* name; // nullptr for ordinal-only exports
};

struct AvailableExports {
    std::vector<std::string> names;
    std::vector<uint32_t> ordinals;
};

struct MissingExport {
    uint16_t ordinal = 0;
    std::string name; // empty for ordinal-only exports
};

struct ForwardResolution {
    uint32_t resolved = 0;
    std::vector<MissingExport> missing;

    uint32_t total() const noexcept {
        return resolved + static_cast<uint32_t>(missing.size());
    }
    bool complete() const noexcept { return missing.empty(); }
};

// Pure resolution of a generated forward table against the system DLL's
// exports. A named table entry requires that exact name; an ordinal-only
// entry (name == nullptr) requires that ordinal. Missing entries are
// reported instead of failing DllMain (proxy_forward_incomplete).
inline ForwardResolution resolveForwarders(const ExportSpec* specs,
                                           std::size_t count,
                                           const AvailableExports& available) {
    ForwardResolution out;
    for (std::size_t i = 0; i < count; ++i) {
        const ExportSpec& spec = specs[i];
        bool found = false;
        if (spec.name != nullptr && spec.name[0] != '\0') {
            for (const auto& name : available.names) {
                if (name == spec.name) {
                    found = true;
                    break;
                }
            }
        } else {
            for (const uint32_t ordinal : available.ordinals) {
                if (ordinal == spec.ordinal) {
                    found = true;
                    break;
                }
            }
        }
        if (found) {
            ++out.resolved;
        } else {
            out.missing.push_back(MissingExport{
                spec.ordinal, spec.name != nullptr ? spec.name : ""});
        }
    }
    return out;
}

// Comma-separated JSON-ish list used in proxy_forward_incomplete.missing_names.
inline std::string missingNamesSummary(const ForwardResolution& resolution) {
    std::string out;
    for (const auto& missing : resolution.missing) {
        if (!out.empty()) out += ',';
        if (!missing.name.empty()) {
            out += missing.name;
        } else {
            out += "#";
            out += std::to_string(missing.ordinal);
        }
    }
    return out;
}

// loader.cpp defines both DlssgProxy_* exports; on a non-Windows unit test
// build only the portable pieces exist. This reports whether the Win32
// adapter body was compiled in.
bool loaderBuiltForWindows() noexcept;

} // namespace dlssg::proxy
