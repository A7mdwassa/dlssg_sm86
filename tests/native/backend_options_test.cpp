#include "test_harness.h"

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "proxy/backend_options.h"
#include "proxy/ini_engines.h"

using namespace dlssg;
using namespace dlssg::proxy::backendOptions;

TEST_CASE(backend_options_fg_route_flags_match_binary) {
    // Tier 1 default: optimized kernels on, exact image patches on, lossy
    // image approximations off.
    FgRouteFlagInput in;
    in.optimized_tier = 1;
    CHECK_EQ(optimizedRouteFlags(in), bridge::kFlagOptimized);

    // Tier 0 requests the stock kernels and explicitly disables image patches.
    in.optimized_tier = 0;
    CHECK_EQ(optimizedRouteFlags(in), bridge::kFlagImagePatches);

    // Explicit ImagePatches=0 sets the disable bit; 1 clears it.
    in.optimized_tier = 1;
    in.image_patches = 0;
    CHECK_EQ(optimizedRouteFlags(in),
             bridge::kFlagOptimized | bridge::kFlagImagePatches);
    in.image_patches = 1;
    CHECK_EQ(optimizedRouteFlags(in), bridge::kFlagOptimized);

    // Tiers 2/3 arm the lossy ImageApprox rows by default; explicit 0 clears.
    in = {};
    in.optimized_tier = 2;
    CHECK_EQ(optimizedRouteFlags(in),
             bridge::kFlagOptimized | bridge::kFlagImageApprox);
    in.image_approx = 0;
    CHECK_EQ(optimizedRouteFlags(in), bridge::kFlagOptimized);
    in.optimized_tier = 1;
    in.image_approx = 1;
    CHECK_EQ(optimizedRouteFlags(in),
             bridge::kFlagOptimized | bridge::kFlagImageApprox);

    // Fusion-disable mask, CatmullRomWarp enable bit.
    in = {};
    in.optimized_tier = 1;
    in.disable_fusions = 5;
    in.catmull_rom_warp = 1;
    CHECK_EQ(optimizedRouteFlags(in),
             bridge::kFlagOptimized | (5u << 8) | bridge::kFlagCatmullRomWarp);
    in.catmull_rom_warp = 2;
    CHECK_EQ(optimizedRouteFlags(in),
             bridge::kFlagOptimized | (5u << 8) | bridge::kFlagCatmullRomWarp);

    // Preset bits pinned in route_flags: A=bit25, B=bit26, C=bits25|26.
    CHECK_EQ(presetRouteFlags('A'), 0x02000000u);
    CHECK_EQ(presetRouteFlags('B'), 0x04000000u);
    CHECK_EQ(presetRouteFlags('C'), 0x06000000u);
    CHECK_EQ(presetRouteFlags('Z'), 0u);
}

TEST_CASE(backend_options_sr_wire_structs_and_mapping) {
    CHECK_EQ(srWireMode(sr::Mode::Off), 0u);
    CHECK_EQ(srWireMode(sr::Mode::MInt8), 1u);
    CHECK_EQ(srWireMode(sr::Mode::LInt8), 2u);
    CHECK_EQ(srWireMode(sr::Mode::MFp16), 3u);
    CHECK_EQ(srWireMode(sr::Mode::LFp16), 4u);
    CHECK_EQ(srWireMode(sr::Mode::MPerf), 6u);
    CHECK_EQ(srWireMode(sr::Mode::LPerf), 7u);
    CHECK_EQ(srWireMode(sr::Mode::AutoInt8), 8u);
    CHECK_EQ(srWireMode(sr::Mode::AutoPerf), 9u);

    CHECK_EQ(srWireTierAction(sr::TierAction::Auto), 0u);
    CHECK_EQ(srWireTierAction(sr::TierAction::Native), 1u);
    CHECK_EQ(srWireTierAction(sr::TierAction::Off), 1u);
    CHECK_EQ(srWireTierAction(sr::TierAction::MInt8), 2u);
    CHECK_EQ(srWireTierAction(sr::TierAction::LInt8), 3u);
    CHECK_EQ(srWireTierAction(sr::TierAction::MPerf), 4u);
    CHECK_EQ(srWireTierAction(sr::TierAction::LPerf), 5u);
    CHECK_EQ(srWireTierAction(sr::TierAction::MFp16), 6u);
    CHECK_EQ(srWireTierAction(sr::TierAction::LFp16), 7u);

    CHECK_EQ(srKernelSetSmCode(sr::KernelSetSM::Auto), 0u);
    CHECK_EQ(srKernelSetSmCode(sr::KernelSetSM::Sm75), 75u);
    CHECK_EQ(srKernelSetSmCode(sr::KernelSetSM::Sm86), 86u);
    CHECK_EQ(srKernelSetSmCode(sr::KernelSetSM::Sm120), 120u);

    sr::Options opt;
    opt.mode = sr::Mode::AutoPerf;
    CHECK(!hasSrTierOverrides(opt));
    SrTiersOptions tiers = makeSrTiersOptions(opt);
    CHECK_EQ(tiers.size, 32u);
    CHECK_EQ(tiers.abi, 1u);
    for (uint32_t action : tiers.actions) CHECK_EQ(action, 0u);

    opt.tiers[3] = sr::TierAction::MPerf;
    opt.tiers[4] = sr::TierAction::LPerf;
    CHECK(hasSrTierOverrides(opt));
    tiers = makeSrTiersOptions(opt);
    CHECK_EQ(tiers.actions[0], 0u);
    CHECK_EQ(tiers.actions[3], 4u);
    CHECK_EQ(tiers.actions[4], 5u);

    opt.auxiliary = false;
    opt.kernel_image = sr::KernelImage::Cubin;
    opt.observe_frames = 3;
    opt.kernel_set_sm = sr::KernelSetSM::Sm86;
    const SrOptions wire = makeSrOptions(opt, L"C:\\pack\\sr_kernels.dll", L"C:\\ini\\dlssg_sm86.ini");
    CHECK_EQ(wire.size, 56u);
    CHECK_EQ(wire.abi, 2u);
    CHECK_EQ(wire.mode, 9u);
    CHECK_EQ(wire.reserved12, 0u);
    CHECK_EQ(wire.auxiliary, 0u);
    CHECK_EQ(wire.kernel_image, 2u);
    CHECK_EQ(wire.observe_frames, 3u);
    CHECK_EQ(wire.reserved28, 0u);
    CHECK(std::wstring_view(wire.kernel_set_path) == L"C:\\pack\\sr_kernels.dll");
    CHECK(std::wstring_view(wire.ini_path) == L"C:\\ini\\dlssg_sm86.ini");
    CHECK_EQ(wire.kernel_set_sm, 86u);
    CHECK_EQ(wire.reserved52, 0u);
}

TEST_CASE(backend_options_rr_xefg_fg_aux_and_install_structs) {
    rr::Options rr;
    rr.mode = rr::Mode::Performance;
    rr.kernel_image = rr::KernelImage::Cubin;
    rr.observe = 7;
    rr.observe_frames = 2;
    const RrOptions rrw = makeRrOptions(rr, L"C:\\ini.ini", L"C:\\pack\\rr_kernels.dll");
    CHECK_EQ(rrw.size, 48u);
    CHECK_EQ(rrw.abi, 2u);
    CHECK_EQ(rrw.mode, 2u);
    CHECK_EQ(rrw.reserved12, 0u);
    CHECK(std::wstring_view(rrw.ini_path) == L"C:\\ini.ini");
    CHECK(std::wstring_view(rrw.kernel_set_path) == L"C:\\pack\\rr_kernels.dll");
    CHECK_EQ(rrw.kernel_image, 2u);
    CHECK_EQ(rrw.observe_frames, 2u);
    CHECK_EQ(rrw.observe, 7u);
    CHECK_EQ(rrw.reserved44, 0u);

    const XefgOptions xw = makeXefgOptions(0x1410u, 1u, true);
    CHECK_EQ(xw.size, 32u);
    CHECK_EQ(xw.abi, 1u);
    CHECK_EQ(xw.requested, 1u);
    CHECK_EQ(xw.flow_resolution, 0x1410u);
    CHECK_EQ(xw.use_hudless, 1u);
    CHECK_EQ(xw.reserved20, 0u);
    CHECK_EQ(xw.reserved24, 18u);
    CHECK_EQ(xw.mode_performance, 1u);

    const ImageApproxOptions approx = makeImageApproxOptions(2, true, 0x31, true);
    CHECK_EQ(approx.size, 24u);
    CHECK_EQ(approx.abi, 1u);
    CHECK_EQ(approx.optimized_tier, 2u);
    CHECK_EQ(approx.mask, 0x31u);
    CHECK_EQ(approx.mask_present, 1u);
    CHECK_EQ(approx.fg_performance_mode, 1u);
    CHECK_EQ(sizeof(ImageApproxOptions), 24u);

    const DetailRestoreOptions d0 = makeDetailRestoreOptions(1, 0);
    CHECK_EQ(d0.size, 36u);
    CHECK_EQ(d0.abi, 1u);
    CHECK_EQ(d0.field8, 0u);
    CHECK_EQ(d0.catmull_rom_warp, 0u);
    CHECK_EQ(d0.field16, 500u);
    CHECK_EQ(d0.field20, 100u);
    CHECK_EQ(d0.field24, 900u);
    CHECK_EQ(d0.field28, 0u);
    CHECK_EQ(d0.optimized_tier, 1u);
    CHECK_EQ(makeDetailRestoreOptions(1, 1).catmull_rom_warp, 5u);
    CHECK_EQ(makeDetailRestoreOptions(1, 2).catmull_rom_warp, 9u);
    CHECK_EQ(sizeof(DetailRestoreOptions), 36u);

    DlssgModTuningOptions tuning = abi::defaultTuning();
    tuning.max_generated_frames = 4;
    tuning.log_level = 3;
    const FeatureInstallOptions inst = makeFeatureInstallOptions(
        L"C:\\log.txt", tuning, reinterpret_cast<void*>(0x1234), L"C:\\snippet.dll");
    CHECK_EQ(inst.size, 80u);
    CHECK_EQ(inst.abi, 1u);
    CHECK(std::wstring_view(inst.log_path) == L"C:\\log.txt");
    CHECK_EQ(inst.tuning.size, 44u);
    CHECK_EQ(inst.tuning.abi, 1u);
    CHECK_EQ(inst.tuning.max_generated_frames, 4u);
    CHECK_EQ(inst.tuning.log_level, 3u);
    CHECK_EQ(inst.reserved60, 0u);
    CHECK_EQ(inst.module, reinterpret_cast<void*>(0x1234));
    CHECK(std::wstring_view(inst.runtime_path) == L"C:\\snippet.dll");
    CHECK_EQ(sizeof(FeatureInstallOptions), 80u);
    CHECK_EQ(offsetof(FeatureInstallOptions, log_path), 8u);
    CHECK_EQ(offsetof(FeatureInstallOptions, tuning), 16u);
    CHECK_EQ(offsetof(FeatureInstallOptions, module), 64u);
    CHECK_EQ(offsetof(FeatureInstallOptions, runtime_path), 72u);

    // Wire layout offsets match the shipped backend validation.
    CHECK_EQ(offsetof(SrOptions, kernel_set_path), 32u);
    CHECK_EQ(offsetof(SrOptions, ini_path), 40u);
    CHECK_EQ(offsetof(SrOptions, kernel_set_sm), 48u);
    CHECK_EQ(offsetof(RrOptions, ini_path), 16u);
    CHECK_EQ(offsetof(RrOptions, kernel_set_path), 24u);
    CHECK_EQ(offsetof(RrOptions, kernel_image), 32u);
    CHECK_EQ(offsetof(RrOptions, observe_frames), 36u);
    CHECK_EQ(offsetof(RrOptions, observe), 40u);
    CHECK_EQ(sizeof(SrTiersOptions), 32u);
    CHECK_EQ(sizeof(SrOptions), 56u);
    CHECK_EQ(sizeof(RrOptions), 48u);
    CHECK_EQ(sizeof(XefgOptions), 32u);
}

TEST_CASE(backend_options_ini_mode_and_kernel_set_codes) {
    using namespace dlssg::ini;
    CHECK_EQ(flowResolutionCode(FlowResolution::Coarse), 0x410u);
    CHECK_EQ(flowResolutionCode(FlowResolution::Middle), 0x408u);
    CHECK_EQ(flowResolutionCode(FlowResolution::Fine), 0x208u);
    CHECK_EQ(flowResolutionCode(FlowResolution::CoarseAt4K), 0x1410u);
    CHECK_EQ(useHudlessCode(UseHudless::Off), 0u);
    CHECK_EQ(useHudlessCode(UseHudless::Strict), 1u);
    CHECK_EQ(useHudlessCode(UseHudless::Auto), 2u);

    CHECK_EQ(parsePerformanceMode("Quality"), PerformanceMode::Quality);
    CHECK_EQ(parsePerformanceMode(" performance "), PerformanceMode::Performance);
    CHECK(!parsePerformanceMode("fast").has_value());
}
