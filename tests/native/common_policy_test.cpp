#include "test_harness.h"

#include "common/device_class.h"
#include "common/device_sm.h"
#include "common/kernel_selection.h"
#include "common/plugin_identity.h"
#include "common/rr_gate.h"
#include "common/rr_options.h"
#include "common/spoof_policy.h"
#include "common/sr_gate.h"
#include "common/sr_options.h"

TEST_CASE(device_sm_and_class) {
    using namespace dlssg::sm;
    using namespace dlssg::device;
    CHECK_EQ(code(8, 6), 86u);
    CHECK(isRtxName("NVIDIA GeForce RTX 3080 Ti"));
    CHECK(isRtxName("rtx 2080 Ti"));
    CHECK(!isRtxName("NVIDIA GeForce GTX 1660"));
    CHECK_EQ(classify(86, "NVIDIA GeForce RTX 3080"), GpuClass::RtxAmpere);
    CHECK_EQ(classify(75, "NVIDIA GeForce RTX 2080 Ti"), GpuClass::RtxTuring);
    CHECK_EQ(classify(75, "NVIDIA T400"), GpuClass::NonRtx);
    CHECK_EQ(classify(89, "NVIDIA GeForce RTX 4090"), GpuClass::RtxOther);
    CHECK(onSrDeviceList(86, "RTX 3070"));
    CHECK(!onSrDeviceList(89, "RTX 4090"));
    CHECK(onNewerGpuRoute(89, "RTX 4090"));
    CHECK(onNewerGpuRoute(120, "RTX 5090"));
    CHECK(isBlackwellPhysical(100));
    CHECK(!isBlackwellPhysical(99));
    CHECK(driverMeetsFloor(13000));
    CHECK(!driverMeetsFloor(12090));
}

TEST_CASE(kernel_family_choice) {
    using namespace dlssg::kernels;
    const auto turing = choose(75);
    CHECK_EQ(turing.target_sm, 75u);
    CHECK_EQ(turing.family, Family::Sm75);
    CHECK(turing.cubin_available);
    CHECK_EQ(std::string_view(turing.name), "sm75");

    const auto ampere = choose(86);
    CHECK_EQ(ampere.target_sm, 86u);
    CHECK_EQ(ampere.family, Family::Sm86);
    CHECK(ampere.cubin_available);
    CHECK_EQ(std::string_view(ampere.name), "sm86");

    const auto ada = choose(89);
    CHECK_EQ(ada.target_sm, 86u);
    CHECK_EQ(ada.family, Family::Sm86);
    CHECK(!ada.cubin_available);
    CHECK_EQ(std::string_view(ada.name), "sm86");

    const auto blackwell = choose(120);
    CHECK(!blackwell.cubin_available);
    CHECK_EQ(blackwell.target_sm, 86u);

    CHECK_EQ(targetSmFor(75, false, false), 75u);
    CHECK_EQ(targetSmFor(86, false, false), 86u);
    CHECK_EQ(targetSmFor(120, false, false), 86u);
    CHECK_EQ(targetSmFor(120, false, true), 75u);
    CHECK_EQ(targetSmFor(120, true, false), 86u);
    CHECK_EQ(targetSmFor(120, true, true), 75u);

    CHECK(cubinCacheUsable(89));
    CHECK(!cubinCacheUsable(100));
    CHECK(!cubinCacheUsable(120));
}

TEST_CASE(kernel_image_selection) {
    using namespace dlssg::kernels;

    auto r = select(RequestedImage::Auto, 86, 86, true, true);
    CHECK(r.ok);
    CHECK_EQ(r.image, SelectedImage::CubinSm86);
    CHECK_EQ(imageName(r.image), "cubin_sm86");

    r = select(RequestedImage::Auto, 86, 86, true, false);
    CHECK(r.ok);
    CHECK_EQ(r.image, SelectedImage::PtxSm86);
    CHECK_EQ(imageName(r.image), "ptx_sm86");

    r = select(RequestedImage::Auto, 75, 75, true, true);
    CHECK_EQ(r.image, SelectedImage::CubinSm75);

    r = select(RequestedImage::Auto, 89, 86, true, true);
    CHECK_EQ(r.image, SelectedImage::PtxSm86);
    CHECK_EQ(imageName(r.image), "ptx_sm86");

    r = select(RequestedImage::Auto, 120, 86, true, true);
    CHECK_EQ(r.image, SelectedImage::PtxSm86);

    r = select(RequestedImage::Ptx, 86, 86, true, true);
    CHECK_EQ(r.image, SelectedImage::PtxSm86);

    r = select(RequestedImage::Cubin, 89, 86, true, true);
    CHECK(!r.ok);
    CHECK_EQ(r.reason, "no_sm89_sm120_cubin");

    r = select(RequestedImage::Cubin, 120, 86, true, true);
    CHECK(!r.ok);
    CHECK_EQ(r.reason, "no_sm89_sm120_cubin");

    r = select(RequestedImage::Cubin, 86, 86, true, false);
    CHECK(!r.ok);
    CHECK_EQ(r.reason, "pack_has_no_cubin");

    r = select(RequestedImage::Cubin, 86, 75, true, true);
    CHECK(!r.ok);
    CHECK_EQ(r.reason, "target_mismatch");

    r = select(RequestedImage::Original, 86, 86, true, true);
    CHECK(r.ok);
    CHECK_EQ(r.image, SelectedImage::Original);

    r = select(RequestedImage::Auto, 86, 86, false, true);
    CHECK_EQ(r.image, SelectedImage::Original);

    r = select(RequestedImage::Auto, 86, 86, true, true);
    CHECK(isCubin(r.image));
    CHECK(!isPtx(r.image));
    CHECK(!isCubin(select(RequestedImage::Ptx, 86, 86, true, true).image));
    CHECK(isPtx(select(RequestedImage::Ptx, 86, 86, true, true).image));

    const auto parsed = parseImageRequest("Cubin");
    CHECK(parsed.valid);
    CHECK(parsed.explicit_request);
    CHECK_EQ(parsed.image, RequestedImage::Cubin);
    CHECK(!parseImageRequest("bogus").valid);
    CHECK_EQ(parseImageRequest("Original").image, RequestedImage::Original);
}

TEST_CASE(spoof_exclusions) {
    using namespace dlssg::spoof;
    CHECK(isExcludedModule("C:\\Windows\\System32\\_nvngx.dll"));
    CHECK(isExcludedModule("C:\\Windows\\System32\\nvngx_dlssg.dll"));
    CHECK(isExcludedModule("C:\\Windows\\System32\\nvapi64.dll"));
    CHECK(isExcludedModule("C:\\Games\\X\\dlssg_sm86\\backend\\sm86_backend.dll"));
    CHECK(isExcludedModule("C:\\Windows\\System32\\DriverStore\\FileRepository\\nv_dispi.inf_amd64_x\\nvwgf2umx.dll"));
    CHECK(isExcludedModule("C:\\ProgramData\\NVIDIA\\NGX\\models\\dlss\\versions\\1\\files\\160_E658700.bin"));
    CHECK(!isExcludedModule("C:\\ProgramData\\NVIDIA\\NGX\\models\\sl_dlss_g_0\\sl.dlss_g.dll"));
    CHECK(!isExcludedModule("C:\\ProgramData\\NVIDIA\\NGX\\models\\sl_dlss_g_0\\plugin.bin"));
    CHECK(!isExcludedModule("C:\\Games\\X\\sl.dlss_g.dll"));
    CHECK(!isExcludedModule("C:\\Games\\X\\game.exe"));
    CHECK(isExcludedModule("C:\\Games\\X\\160_E658700.bin"));
    CHECK(!isExcludedModule("C:\\Games\\X\\game_nvngx_helper.exe"));
}

TEST_CASE(spoof_arch_and_peek) {
    using namespace dlssg::spoof;
    Policy default_policy; // Auto default (Turing -> Blackwell, Ampere -> Ada), matching 0.4.3-bugfix2
    CHECK_EQ(reportedArch(0x160, default_policy), 0x1b0u);
    CHECK_EQ(reportedArch(0x170, default_policy), 0x190u);
    CHECK_EQ(reportedArch(0x190, default_policy), 0x190u);
    CHECK_EQ(reportedArch(0x1b0, default_policy), 0x1b0u);

    Policy auto_policy = default_policy;
    auto_policy.value = ArchSpoofValue::Auto;
    CHECK_EQ(reportedArch(0x160, auto_policy), 0x1b0u); // Turing -> Blackwell
    CHECK_EQ(reportedArch(0x170, auto_policy), 0x190u); // Ampere -> Ada
    CHECK_EQ(reportedArch(0x190, auto_policy), 0x190u); // Ada unchanged
    CHECK_EQ(reportedArch(0x1b0, auto_policy), 0x1b0u);

    Policy p = default_policy;
    p.value = ArchSpoofValue::Blackwell;
    CHECK_EQ(reportedArch(0x170, p), 0x1b0u);
    p.value = ArchSpoofValue::Ada;
    CHECK_EQ(reportedArch(0x160, p), 0x190u);
    p.install = false;
    CHECK_EQ(reportedArch(0x160, p), 0x160u);

    uint32_t out = 0;
    Policy ap;
    CHECK(applySpoofForCaller(0x170, "C:\\Games\\Game\\sl.dlss_g.dll", ap, out));
    CHECK_EQ(out, 0x190u);
    ap.value = ArchSpoofValue::Blackwell;
    CHECK(applySpoofForCaller(0x170, "C:\\Games\\Game\\sl.dlss_g.dll", ap, out));
    CHECK_EQ(out, 0x1b0u);
    ap.value = ArchSpoofValue::Auto;
    CHECK(applySpoofForCaller(0x170, "C:\\Games\\Game\\sl.dlss_g.dll", ap, out));
    CHECK_EQ(out, 0x190u);
    CHECK(!applySpoofForCaller(0x170, "C:\\Windows\\System32\\nvapi64.dll", ap, out));
    CHECK_EQ(out, 0x170u);
    CHECK(!applySpoofForCaller(0x180, "C:\\Games\\Game\\sl.dlss_g.dll", ap, out));
    CHECK_EQ(out, 0x180u);

    auto peek = parsePeek("1", "", "");
    CHECK(peek.enabled);
    CHECK(peek.install_spoof);
    CHECK(!peek.explicit_spoof_key);
    CHECK_EQ(peek.value, ArchSpoofValue::Auto);
    CHECK(!peek.explicit_value_key);
    const auto policy = policyFromPeek(peek);
    CHECK(policy.automatic);
    CHECK(!releaseRecords(policy, false, true));
    CHECK(!releaseRecords(policy, true, false));
    CHECK(releaseRecords(policy, true, true));
    CHECK_EQ(parsePeek("1", "1", "auto").value, ArchSpoofValue::Auto);

    peek = parsePeek("0", "1", "0x1b0");
    CHECK(!peek.enabled);
    CHECK(peek.install_spoof);
    CHECK(peek.explicit_spoof_key);
    CHECK_EQ(peek.value, ArchSpoofValue::Blackwell);
    CHECK(peek.explicit_value_key);
    CHECK(peekMatchesParsed(peek, false, true, ArchSpoofValue::Blackwell));
    CHECK(!peekMatchesParsed(peek, true, true, ArchSpoofValue::Blackwell));

    peek = parsePeek("1", "0", "garbage");
    CHECK(!peek.install_spoof);
    CHECK(peek.explicit_spoof_key);
    CHECK_EQ(peek.value, ArchSpoofValue::Auto);
    CHECK(!peek.explicit_value_key);
    CHECK(releaseRecords(policyFromPeek(parsePeek("1", "1", "ada")), false, false));

    CHECK_EQ(parseArchSpoofValueStrict("0x190"), ArchSpoofValue::Ada);
    CHECK_EQ(parseArchSpoofValueStrict("blackwell"), ArchSpoofValue::Blackwell);
    CHECK(!parseArchSpoofValueStrict("nonsense").has_value());
    CHECK_EQ(parseFlagStrict("1"), true);
    CHECK_EQ(parseFlagStrict("0"), false);
    CHECK(!parseFlagStrict("2").has_value());
}

TEST_CASE(sr_mode_schedule_and_mixing) {
    using namespace dlssg::sr;
    CHECK_EQ(parseMode("Off"), Mode::Off);
    CHECK_EQ(parseMode("Auto-INT8"), Mode::AutoInt8);
    CHECK_EQ(parseMode("auto-perf"), Mode::AutoPerf);
    CHECK_EQ(parseMode("M-PERF"), Mode::MPerf);
    CHECK(!parseMode("On").has_value());

    CHECK(isAcceleratedAction(effectiveAction(Options{Mode::AutoInt8}, Tier::Performance)));
    CHECK_EQ(effectiveAction(Options{Mode::AutoInt8}, Tier::Performance), TierAction::MInt8);
    CHECK_EQ(effectiveAction(Options{Mode::AutoInt8}, Tier::UltraPerformance), TierAction::LInt8);
    CHECK_EQ(effectiveAction(Options{Mode::AutoInt8}, Tier::Dlaa), TierAction::Native);
    CHECK_EQ(effectiveAction(Options{Mode::AutoInt8}, Tier::Quality), TierAction::Native);
    CHECK_EQ(effectiveAction(Options{Mode::AutoInt8}, Tier::Balanced), TierAction::Native);
    CHECK_EQ(effectiveAction(Options{Mode::AutoInt8}, Tier::UltraQuality), TierAction::Native);

    CHECK_EQ(effectiveAction(Options{Mode::AutoPerf}, Tier::Performance), TierAction::MPerf);
    CHECK_EQ(effectiveAction(Options{Mode::AutoPerf}, Tier::UltraPerformance), TierAction::LPerf);
    CHECK_EQ(effectiveAction(Options{Mode::AutoPerf}, Tier::Quality), TierAction::Native);

    Options forced;
    forced.mode = Mode::MInt8;
    CHECK_EQ(effectiveAction(forced, Tier::Quality), TierAction::MInt8);
    CHECK(usesAcceleratedKernels(forced));
    CHECK(!wantsPerfSet(forced));

    Options fp16;
    fp16.mode = Mode::LFp16;
    CHECK(!usesAcceleratedKernels(fp16));
    CHECK(isFp16Mode(fp16.mode));

    Options mixed;
    mixed.mode = Mode::AutoInt8;
    mixed.tiers[tierIndex(Tier::Balanced)] = TierAction::MPerf;
    const auto reason = validate(mixed);
    CHECK(reason.has_value());
    CHECK_EQ(*reason, "mixed_int8_and_perf_tiers");

    Options valid_mix;
    valid_mix.mode = Mode::AutoPerf;
    valid_mix.tiers[tierIndex(Tier::Balanced)] = TierAction::MInt8;
    CHECK(validate(valid_mix).has_value()); // M-INT8 + M/L-PERF still mixed
    valid_mix.tiers[tierIndex(Tier::Balanced)] = TierAction::MFp16;
    CHECK(!validate(valid_mix).has_value()); // FP16 mixes freely
    valid_mix.tiers[tierIndex(Tier::Balanced)] = TierAction::Native;
    CHECK(!validate(valid_mix).has_value());
    valid_mix.tiers[tierIndex(Tier::Quality)] = TierAction::LInt8;
    CHECK_EQ(*validate(valid_mix), "mixed_int8_and_perf_tiers");

    Options tiers_override;
    tiers_override.mode = Mode::AutoInt8;
    tiers_override.tiers[tierIndex(Tier::Quality)] = TierAction::LPerf;
    CHECK_EQ(*validate(tiers_override), "mixed_int8_and_perf_tiers");

    Options observe_bad;
    observe_bad.mode = Mode::AutoInt8;
    observe_bad.observe_frames = 65;
    CHECK_EQ(*validate(observe_bad), "observe_frames_range");

    Options off;
    CHECK(!validate(off).has_value());
    CHECK(!usesAcceleratedKernels(off));
    CHECK(!modeEnabled(off.mode));

    Options ptx;
    ptx.mode = Mode::AutoInt8;
    ptx.kernel_image = KernelImage::Ptx;
    CHECK(!cubinFirst(ptx.kernel_image));
    CHECK(forcedPtx(ptx));
    ptx.kernel_set_sm = KernelSetSM::Sm75;
    CHECK_EQ(selectionSm(ptx, 86), 75u);
    CHECK_EQ(parseKernelSetSm("120"), KernelSetSM::Sm120);
    CHECK(!parseKernelSetSm("999").has_value());
    CHECK_EQ(parseKernelImage("Cubin"), KernelImage::Cubin);
    CHECK(!parseKernelImage("cubin_sm86").has_value());
}

TEST_CASE(rr_modes_and_validation) {
    using namespace dlssg::rr;
    CHECK_EQ(parseMode(""), Mode::Off);
    CHECK_EQ(parseMode("Off"), Mode::Off);
    CHECK_EQ(parseMode("Mixed"), Mode::Mixed);
    CHECK_EQ(parseMode("Performance"), Mode::Performance);
    CHECK(!parseMode("Fast").has_value());
    CHECK_EQ(parseKernelImage("PTX"), KernelImage::Ptx);
    CHECK(!parseKernelImage("Original").has_value());

    Options o;
    o.mode = Mode::Performance;
    CHECK(!validate(o).has_value());
    CHECK(wantsPerfSet(o.mode));
    CHECK(cubinPreferred(KernelImage::Auto));
    CHECK(cubinPreferred(KernelImage::Cubin));
    CHECK(!cubinPreferred(KernelImage::Ptx));

    o.observe = 4097;
    CHECK_EQ(*validate(o), "observe_range");
    o.observe = 0;
    o.observe_frames = 0;
    CHECK_EQ(*validate(o), "observe_frames_range");
    o.observe_frames = 65;
    CHECK_EQ(*validate(o), "observe_frames_range");
    o.mode = Mode::Off;
    o.observe = 99999;
    CHECK(!validate(o).has_value());
}

TEST_CASE(sr_and_rr_gates) {
    using namespace dlssg::gates;
    SrGateInput sr;
    CHECK_EQ(srGate(sr).reason, "disabled");
    sr.mode_enabled = true;
    CHECK_EQ(srGate(sr).reason, "no_device");
    sr.cuda_available = true;
    CHECK_EQ(srGate(sr).reason, "driver_below_floor");
    sr.driver_floor_ok = true;
    CHECK_EQ(srGate(sr).reason, "device_not_rtx");
    sr.device_name = "NVIDIA GeForce GTX 1660";
    CHECK_EQ(srGate(sr).reason, "device_not_rtx");
    sr.device_name = "NVIDIA GeForce RTX 4090";
    sr.sm = 89;
    CHECK_EQ(srGate(sr).reason, "device_not_supported");
    sr.device_name = "NVIDIA GeForce RTX 3080";
    sr.sm = 86;
    CHECK_EQ(srGate(sr).reason, "no_kernel_set");
    sr.pack_found = true;
    CHECK_EQ(srGate(sr).reason, "pack_rejected");
    sr.pack_valid = true;
    CHECK_EQ(srGate(sr).reason, "no_set_for_this_device");
    sr.pack_has_device_set = true;
    CHECK(srGate(sr).allowed);
    CHECK(srGate(sr).reason.empty());

    RrGateInput rr;
    CHECK_EQ(rrGate(rr).reason, "disabled");
    rr.mode_enabled = true;
    rr.cuda_available = true;
    rr.driver_floor_ok = true;
    rr.device_name = "NVIDIA GeForce RTX 3080";
    rr.sm = 86;
    rr.pack_found = true;
    rr.pack_valid = true;
    CHECK_EQ(rrGate(rr).reason, "no_mixed_set_for_this_device");
    rr.pack_has_mixed_set_for_device = true;
    CHECK(rrGate(rr).allowed);
    rr.sm = 89;
    CHECK_EQ(rrGate(rr).reason, "device_not_supported");
    rr.sm = 86;
    rr.device_name = "NVIDIA T400";
    CHECK_EQ(rrGate(rr).reason, "device_not_rtx");

    CHECK(srDeviceGateAtCreate(false, false).allowed);
    CHECK(!srDeviceGateAtCreate(true, false).allowed);
    CHECK_EQ(srDeviceGateAtCreate(true, false).reason, "device_not_on_list");
}

TEST_CASE(plugin_identity_names) {
    using namespace dlssg::plugins;
    CHECK_EQ(classifyModuleName("C:\\Games\\X\\OptiScaler.dll"), FgModKind::OptiScaler);
    CHECK_EQ(classifyModuleName("rtx_encore.dll"), FgModKind::RtxEncore);
    CHECK_EQ(classifyModuleName("dlssg-to-fsr3.dll"), FgModKind::DlssgToFsr3);
    CHECK_EQ(classifyModuleName("mfg-unlocker.dll"), FgModKind::MfgUnlock);
    CHECK(!classifyModuleName("game.exe").has_value());
    CHECK_EQ(kindName(FgModKind::SecondBackend), "second_backend");
    CHECK(isNvidiaNgxModule("nvngx_dlssg.dll"));
    CHECK(isNvidiaNgxModule("_nvngx.dll"));
    CHECK(!isNvidiaNgxModule("nvapi64.dll"));
}
