#include "backend/diag/debug_hud.h"

#include <cstdio>

namespace dlssg::diag {

Badge rrBadge(const HudSnapshot& snapshot) {
    if (!snapshot.rr_active || snapshot.rr_mode == dlssg::rr::Mode::Off) {
        return {"RR:OFF", BadgeColor::Gray};
    }
    std::string text = "RR:";
    BadgeColor color = BadgeColor::Green;
    if (snapshot.rr_official) {
        text += "ORIG";
        color = BadgeColor::Orange;
    } else if (snapshot.rr_mode == dlssg::rr::Mode::Performance) {
        text += "PERF";
    } else {
        text += "MIX";
    }
    if (snapshot.has_rr_ms) {
        text += ' ';
        text += formatMs(snapshot.rr_ms);
    }
    return {text, color};
}

Badge srBadge(const SrDisplay& sr) {
    if (!sr.active) return {"SR:OFF", BadgeColor::Gray};
    const std::string tier = "[" + std::string(dlssg::sr::tierShortName(sr.tier)) + "]";
    if (sr.kind == SrBadgeKind::Native) {
        return {"SR:NAT " + std::string(1, sr.preset) + tier, BadgeColor::Gray};
    }
    if (sr.kind == SrBadgeKind::Official) {
        std::string text = "SR:ORIG " + std::string(1, sr.preset) + tier;
        if (sr.has_ms) {
            text += ' ';
            text += formatMs(sr.ms);
        }
        return {text, BadgeColor::Orange};
    }
    if (!dlssg::sr::isAcceleratedAction(sr.action)) {
        return {"SR:NAT " + std::string(1, sr.preset) + tier, BadgeColor::Gray};
    }
    std::string text = "SR:" + std::string(dlssg::sr::actionName(sr.action)) + tier;
    if (sr.has_ms) {
        text += ' ';
        text += formatMs(sr.ms);
    }
    return {text, BadgeColor::Cyan};
}

std::string cadenceText(uint32_t generated_frames) {
    std::string text = "[RL]";
    for (uint32_t i = 1; i <= generated_frames; ++i) {
        text += " [G" + std::to_string(i) + "]";
    }
    return text;
}

std::optional<std::string> row1Text(const HudSnapshot& snapshot) {
    if (!snapshot.fg_active) return std::nullopt;
    const char* engine = snapshot.fg_engine == FgEngine::Xess ? "XE" : "DL";
    std::string line(engine);
    line += ' ';
    if (snapshot.has_fg_ms) {
        line += formatFixedMs(snapshot.fg_ms);
    } else {
        line += "  --MS";
    }
    line += ' ';
    line += cadenceText(snapshot.generated_frames);
    return line;
}

std::vector<Badge> buildRow0(const HudSnapshot& snapshot) {
    std::vector<Badge> badges;
    if (snapshot.rr_active && snapshot.rr_mode != dlssg::rr::Mode::Off) {
        badges.push_back(rrBadge(snapshot));
    }
    if (snapshot.sr.active) badges.push_back(srBadge(snapshot.sr));
    return badges;
}

void HudLatch::beginGroup(const HudSnapshot& snapshot) {
    row0_ = buildRow0(snapshot);
    row1_ = row1Text(snapshot);
    generated_frames_ = snapshot.generated_frames;
    // If SR/RR are inactive row1 moves to row0; keep the same row1 text as the
    // first/only line in that case.
    if (row0_.empty() && row1_.has_value()) {
        row0_.push_back(Badge{*row1_, BadgeColor::Gray});
    }
    cadence_ = CadenceState{CadenceState::Active::Real, 0};
    latched_ = true;
}

HudRows HudLatch::rows() const {
    HudRows out;
    out.row0 = row0_;
    out.row1 = row1_;
    out.cadence = cadence_;
    return out;
}

HudRows HudLatch::setCadence(CadenceState cadence) {
    cadence_ = cadence;
    return rows();
}

std::optional<bool> OfficialToggle::applyAtFrameBoundary() noexcept {
    if (!pending_) return std::nullopt;
    pending_ = false;
    official_ = !official_;
    return official_;
}

} // namespace dlssg::diag
