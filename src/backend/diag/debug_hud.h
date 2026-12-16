#pragma once

#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "common/rr_options.h"
#include "common/sr_options.h"

namespace dlssg::diag {

enum class BadgeColor : uint8_t {
    Green = 0,
    Cyan,
    Orange,
    Gray,
};

enum class FgEngine : uint8_t {
    Dlss = 0,
    Xess,
};

enum class SrBadgeKind : uint8_t {
    Accelerated,
    Official,
    Native,
};

struct SrDisplay {
    bool active = false;
    SrBadgeKind kind = SrBadgeKind::Native;
    dlssg::sr::TierAction action = dlssg::sr::TierAction::Native;
    char preset = 'K';
    dlssg::sr::Tier tier = dlssg::sr::Tier::Quality;
    double ms = 0.0;
    bool has_ms = false;
};

struct HudSnapshot {
    bool rr_active = false;
    dlssg::rr::Mode rr_mode = dlssg::rr::Mode::Off;
    bool rr_official = false;
    double rr_ms = 0.0;
    bool has_rr_ms = false;

    SrDisplay sr{};

    bool fg_active = false;
    FgEngine fg_engine = FgEngine::Dlss;
    double fg_ms = 0.0;
    bool has_fg_ms = false;
    uint32_t generated_frames = 0; // n: 1=2X .. 5=6X
};

struct Badge {
    std::string text;
    BadgeColor color = BadgeColor::Gray;

    bool operator==(const Badge& other) const { return text == other.text && color == other.color; }
};

struct CadenceState {
    enum class Active : uint8_t { Real, Generated, None };
    Active active = Active::None;
    uint32_t generated_index = 0;
};

struct HudRows {
    std::vector<Badge> row0; // RR then SR, omitted when inactive
    std::optional<std::string> row1;
    CadenceState cadence;
};

inline std::string formatMs(double ms) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1fMS", ms);
    return std::string(buf);
}

inline std::string formatFixedMs(double ms) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%4.1fMS", ms);
    return std::string(buf);
}

Badge rrBadge(const HudSnapshot& snapshot);
Badge srBadge(const SrDisplay& sr);
std::optional<std::string> row1Text(const HudSnapshot& snapshot);
std::string cadenceText(uint32_t generated_frames);
std::vector<Badge> buildRow0(const HudSnapshot& snapshot);

// Latches row0 text/colors and row1 fixed width once per real-frame group so
// OutputReal and every OutputInterpolated frame render identical geometry.
class HudLatch {
public:
    void beginGroup(const HudSnapshot& snapshot);
    bool latched() const noexcept { return latched_; }
    HudRows rows() const;
    HudRows setCadence(CadenceState cadence);
    uint32_t latchedGeneratedFrames() const noexcept { return generated_frames_; }

private:
    bool latched_ = false;
    std::vector<Badge> row0_;
    std::optional<std::string> row1_;
    uint32_t generated_frames_ = 0;
    CadenceState cadence_{};
};

// Frame-boundary hot-switch between accelerated INT8/PERF and Official FP16.
// A key press only arms a pending flip; applyAtFrameBoundary() performs it at
// the next real-frame boundary and reports whether the official path is active.
class OfficialToggle {
public:
    bool official() const noexcept { return official_; }
    bool pending() const noexcept { return pending_; }
    void press() noexcept { pending_ = true; }
    std::optional<bool> applyAtFrameBoundary() noexcept;

private:
    bool official_ = false;
    bool pending_ = false;
};

} // namespace dlssg::diag
