#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace dlssg::frame_timing {

enum class StampStatus : uint8_t {
    Ok = 0,
    Late,
    Lost,
};

struct SrStamp {
    double start_ms = 0.0;
    double end_ms = 0.0;
    double gpu_ms = 0.0;
    double cpu_call_ms = 0.0;
    StampStatus status = StampStatus::Ok;
};

struct FgStamp {
    double start_ms = 0.0;
    double end_ms = 0.0;
    double gpu_ms = 0.0;
    double cpu_call_ms = 0.0;
    int multi_frame_index = 0;
    bool has_multi_frame_index = true;
    StampStatus status = StampStatus::Ok;
};

struct FrameRow {
    uint64_t frame = 0;
    double t_ms = 0.0;
    std::optional<double> dt_ms;
    std::optional<double> sr_ms;
    std::optional<double> fg_ms;
    uint32_t n = 0;
    std::optional<double> fgw_ms;
    std::optional<double> gdt_ms;
    std::optional<double> src_ms;
    std::optional<double> fgc_ms;
    uint32_t sr_count = 0;
    bool orphan = false;
    bool unknown_index = false;
    bool sr_stamp_missing = false;
    bool fg_stamp_missing = false;

    std::string flags() const {
        std::string out;
        auto append = [&out](const std::string& s) {
            if (!out.empty()) out += ' ';
            out += s;
        };
        if (sr_stamp_missing) append("x:sr");
        if (fg_stamp_missing) append("x:fg");
        if (sr_count > 1) append("srn=" + std::to_string(sr_count));
        if (orphan) append("orphan");
        return out.empty() ? "-" : out;
    }
};

inline std::string formatRow(const FrameRow& row) {
    std::ostringstream out;
    auto fixed = [&out](const std::optional<double>& v, int width, int precision) {
        if (!v.has_value()) {
            out << std::setw(width) << "-";
        } else {
            out << std::fixed << std::setprecision(precision) << std::setw(width) << *v;
        }
    };
    out << std::setw(10) << row.frame << ' ';
    out << std::fixed << std::setprecision(3) << std::setw(11) << row.t_ms << ' ';
    fixed(row.dt_ms, 9, 3);
    out << ' ';
    fixed(row.sr_ms, 8, 3);
    out << ' ';
    fixed(row.fg_ms, 8, 3);
    out << ' ' << std::setw(2) << row.n << ' ';
    fixed(row.fgw_ms, 8, 3);
    out << ' ';
    fixed(row.gdt_ms, 8, 3);
    out << ' ';
    fixed(row.src_ms, 7, 3);
    out << ' ';
    fixed(row.fgc_ms, 7, 3);
    out << "  " << row.flags();
    return out.str();
}

inline constexpr const char* kColumnHeader =
    "#    frame       t_ms     dt_ms    sr_ms    fg_ms  n   fgw_ms    gdt_ms   src_ms   fgc_ms  flags";

inline constexpr double kIdleGapMs = 250.0;

class Assembler {
public:
    explicit Assembler(double idle_gap_ms = kIdleGapMs) : idle_gap_ms_(idle_gap_ms) {}

    void onSr(const SrStamp& stamp) {
        markOrigin(stamp.start_ms);
        if (group_.has_value()) {
            emitGroup();
        }
        queueSr(stamp);
    }

    void onFg(const FgStamp& stamp) {
        markOrigin(stamp.start_ms);
        if (!stamp.has_multi_frame_index || stamp.multi_frame_index <= 0) {
            if (group_.has_value()) emitGroup();
            Group g;
            g.start_ms = stamp.start_ms;
            g.end_ms = stamp.end_ms;
            g.stamps.push_back(stamp);
            g.sr = takePendingSr();
            g.unknown_index = true;
            emitGroupValue(g);
            return;
        }

        if (stamp.multi_frame_index == 1) {
            if (group_.has_value()) emitGroup();
            Group g;
            g.start_ms = stamp.start_ms;
            g.end_ms = stamp.end_ms;
            g.stamps.push_back(stamp);
            g.sr = takePendingSr();
            group_ = std::move(g);
            return;
        }

        // Index > 1
        if (!group_.has_value()) {
            Group g;
            g.start_ms = stamp.start_ms;
            g.end_ms = stamp.end_ms;
            g.stamps.push_back(stamp);
            g.sr = takePendingSr();
            g.orphan = true;
            group_ = std::move(g);
            return;
        }
        // A super-resolution stamp arriving inside an open group belongs to the
        // next real frame, not this group; keep it pending.
        group_->stamps.push_back(stamp);
        group_->end_ms = std::max(group_->end_ms, stamp.end_ms);
    }

    // Time-advance hook used by the writer thread / tests. Closes stale pending
    // SR and FG groups that have been idle longer than the 250 ms idle gap.
    void onTime(double now_ms) {
        if (group_.has_value()) {
            if (now_ms - group_->end_ms > idle_gap_ms_) emitGroup();
            return;
        }
        if (pending_sr_.has_value() && now_ms - pending_sr_->end_ms > idle_gap_ms_) {
            SrStamp sr = *pending_sr_;
            pending_sr_.reset();
            emitSoloSr(sr);
        }
    }

    std::vector<FrameRow> finish() {
        if (group_.has_value()) emitGroup();
        if (pending_sr_.has_value()) {
            SrStamp sr = *pending_sr_;
            pending_sr_.reset();
            emitSoloSr(sr);
        }
        return takeRows();
    }

    std::vector<FrameRow> takeRows() { return std::exchange(rows_, {}); }
    bool hasOpenGroup() const noexcept { return group_.has_value(); }
    bool hasPendingSr() const noexcept { return pending_sr_.has_value(); }

private:
    struct Group {
        std::vector<FgStamp> stamps;
        std::optional<SrStamp> sr;
        double start_ms = 0.0;
        double end_ms = 0.0;
        bool orphan = false;
        bool unknown_index = false;
    };

    void markOrigin(double t) {
        if (!origin_.has_value()) origin_ = t;
    }

    std::optional<SrStamp> takePendingSr() {
        return std::exchange(pending_sr_, std::nullopt);
    }

    void queueSr(const SrStamp& stamp) {
        if (pending_sr_.has_value()) {
            SrStamp previous = *pending_sr_;
            pending_sr_.reset();
            emitSoloSr(previous);
        }
        pending_sr_ = stamp;
    }

    FrameRow baseRow(double start_ms) {
        FrameRow row;
        row.frame = next_frame_++;
        row.t_ms = start_ms - origin_.value_or(start_ms);
        if (last_frame_start_.has_value()) row.dt_ms = start_ms - *last_frame_start_;
        last_frame_start_ = start_ms;
        return row;
    }

    void attachSr(FrameRow& row, const SrStamp& sr) {
        row.sr_count = 1;
        row.src_ms = sr.cpu_call_ms;
        if (sr.status == StampStatus::Ok) {
            row.sr_ms = sr.gpu_ms;
        } else {
            row.sr_stamp_missing = true;
            row.sr_ms.reset();
        }
        (void)row;
    }

    void emitSoloSr(const SrStamp& sr) {
        FrameRow row = baseRow(sr.start_ms);
        attachSr(row, sr);
        rows_.push_back(std::move(row));
    }

    void emitGroup() {
        if (!group_.has_value()) return;
        Group g = std::move(*group_);
        group_.reset();
        emitGroupValue(g);
    }

    void emitGroupValue(const Group& g) {
        double start = g.start_ms;
        if (g.sr.has_value()) start = g.sr->start_ms;
        FrameRow row = baseRow(start);
        if (g.sr.has_value()) attachSr(row, *g.sr);
        row.orphan = g.orphan;
        row.unknown_index = g.unknown_index;
        row.n = static_cast<uint32_t>(g.stamps.size());

        double sum_gpu = 0.0;
        double sum_cpu = 0.0;
        bool any_bad = false;
        double first_start = g.stamps.front().start_ms;
        double last_end = g.stamps.back().end_ms;
        for (const auto& s : g.stamps) {
            sum_cpu += s.cpu_call_ms;
            if (s.status == StampStatus::Ok) {
                sum_gpu += s.gpu_ms;
            } else {
                any_bad = true;
            }
            first_start = std::min(first_start, s.start_ms);
            last_end = std::max(last_end, s.end_ms);
        }
        row.fgc_ms = sum_cpu;
        row.fgw_ms = last_end - first_start;
        if (any_bad) {
            row.fg_stamp_missing = true;
            row.fg_ms.reset();
        } else {
            row.fg_ms = sum_gpu;
        }
        if (last_fg_start_.has_value()) row.gdt_ms = first_start - *last_fg_start_;
        last_fg_start_ = first_start;
        rows_.push_back(std::move(row));
    }

    double idle_gap_ms_ = kIdleGapMs;
    std::optional<double> origin_;
    std::optional<double> last_frame_start_;
    std::optional<double> last_fg_start_;
    std::optional<Group> group_;
    std::optional<SrStamp> pending_sr_;
    uint64_t next_frame_ = 0;
    std::vector<FrameRow> rows_;
};

} // namespace dlssg::frame_timing
