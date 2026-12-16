#include "test_harness.h"

#include <string>

#include "backend/diag/capture.h"
#include "backend/diag/crash_record.h"
#include "backend/diag/cuda_driver.h"
#include "backend/diag/debug_hud.h"
#include "backend/diag/diag_events.h"
#include "backend/diag/drs_probe.h"
#include "backend/diag/frame_timing.h"
#include "backend/diag/kernel_fatal.h"
#include "backend/diag/marker.h"
#include "backend/diag/mfg_probe.h"
#include "backend/diag/probe.h"

using namespace dlssg::diag;

namespace {
HudSnapshot sampleHud() {
    HudSnapshot s;
    s.rr_active = true;
    s.rr_mode = dlssg::rr::Mode::Performance;
    s.rr_ms = 11.7;
    s.has_rr_ms = true;
    s.sr.active = true;
    s.sr.kind = SrBadgeKind::Accelerated;
    s.sr.action = dlssg::sr::TierAction::MPerf;
    s.sr.tier = dlssg::sr::Tier::Performance;
    s.sr.ms = 1.7;
    s.sr.has_ms = true;
    s.fg_active = true;
    s.fg_engine = FgEngine::Dlss;
    s.fg_ms = 1.7;
    s.has_fg_ms = true;
    s.generated_frames = 3;
    return s;
}
} // namespace

TEST_CASE(diag_hud_badge_formatting_and_colors) {
    HudSnapshot s = sampleHud();
    auto bad = rrBadge(s);
    CHECK_EQ(bad.text, "RR:PERF 11.7MS");
    CHECK_EQ(bad.color, BadgeColor::Green);

    s.rr_official = true;
    s.rr_ms = 16.6;
    bad = rrBadge(s);
    CHECK_EQ(bad.text, "RR:ORIG 16.6MS");
    CHECK_EQ(bad.color, BadgeColor::Orange);

    bad = srBadge(s.sr);
    CHECK_EQ(bad.text, "SR:M-PERF[P] 1.7MS");
    CHECK_EQ(bad.color, BadgeColor::Cyan);

    SrDisplay sr;
    sr.active = true;
    sr.kind = SrBadgeKind::Accelerated;
    sr.action = dlssg::sr::TierAction::LInt8;
    sr.tier = dlssg::sr::Tier::UltraPerformance;
    sr.ms = 2.9;
    sr.has_ms = true;
    bad = srBadge(sr);
    CHECK_EQ(bad.text, "SR:L-INT8[UP] 2.9MS");

    sr.kind = SrBadgeKind::Official;
    sr.action = dlssg::sr::TierAction::MFp16;
    sr.preset = 'M';
    sr.tier = dlssg::sr::Tier::Performance;
    sr.ms = 3.3;
    bad = srBadge(sr);
    CHECK_EQ(bad.text, "SR:ORIG M[P] 3.3MS");
    CHECK_EQ(bad.color, BadgeColor::Orange);

    sr.kind = SrBadgeKind::Native;
    sr.preset = 'K';
    sr.tier = dlssg::sr::Tier::Quality;
    bad = srBadge(sr);
    CHECK_EQ(bad.text, "SR:NAT K[Q]");
    CHECK_EQ(bad.color, BadgeColor::Gray);

    sr.active = false;
    CHECK_EQ(srBadge(sr).text, "SR:OFF");
    s.rr_active = false;
    CHECK_EQ(rrBadge(s).text, "RR:OFF");
}

TEST_CASE(diag_hud_row1_and_latching) {
    HudSnapshot s = sampleHud();
    auto line = row1Text(s);
    CHECK(line.has_value());
    CHECK_EQ(*line, "DL  1.7MS [RL] [G1] [G2] [G3]");

    s.fg_engine = FgEngine::Xess;
    s.fg_ms = 2.3;
    s.generated_frames = 2;
    line = row1Text(s);
    CHECK_EQ(*line, "XE  2.3MS [RL] [G1] [G2]");

    s.has_fg_ms = false;
    line = row1Text(s);
    CHECK_EQ(*line, "XE   --MS [RL] [G1] [G2]");

    s.fg_active = false;
    CHECK(!row1Text(s).has_value());

    s = sampleHud();
    HudLatch latch;
    CHECK(!latch.latched());
    latch.beginGroup(s);
    CHECK(latch.latched());
    CHECK_EQ(latch.latchedGeneratedFrames(), 3u);
    const auto real = latch.rows();
    CHECK_EQ(real.row0.size(), 2u);
    CHECK_EQ(real.row0[0].text, "RR:PERF 11.7MS");
    CHECK_EQ(real.row0[1].text, "SR:M-PERF[P] 1.7MS");
    CHECK(real.row1.has_value());
    CHECK_EQ(*real.row1, "DL  1.7MS [RL] [G1] [G2] [G3]");
    CHECK_EQ(real.cadence.active, CadenceState::Active::Real);
    const auto gen1 = latch.setCadence(CadenceState{CadenceState::Active::Generated, 1});
    CHECK_EQ(gen1.row0[0].text, real.row0[0].text);
    CHECK_EQ(gen1.row0[1].text, real.row0[1].text);
    CHECK_EQ(*gen1.row1, *real.row1);
    CHECK_EQ(gen1.cadence.active, CadenceState::Active::Generated);
    CHECK_EQ(gen1.cadence.generated_index, 1u);
    const auto gen3 = latch.setCadence(CadenceState{CadenceState::Active::Generated, 3});
    CHECK_EQ(gen3.cadence.generated_index, 3u);
    CHECK_EQ(*gen3.row1, *real.row1);
}

TEST_CASE(diag_official_toggle_frame_boundary) {
    OfficialToggle toggle;
    CHECK(!toggle.official());
    CHECK(!toggle.pending());
    CHECK(!toggle.applyAtFrameBoundary().has_value());
    toggle.press();
    CHECK(toggle.pending());
    auto first = toggle.applyAtFrameBoundary();
    CHECK(first.has_value());
    CHECK_EQ(*first, true);
    CHECK(toggle.official());
    CHECK(!toggle.pending());
    CHECK(!toggle.applyAtFrameBoundary().has_value());
    toggle.press();
    toggle.press();
    auto second = toggle.applyAtFrameBoundary();
    CHECK(second.has_value());
    CHECK_EQ(*second, false);
    CHECK(!toggle.official());
}

TEST_CASE(diag_marker_geometry_and_text) {
    MarkerConfig cfg;
    CHECK(!cfg.enabled);
    CHECK(!markerRect(cfg).has_value());
    cfg.enabled = true;
    auto rect = markerRect(cfg);
    CHECK(rect.has_value());
    CHECK_EQ(rect->x, 8u);
    CHECK_EQ(rect->y, 8u);
    CHECK_EQ(rect->width, 72u);  // 24 * default scale 3
    CHECK_EQ(rect->height, 27u);
    cfg.scale = 1;
    rect = markerRect(cfg);
    CHECK_EQ(rect->width, 24u);
    CHECK_EQ(rect->height, 9u);
    cfg.scale = 0;
    CHECK(!markerRect(cfg).has_value());
    cfg.scale = 9;
    CHECK(!markerRect(cfg).has_value());
    cfg.scale = 2;
    cfg.y = 65536;
    CHECK(!markerRect(cfg).has_value());

    CHECK_EQ(markerText(1, 3), "FG 1/3");
    MarkerConfig ok;
    ok.enabled = true;
    CHECK(shouldDrawMarker(ok, false, false, 2, 3));
    CHECK(!shouldDrawMarker(ok, true, false, 1, 3));
    CHECK(!shouldDrawMarker(ok, false, true, 1, 3));
    CHECK(!shouldDrawMarker(ok, false, false, 0, 3));
    CHECK(!shouldDrawMarker(ok, false, false, 4, 3));
}

TEST_CASE(diag_crash_record_and_module_roles) {
    CHECK_EQ(exceptionName(0xc0000005u), "access_violation");
    CHECK_EQ(exceptionName(0xc00000fdu), "stack_overflow");
    CHECK_EQ(exceptionName(0xc000001du), "illegal_instruction");
    CHECK_EQ(exceptionName(0xc0000094u), "integer_divide_by_zero");
    CHECK_EQ(exceptionName(0x80000003u), "breakpoint");
    CHECK_EQ(exceptionName(0xc0000374u), "heap_corruption");
    CHECK_EQ(exceptionName(0xe06d7363u), "cpp_exception");
    CHECK_EQ(exceptionName(kKernelFatalExceptionCode), "dlssg_kernel_fatal");
    CHECK_EQ(exceptionName(0x12345678u), "unknown");

    CHECK_EQ(classifyModule("C:\\Games\\X\\dlssg_sm86\\backend\\sm86_backend.dll"), ModuleRole::Backend);
    CHECK_EQ(classifyModule("C:\\Games\\X\\version.dll"), ModuleRole::Proxy);
    CHECK_EQ(classifyModule("C:\\Games\\X\\winmm.dll"), ModuleRole::Proxy);
    CHECK_EQ(classifyModule("C:\\Windows\\System32\\nvngx_dlssg.dll"), ModuleRole::Runtime);
    CHECK_EQ(classifyModule("C:\\Games\\X\\game.exe"), ModuleRole::Other);
    CHECK_EQ(classifyModule(""), ModuleRole::Unknown);
    CHECK(isOurModule(ModuleRole::Backend));
    CHECK(isOurModule(ModuleRole::Proxy));
    CHECK(!isOurModule(ModuleRole::Runtime));
    CHECK_EQ(moduleRoleName(ModuleRole::Runtime), "runtime");

    CrashRecord rec;
    rec.code = 0xc0000005u;
    rec.thread = 1234;
    rec.address = 0x7ff612345678ULL;
    rec.module_offset = 0x5678;
    rec.module = "C:\\Games\\X\\dlssg_sm86\\backend\\sm86_backend.dll";
    rec.access = "read";
    rec.target = 0x10;
    rec.role = classifyModule(rec.module);
    rec.ours = isOurModule(rec.role);
    rec.chained = true;
    const std::string json = crashRecordJson(rec);
    CHECK(json.find("\"event\":\"fg_gate_crash\"") != std::string::npos);
    CHECK(json.find("\"name\":\"access_violation\"") != std::string::npos);
    CHECK(json.find("\"role\":\"backend\"") != std::string::npos);
    CHECK(json.find("\"ours\":true") != std::string::npos);
    CHECK(json.find("\"access\":\"read\"") != std::string::npos);
    CHECK(json.find("\"chained\":true") != std::string::npos);
    CHECK(json.find("sm86_backend.dll") != std::string::npos);
}

TEST_CASE(diag_kernel_fatal_and_driver_floor) {
    CHECK_EQ(kKernelFatalExceptionCode, 0xE0D55001u);
    CHECK_EQ(fatalKindName(FatalKind::Kernel), "kernel");
    CHECK_EQ(fatalKindName(FatalKind::CuEntryMismatch), "cu_entry_mismatch");
    CHECK_EQ(fatalModuleName(false), "fg_kernel_fatal");
    CHECK_EQ(fatalModuleName(true), "sr_kernel_fatal");
    CHECK_EQ(kCudaFloor, 13000u);
    CHECK(driverMeetsFloor(13000));
    CHECK(driverMeetsFloor(13050));
    CHECK(!driverMeetsFloor(12999));
    DriverInfo info{12990, 58000, true};
    CHECK(!driverInfoMeetsFloor(info));
    info.cuda_version = 13000;
    CHECK(driverInfoMeetsFloor(info));
}

TEST_CASE(diag_drs_and_mfg_probes) {
    DrsProbe drs;
    drs.record(kDrsRuntimeFrameLimitKey, std::nullopt, kDrsSettingNotFound, "application");
    CHECK(!drs.runtimeLimitPresent());
    CHECK(isDrsNotFound(drs.values()[0]));
    drs.clear();
    drs.record(kDrsRuntimeFrameLimitKey, 2, 0, "current_global");
    drs.record(kDrsPluginRequestedFramesKey, 0, 0, "application");
    CHECK(drs.runtimeLimitPresent());
    CHECK_EQ(*drs.runtimeFrameLimit(), 2);
    CHECK_EQ(*drs.pluginRequestedFrames(), 0);
    CHECK_EQ(kDrsRuntimeFrameLimitKey, 0x104C9A99u);
    CHECK_EQ(kDrsPresetOverrideKey, 0x10E41DF1u);

    MfgProbe off(MfgTraceLevel::Off);
    off.recordSet("DLSSG.MultiFrameCount", 0x20, 3, "game.exe");
    CHECK(off.events().empty());
    CHECK(!off.traceEnabled());
    MfgProbe on(MfgTraceLevel::Changes);
    on.recordSet("DLSSG.MultiFrameCount", 0x20, 3, "game.exe", 11);
    on.recordGet("DLSSG.MultiFrameCount", 0x58, 3, "nvngx_dlssg.dll", 11);
    CHECK_EQ(on.events().size(), 2u);
    CHECK_EQ(on.setCount(), 1u);
    CHECK_EQ(on.getCount(), 1u);
    CHECK_EQ(on.events()[0].value, 3u);
}

TEST_CASE(diag_probe_catalog_and_events) {
    const auto stats = probeCatalogStats();
    CHECK(stats.count > 30u);
    CHECK(!stats.has_duplicates);
    CHECK(stats.subrect_count >= 8u);
    CHECK(isKnownParam("DLSSG.Backbuffer"));
    CHECK(isKnownParam("DLSSG.OutputInterpolatedSubrect"));
    CHECK(!isKnownParam("DLSSG.NotAParam"));

    CHECK(hasDiagEvent("fg_gate_crash"));
    CHECK(hasDiagEvent("frame_timing_install"));
    CHECK(hasDiagEvent("debug_toggle_official"));
    CHECK(hasDiagEvent("capture_requested"));
    CHECK(hasDiagEvent("kernel_pack"));
    CHECK(!hasDiagEvent("not_an_event"));
    CHECK(sizeof(kDiagEvents) / sizeof(kDiagEvents[0]) > 50u);
}

TEST_CASE(diag_frame_timing_options_and_text) {
    TimingOptions opts;
    CHECK(!validateTimingOptions(opts).has_value());
    opts.evaluate_every = 0;
    CHECK_EQ(*validateTimingOptions(opts), "evaluate_every_out_of_range");
    opts.evaluate_every = 1000001;
    CHECK(validateTimingOptions(opts).has_value());
    opts.evaluate_every = 120;
    opts.log_level = 4;
    CHECK_EQ(*validateTimingOptions(opts), "log_level_out_of_range");

    CHECK(shouldLogEvaluate(0, 120, 2));
    CHECK(!shouldLogEvaluate(1, 120, 2));
    CHECK(shouldLogEvaluate(120, 120, 2));
    CHECK(shouldLogEvaluate(5, 120, 3));
    CHECK(!shouldLogEvaluate(12, 120, 3));
    CHECK(!shouldLogEvaluate(0, 1, 0));

    const std::string header = frameTimingSessionHeader(
        22288, "sm86_scene.exe", "2026-10-21T18:58:09.203Z", "NVIDIA GeForce RTX 3070",
        "D:\\Games\\Example\\dlssg_sm86.ini", 1000000000, "direct");
    CHECK(header.find("# ==== session  pid 22288  exe sm86_scene.exe") != std::string::npos);
    CHECK(header.find("# ini D:\\Games\\Example\\dlssg_sm86.ini") != std::string::npos);
    CHECK(header.find("1000000000 Hz, direct list") != std::string::npos);
    CHECK(header.find("fgw_ms") != std::string::npos);
    CHECK_EQ(frameTimingContextLine(0, "fg x4 1920x1080 route ours"),
             "# context from frame 0: fg x4 1920x1080 route ours\n");
    const std::string end = frameTimingEndLine(30, 0, 0, false, 90, 0, 0, 0, 4275, 0, 0);
    CHECK(end.find("# end  frames 30  late 0  lost 0  capped no") == 0);
    CHECK(end.find("fg_launches_in_bracket 4275") != std::string::npos);
}

TEST_CASE(diag_capture_start_and_planes) {
    using namespace dlssg::capture;
    Options opts;
    CHECK(validateFgOptions(opts).valid); // evaluates == 0 means capture off
    opts.evaluates = 100;
    CHECK(validateFgOptions(opts).valid);
    CHECK_EQ(validateFgOptions(opts).reason, "");

    // Default start_on_reset=1: immediate Evaluate is not enough; Reset or a
    // newly created feature starts it.
    auto st = decideStart(opts, StartInputs{});
    CHECK(!st.start);
    CHECK(st.waiting);
    CHECK_EQ(st.reason, "waiting_for_reset");
    st = decideStart(opts, StartInputs{false, true, false, 0});
    CHECK(st.start);
    CHECK_EQ(st.reason, "reset");
    st = decideStart(opts, StartInputs{true, false, false, 0});
    CHECK(st.start);
    CHECK_EQ(st.reason, "new_feature");

    // start_on_reset=2 ignores Reset.
    opts.start_on_reset = 2;
    st = decideStart(opts, StartInputs{false, true, false, 0});
    CHECK(!st.start);
    CHECK(st.waiting);
    st = decideStart(opts, StartInputs{true, false, false, 0});
    CHECK(st.start);

    // start_on_reset=0 starts immediately when armed.
    opts.start_on_reset = 0;
    st = decideStart(opts, StartInputs{});
    CHECK(st.start);
    CHECK_EQ(st.reason, "immediate");

    // Key gate and timeout.
    opts.start_key = 0x78;
    st = decideStart(opts, StartInputs{false, false, false, 10});
    CHECK(!st.start);
    CHECK_EQ(st.reason, "waiting_for_key");
    st = decideStart(opts, StartInputs{false, false, true, 10});
    CHECK(st.start);
    st = decideStart(opts, StartInputs{false, false, true, 180000});
    CHECK(!st.start);
    CHECK(st.timed_out);
    CHECK_EQ(st.reason, "start_timeout");
    CHECK_EQ(startModeName(0), "immediate");
    CHECK_EQ(startModeName(2), "new_feature");

    // Bounds
    opts.evaluates = 100001;
    CHECK(!validateFgOptions(opts).valid);
    opts.evaluates = 100;
    opts.skip = 100000001;
    CHECK(!validateFgOptions(opts).valid);
    opts.skip = 0;
    opts.start_on_reset = 3;
    CHECK(!validateFgOptions(opts).valid);

    CHECK_EQ(fgManifestInfo(false).schema, kFgManifestSchema);
    CHECK_EQ(fgManifestInfo(false).feature_id, 11u);
    CHECK_EQ(fgManifestInfo(true).schema, kRrManifestSchema);
    CHECK_EQ(fgManifestInfo(true).feature_id, 13u);
    CHECK(fgManifestInfo(true).rr);
    CHECK_EQ(srManifestInfo().schema, kSrManifestSchema);
    CHECK_EQ(rrManifestInfo().schema, kRrManifestSchema);

    // Plane classification order matches docs/CAPTURE.md.
    CHECK_EQ(classifyPlane(true, 1, false, false, false, 3), PlaneKind::Buffer);
    CHECK_EQ(classifyPlane(false, 4, false, false, false, 3), PlaneKind::SkipMsaa);
    CHECK_EQ(classifyPlane(false, 1, true, false, false, 3), PlaneKind::SkipSubsampledVideo);
    CHECK_EQ(classifyPlane(false, 1, false, false, false, 4), PlaneKind::UnsupportedDimension);
    CHECK_EQ(classifyPlane(false, 1, false, true, false, 3), PlaneKind::TypelessIntermediate);
    CHECK_EQ(classifyPlane(false, 1, false, false, true, 3), PlaneKind::DepthMultiPlane);
    CHECK_EQ(classifyPlane(false, 1, false, false, false, 3), PlaneKind::Texture);
}

TEST_CASE(diag_capture_sr_options) {
    using namespace dlssg::capture;
    SrOptions opts;
    CHECK(validateSrOptions(opts).valid);
    CHECK_EQ(validateSrOptions(opts).effective_max_gb, 0u);

    opts.frames = 100;
    auto v = validateSrOptions(opts);
    CHECK(v.valid);
    CHECK(!v.max_gb_defaulted);

    opts.stride = 2;
    opts.start_on_create = true;
    v = validateSrOptions(opts);
    CHECK(v.valid);
    CHECK(v.start_on_create_forced_off);
    opts.stride = 1;
    v = validateSrOptions(opts);
    CHECK(!v.start_on_create_forced_off);
    opts.start_on_create = false;

    opts.bursts = 0;
    opts.max_gb = 0;
    v = validateSrOptions(opts);
    CHECK(v.valid);
    CHECK(v.max_gb_defaulted);
    CHECK_EQ(v.effective_max_gb, 8u);
    opts.max_gb = 5;
    v = validateSrOptions(opts);
    CHECK(!v.max_gb_defaulted);
    CHECK_EQ(v.effective_max_gb, 5u);

    opts.stride = 0;
    CHECK(!validateSrOptions(opts).valid);
    opts.stride = 1;
    opts.bursts = 5000;
    CHECK(!validateSrOptions(opts).valid);
    opts.bursts = 1;
    opts.max_gb = 5000;
    CHECK(!validateSrOptions(opts).valid);
    opts.max_gb = 0;
    opts.start_key = 0xff;
    CHECK(!validateSrOptions(opts).valid);
}
