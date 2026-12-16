#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dlssg::diag {

inline constexpr uint32_t kDrsRuntimeFrameLimitKey = 0x104C9A99u;
inline constexpr uint32_t kDrsPluginRequestedFramesKey = 0x104D6667u;
inline constexpr uint32_t kDrsPresetOverrideKey = 0x10E41DF1u;
inline constexpr int32_t kDrsSettingNotFound = -160;

struct DrsKeyInfo {
    uint32_t id;
    std::string_view name;
    std::string_view consumer;
};

inline constexpr DrsKeyInfo kKnownDrsKeys[] = {
    {kDrsRuntimeFrameLimitKey, "runtime_frame_limit", "runtime"},
    {kDrsPluginRequestedFramesKey, "plugin_requested_frames", "plugin"},
    {kDrsPresetOverrideKey, "dlssg_ui_recomposition_preset", "preset"},
};

struct DrsValue {
    uint32_t key = 0;
    bool present = false;
    std::optional<int64_t> value;
    int32_t status = kDrsSettingNotFound;
    std::string_view location = "none";
};

inline constexpr bool isDrsNotFound(const DrsValue& v) noexcept {
    return !v.present && !v.value.has_value() && v.status == kDrsSettingNotFound;
}

class DrsProbe {
public:
    void record(uint32_t key, std::optional<int64_t> value, int32_t status,
                std::string_view location) {
        DrsValue v;
        v.key = key;
        v.present = value.has_value();
        v.value = value;
        v.status = status;
        v.location = location;
        values_.push_back(v);
    }
    const std::vector<DrsValue>& values() const noexcept { return values_; }
    std::optional<int64_t> runtimeFrameLimit() const {
        for (const auto& v : values_) {
            if (v.key == kDrsRuntimeFrameLimitKey) return v.value;
        }
        return std::nullopt;
    }
    std::optional<int64_t> pluginRequestedFrames() const {
        for (const auto& v : values_) {
            if (v.key == kDrsPluginRequestedFramesKey) return v.value;
        }
        return std::nullopt;
    }
    bool runtimeLimitPresent() const noexcept {
        return runtimeFrameLimit().has_value();
    }
    void clear() { values_.clear(); }

private:
    std::vector<DrsValue> values_;
};

} // namespace dlssg::diag
