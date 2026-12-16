#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "common/spoof_policy.h"

namespace dlssg::capture {

// Windows virtual-key codes accepted by ToggleOfficialKey / CaptureStartKey /
// CaptureSRStartKey.
inline std::optional<uint32_t> parseKeyName(std::string_view raw) {
    const std::string v = spoof::lowerAscii(spoof::trimAscii(raw));
    if (v.empty() || v == "0") return 0u;
    if (v.find('/') != std::string::npos || v.find(',') != std::string::npos) return std::nullopt;

    if (v.size() >= 2 && v[0] == 'f') {
        const std::string num = v.substr(1);
        if (num.size() >= 1 && num.size() <= 2 && num.find_first_not_of("0123456789") == std::string::npos) {
            try {
                std::size_t used = 0;
                const int n = std::stoi(num, &used, 10);
                if (used == num.size() && n >= 1 && n <= 24) {
                    return static_cast<uint32_t>(0x70 + (n - 1));
                }
            } catch (...) {
            }
        }
        return std::nullopt;
    }

    struct Named { std::string_view name; uint32_t vk; };
    static constexpr Named kNamed[] = {
        {"insert", 0x2D}, {"delete", 0x2E}, {"home", 0x24}, {"end", 0x23},
        {"pageup", 0x21}, {"pagedown", 0x22}, {"pause", 0x13}, {"scrolllock", 0x91},
    };
    for (const auto& n : kNamed) {
        if (v == n.name) return n.vk;
    }

    if (v.size() == 1) {
        const char c = v[0];
        if (c >= 'a' && c <= 'z') return static_cast<uint32_t>(c - 'a' + 'A');
        if (c >= '0' && c <= '9') return static_cast<uint32_t>(c);
    }

    // Decimal or 0x-prefixed virtual-key code. 0 means off; 1..254 are keys.
    try {
        std::size_t used = 0;
        int base = 10;
        std::string digits = v;
        if (v.size() > 2 && v[0] == '0' && v[1] == 'x') {
            base = 16;
            digits = v.substr(2);
        }
        const unsigned long value = std::stoul(digits, &used, base);
        if (used == digits.size() && value <= 0xfe) return static_cast<uint32_t>(value);
    } catch (...) {
    }
    return std::nullopt;
}

enum class CapturedClass : uint8_t {
    Opaque,
    Buffer,
    Object,
    Numeric,
};

struct ParamObservation {
    std::string name;
    bool pointer_answer = false;
    bool numeric_answer = false;
    bool object_verified = false; // QueryInterface(ID3D12Resource) succeeded
    CapturedClass value_class = CapturedClass::Opaque;
    bool reproducible = true;
};

// A getter shared by pointer and numeric slots can return a numeric value as a
// pointer answer (e.g. CameraPosY float bits truncated by the +0x78 getter).
// A pointer answer with a same-named numeric answer is never trusted as a live
// pointer unless QueryInterface proved it is an object: demote to opaque and
// mark non-reproducible.
inline void demoteNumericPointerAliases(std::vector<ParamObservation>& observations) {
    for (auto& item : observations) {
        if (item.pointer_answer && item.numeric_answer && !item.object_verified) {
            item.value_class = CapturedClass::Opaque;
            item.reproducible = false;
        }
    }
}

inline constexpr uint32_t kDefaultReadbackMemoryMb = 0; // half available RAM
inline constexpr uint32_t kCaptureRingSlots = 4;
inline constexpr uint32_t kCaptureWaitLimitMs = 2000;
inline constexpr uint32_t kStartTimeoutMs = 180000; // 3 minutes

} // namespace dlssg::capture
