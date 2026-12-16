#include "test_harness.h"

#include <cstddef>
#include <cstring>

#include "common/mod_api.h"
#include "common/bridge.h"
#include "common/frame_limits.h"
#include "common/runtime_identity.h"

TEST_CASE(common_mod_backend_info_layout) {
    CHECK_EQ(sizeof(DlssgModBackendInfo), 72u);
    CHECK_EQ(offsetof(DlssgModBackendInfo, size), 0u);
    CHECK_EQ(offsetof(DlssgModBackendInfo, abi), 4u);
    CHECK_EQ(offsetof(DlssgModBackendInfo, max_generated_frames), 8u);
    CHECK_EQ(offsetof(DlssgModBackendInfo, id), 16u);
    CHECK_EQ(offsetof(DlssgModBackendInfo, runtime_sha256), 24u);
    CHECK_EQ(offsetof(DlssgModBackendInfo, runtime_version), 32u);
    CHECK_EQ(offsetof(DlssgModBackendInfo, kernel_pack_found), 40u);
    CHECK_EQ(offsetof(DlssgModBackendInfo, kernel_pack_outcome), 44u);
    CHECK_EQ(offsetof(DlssgModBackendInfo, kernel_pack_model), 48u);
    CHECK_EQ(offsetof(DlssgModBackendInfo, kernel_pack_schema), 56u);
    CHECK_EQ(offsetof(DlssgModBackendInfo, kernel_pack_manifest), 64u);
}

TEST_CASE(common_mod_options_layout_and_defaults) {
    CHECK_EQ(sizeof(DlssgModTuningOptions), 44u);
    CHECK_EQ(sizeof(DlssgModOptions), 80u);
    CHECK_EQ(offsetof(DlssgModOptions, module), 8u);
    CHECK_EQ(offsetof(DlssgModOptions, route_flags), 16u);
    CHECK_EQ(offsetof(DlssgModOptions, log_path), 24u);
    CHECK_EQ(offsetof(DlssgModOptions, tuning), 32u);

    const auto options = dlssg::abi::defaultOptions();
    CHECK_EQ(options.size, 80u);
    CHECK_EQ(options.abi, 1u);
    CHECK_EQ(options.tuning.size, 44u);
    CHECK_EQ(options.tuning.abi, 1u);
    CHECK_EQ(options.tuning.max_generated_frames, 3u);
    CHECK_EQ(options.tuning.log_level, 2u);
    CHECK_EQ(options.tuning.log_to_file, 1u);
    CHECK_EQ(options.tuning.evaluate_every, 120u);
    CHECK_EQ(options.tuning.marker_x, 8u);
    CHECK_EQ(options.tuning.marker_y, 8u);
    CHECK_EQ(options.tuning.marker_scale, 3u);
    // Binary default is 3 (sub_1800136F0 and parser fallback); prose says 2.
    const auto tuning = dlssg::abi::defaultTuning();
    CHECK_EQ(tuning.marker_scale, 3u);
}

TEST_CASE(common_handshake_validation) {
    DlssgModBackendInfo info{};
    info.size = 72;
    info.abi = 1;
    CHECK(dlssg::abi::handshakeValid(info));
    info.size = 71;
    CHECK(!dlssg::abi::handshakeValid(info));
    info.size = 72;
    info.abi = 2;
    CHECK(!dlssg::abi::handshakeValid(info));
}

TEST_CASE(common_bridge_stats_layout_and_flags) {
    using namespace dlssg::bridge;
    CHECK_EQ(sizeof(SM86BridgeStats), 104u);
    CHECK_EQ(offsetof(SM86BridgeStats, realCopiesSkipped), 88u);
    CHECK_EQ(kFlagForceSm86Route, 1u);
    CHECK_EQ(kFlagSimulateAmpere, 2u);
    CHECK_EQ(kFlagKernelImagePtx, 0x10u);
    CHECK_EQ(kFlagKernelImageCubin, 0x20u);
    CHECK_EQ(kFlagOptimized, 0x40u);
    CHECK_EQ(kFlagImagePatches, 0x40000u);
    CHECK_EQ(kFlagTargetSm75, 0x200000u);
    CHECK_EQ(kFlagNoTuringHost, 0x400000u);
    CHECK_EQ(kFlagPinTarget, 0x800000u);
    CHECK_EQ(kFlagKernelImageOriginal, 0x1000000u);
    CHECK_EQ(kFlagRetiredSkipRealCopy, 0x8000000u);
    CHECK_EQ(kFlagRetiredSm75Family, 0x20000000u);
    CHECK_EQ(kFlagImageApprox, 0x40000000u);
    CHECK_EQ(kFusionAll, 63u);
    SM86BridgeStats stats{};
    stats.size = kStatsSize;
    CHECK_EQ(stats.realCopiesSkipped, 0u);
    CHECK_EQ(stats.turingHostOverrides, 0u);
}

TEST_CASE(common_frame_limits) {
    using namespace dlssg::limits;
    CHECK_EQ(kMaxGeneratedFrames, 5u);
    CHECK_EQ(kMaxXefgGeneratedFrames, 3u);
    CHECK_EQ(ceilingFor(Engine::Dlss), 5u);
    CHECK_EQ(ceilingFor(Engine::Xess), 3u);
    CHECK(generatedFramesSupported(Engine::Dlss, 5));
    CHECK(!generatedFramesSupported(Engine::Dlss, 6));
    CHECK(generatedFramesSupported(Engine::Xess, 3));
    CHECK(!generatedFramesSupported(Engine::Xess, 4));
}

TEST_CASE(common_runtime_identity) {
    using namespace dlssg::runtime;
    CHECK_EQ(kDlssg310916.version, "310.9.16.0");
    CHECK_EQ(kDlssg310916.max_generated_frames, 5u);
    CHECK_EQ(kDlssg310916.size, 7506544u);
    CHECK_EQ(kDlssg310916.sha256,
             "cadee1aa6db3907babdc3285da2aebc4553d92b89c38ba3eae8abd8bba1bea72");
    CHECK(isValidSha256Hex(kDefaultRuntimeSha256));
    const auto found = findBySha256(kDlssg3109.sha256);
    CHECK(found.has_value());
    CHECK_EQ(found->version, "310.9.1.0");
    CHECK(!findBySha256("deadbeef").has_value());
    CHECK(!isValidSha256Hex("CADE"));
    CHECK(!isValidSha256Hex(std::string(64, 'A')));
}
