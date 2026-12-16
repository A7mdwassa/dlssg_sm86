#include "test_harness.h"

#include <cmath>
#include <string>

#include "backend/diag/frame_timing_core.h"

using namespace dlssg::frame_timing;

namespace {
bool near(double a, double b, double eps = 1e-6) {
    return std::fabs(a - b) <= eps;
}
} // namespace

TEST_CASE(frame_timing_sr_before_fg_group_attaches) {
    Assembler a;
    a.onSr(SrStamp{.start_ms = 0.0, .end_ms = 1.0, .gpu_ms = 2.0, .cpu_call_ms = 0.5});
    a.onFg(FgStamp{.start_ms = 10.0, .end_ms = 11.0, .gpu_ms = 1.0, .cpu_call_ms = 1.0, .multi_frame_index = 1});
    a.onFg(FgStamp{.start_ms = 12.0, .end_ms = 13.0, .gpu_ms = 1.0, .cpu_call_ms = 1.0, .multi_frame_index = 2});
    a.onFg(FgStamp{.start_ms = 14.0, .end_ms = 15.0, .gpu_ms = 1.0, .cpu_call_ms = 1.0, .multi_frame_index = 3});
    const auto rows = a.finish();
    CHECK_EQ(rows.size(), 1u);
    const auto& row = rows[0];
    CHECK_EQ(row.frame, 0u);
    CHECK(near(row.t_ms, 0.0));
    CHECK(!row.dt_ms.has_value());
    CHECK(row.sr_ms.has_value());
    CHECK(near(*row.sr_ms, 2.0));
    CHECK(row.fg_ms.has_value());
    CHECK(near(*row.fg_ms, 3.0));
    CHECK_EQ(row.n, 3u);
    CHECK(row.fgw_ms.has_value());
    CHECK(near(*row.fgw_ms, 5.0));
    CHECK(!row.gdt_ms.has_value());
    CHECK(row.src_ms.has_value());
    CHECK(near(*row.src_ms, 0.5));
    CHECK(row.fgc_ms.has_value());
    CHECK(near(*row.fgc_ms, 3.0));
    CHECK_EQ(row.sr_count, 1u);
    CHECK(!row.orphan);
    CHECK_EQ(row.flags(), "-");
}

TEST_CASE(frame_timing_group_is_not_split_by_interleaved_sr) {
    Assembler a;
    a.onFg(FgStamp{.start_ms = 20.0, .end_ms = 21.0, .gpu_ms = 1.0, .cpu_call_ms = 0.5, .multi_frame_index = 1});
    a.onFg(FgStamp{.start_ms = 22.0, .end_ms = 23.0, .gpu_ms = 1.5, .cpu_call_ms = 0.5, .multi_frame_index = 2});
    // SR of the *next* real frame arrives while the FG group is open.
    a.onSr(SrStamp{.start_ms = 24.0, .end_ms = 25.0, .gpu_ms = 2.5, .cpu_call_ms = 0.25});
    a.onFg(FgStamp{.start_ms = 30.0, .end_ms = 31.0, .gpu_ms = 2.0, .cpu_call_ms = 0.75, .multi_frame_index = 1});
    const auto rows = a.finish();
    CHECK_EQ(rows.size(), 2u);
    const auto& r0 = rows[0];
    CHECK_EQ(r0.n, 2u);
    CHECK(!r0.sr_ms.has_value());
    CHECK(near(*r0.fg_ms, 2.5));
    CHECK(near(*r0.fgw_ms, 3.0));
    CHECK(!r0.gdt_ms.has_value());
    const auto& r1 = rows[1];
    CHECK_EQ(r1.n, 1u);
    CHECK(r1.sr_ms.has_value());
    CHECK(near(*r1.sr_ms, 2.5));
    CHECK(r1.dt_ms.has_value());
    CHECK(near(*r1.dt_ms, 4.0)); // 24 - 20, frame start is the attached SR
    CHECK(r1.gdt_ms.has_value());
    CHECK(near(*r1.gdt_ms, 10.0)); // 30 - 20 on FG GPU timeline
    CHECK_EQ(r1.frame, 1u);
}

TEST_CASE(frame_timing_sr_only_frames_and_idle_gap) {
    Assembler a;
    a.onSr(SrStamp{.start_ms = 0.0, .end_ms = 1.0, .gpu_ms = 1.25, .cpu_call_ms = 0.1});
    a.onSr(SrStamp{.start_ms = 100.0, .end_ms = 101.0, .gpu_ms = 1.5, .cpu_call_ms = 0.2});
    auto rows = a.finish();
    CHECK_EQ(rows.size(), 2u);
    CHECK(near(*rows[0].sr_ms, 1.25));
    CHECK(near(*rows[1].sr_ms, 1.5));
    CHECK(rows[1].dt_ms.has_value());
    CHECK(near(*rows[1].dt_ms, 100.0));
    CHECK_EQ(rows[1].frame, 1u);
    CHECK(!rows[0].fg_ms.has_value());

    Assembler b;
    b.onSr(SrStamp{.start_ms = 0.0, .end_ms = 1.0, .gpu_ms = 1.0});
    b.onTime(200.0);
    CHECK(b.hasPendingSr());
    CHECK(b.takeRows().empty());
    b.onTime(252.0); // 252 - end(1.0) = 251 > 250
    CHECK(!b.hasPendingSr());
    rows = b.takeRows();
    CHECK_EQ(rows.size(), 1u);
    CHECK(near(*rows[0].sr_ms, 1.0));
}

TEST_CASE(frame_timing_orphan_group_and_unknown_index) {
    Assembler a;
    a.onFg(FgStamp{.start_ms = 10.0, .end_ms = 11.0, .gpu_ms = 1.0, .multi_frame_index = 2});
    a.onFg(FgStamp{.start_ms = 12.0, .end_ms = 13.0, .gpu_ms = 2.0, .multi_frame_index = 3});
    auto rows = a.finish();
    CHECK_EQ(rows.size(), 1u);
    CHECK(rows[0].orphan);
    CHECK_EQ(rows[0].n, 2u);
    CHECK_EQ(rows[0].flags(), "orphan");
    CHECK(near(*rows[0].fg_ms, 3.0));

    Assembler b;
    b.onFg(FgStamp{.start_ms = 10.0, .end_ms = 11.0, .gpu_ms = 1.0, .has_multi_frame_index = false});
    b.onFg(FgStamp{.start_ms = 20.0, .end_ms = 21.0, .gpu_ms = 2.0, .has_multi_frame_index = false});
    rows = b.finish();
    CHECK_EQ(rows.size(), 2u);
    CHECK(rows[0].unknown_index);
    CHECK(!rows[0].orphan);
    CHECK_EQ(rows[0].n, 1u);
    CHECK_EQ(rows[1].n, 1u);
    CHECK(near(*rows[1].fg_ms, 2.0));
}

TEST_CASE(frame_timing_late_and_lost_stamps) {
    Assembler a;
    a.onSr(SrStamp{.start_ms = 0.0, .end_ms = 1.0, .gpu_ms = 2.0, .status = StampStatus::Late});
    a.onFg(FgStamp{.start_ms = 10.0, .end_ms = 11.0, .gpu_ms = 1.0, .multi_frame_index = 1});
    a.onFg(FgStamp{.start_ms = 12.0, .end_ms = 13.0, .gpu_ms = 1.0, .multi_frame_index = 2, .status = StampStatus::Lost});
    const auto rows = a.finish();
    CHECK_EQ(rows.size(), 1u);
    CHECK(rows[0].sr_stamp_missing);
    CHECK(!rows[0].sr_ms.has_value());
    CHECK(rows[0].fg_stamp_missing);
    CHECK(!rows[0].fg_ms.has_value());
    CHECK_EQ(rows[0].flags(), "x:sr x:fg");
    const std::string text = formatRow(rows[0]);
    CHECK(text.find("x:sr x:fg") != std::string::npos);
    CHECK(text.find("  -  ") != std::string::npos || text.find(" -") != std::string::npos);
}

TEST_CASE(frame_timing_format_and_header) {
    Assembler a;
    a.onFg(FgStamp{.start_ms = 0.0, .end_ms = 1.0, .gpu_ms = 1.247, .cpu_call_ms = 4.811, .multi_frame_index = 1});
    a.onFg(FgStamp{.start_ms = 2.0, .end_ms = 3.0, .gpu_ms = 1.5, .cpu_call_ms = 1.0, .multi_frame_index = 2});
    a.onFg(FgStamp{.start_ms = 4.0, .end_ms = 5.0, .gpu_ms = 1.6, .cpu_call_ms = 1.0, .multi_frame_index = 3});
    const auto rows = a.finish();
    const std::string line = formatRow(rows[0]);
    CHECK(line.find("         0") == 0);
    CHECK(line.find("5.000") != std::string::npos);  // fgw_ms 0..5
    CHECK(line.find("4.347") != std::string::npos);  // 1.247+1.5+1.6
    CHECK(line.find(" 3 ") != std::string::npos);    // n
    CHECK(line.find("6.811") != std::string::npos);  // fgc_ms 4.811+1+1
    CHECK(std::string(kColumnHeader).find("fgw_ms") != std::string::npos);
    CHECK(std::string(kColumnHeader).find("flags") != std::string::npos);
}
