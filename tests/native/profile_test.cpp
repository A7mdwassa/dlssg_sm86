#include "test_harness.h"

#include <cstddef>
#include <cstring>
#include <string>

#include "backend/runtimes/310_9_x/backend_core.h"
#include "backend/runtimes/310_9_x/profile.h"
#include "common/mod_api.h"

TEST_CASE(profile_table_layout_and_values) {
    using namespace dlssg::profile;
    using dlssg::backend::profileCompatibleWithPack;
    CHECK_EQ(sizeof(RuntimeProfile), 0xD8u);
    CHECK_EQ(offsetof(RuntimeProfile, sha256), 0x00u);
    CHECK_EQ(offsetof(RuntimeProfile, version), 0x08u);
    CHECK_EQ(offsetof(RuntimeProfile, version_code), 0x10u);
    CHECK_EQ(offsetof(RuntimeProfile, size_of_image), 0x14u);
    CHECK_EQ(offsetof(RuntimeProfile, rva_minimum_arch), 0x4cu);
    CHECK_EQ(offsetof(RuntimeProfile, rva_populate), 0x58u);
    CHECK_EQ(offsetof(RuntimeProfile, max_generated_frames), 0x60u);
    CHECK_EQ(offsetof(RuntimeProfile, drs_limit_key), 0x68u);
    CHECK_EQ(offsetof(RuntimeProfile, rva_uir_param), 0x80u);
    CHECK_EQ(offsetof(RuntimeProfile, rva_preset_select), 0x84u);
    CHECK_EQ(offsetof(RuntimeProfile, rva_get_sm), 0xa0u);

    CHECK_EQ(std::string_view(kProfile310916.version), "310.9.16.0");
    CHECK_EQ(kProfile310916.version_code, 0x01360910u);
    CHECK_EQ(kProfile310916.size_of_image, 0x00744000u);
    CHECK_EQ(kProfile310916.rva_minimum_arch, 0x13fc0u);
    CHECK_EQ(kProfile310916.rva_populate, 0x166d0u);
    CHECK_EQ(kProfile310916.max_generated_frames, 5u);
    CHECK_EQ(kProfile310916.drs_limit_key, 0x104c9a99u);
    CHECK_EQ(kProfile310916.rva_uir_param, 0x342b0u);
    CHECK_EQ(kProfile310916.rva_preset_select, 0x344f0u);
    CHECK_EQ(kProfile310916.rva_get_sm, 0x1b7d0u);
    CHECK_EQ(kProfile310916.dword_00c8, 0x64u);
    CHECK(profileConsistent(kProfile310916));

    CHECK_EQ(std::string_view(kProfile3109.version), "310.9.1.0");
    CHECK_EQ(kProfile3109.version_code, 0x01360901u);
    CHECK_EQ(kProfile3109.size_of_image, 0x00737000u);
    CHECK_EQ(kProfile3109.rva_minimum_arch, 0x13eb0u);
    CHECK_EQ(kProfile3109.rva_populate, 0x165d0u);
    CHECK_EQ(kProfile3109.rva_uir_param, 0x33e80u);
    CHECK_EQ(kProfile3109.rva_preset_select, 0x340e0u);
    CHECK_EQ(kProfile3109.rva_get_sm, 0x1b6c0u);
    CHECK(profileConsistent(kProfile3109));

    const auto* found = profileForSha256(dlssg::runtime::kDefaultRuntimeSha256);
    CHECK(found == &kProfile310916);
    CHECK(profileForSha256("not-a-sha") == nullptr);
    CHECK(profileForSha256(dlssg::runtime::kDlssg3109.sha256) == &kProfile3109);
    CHECK(profileForSha256("0000000000000000000000000000000000000000000000000000000000000000") == nullptr);

    auto broken = kProfile310916;
    broken.rva_populate = 0;
    CHECK(!profileConsistent(broken));
    broken = kProfile310916;
    broken.max_generated_frames = 3;
    CHECK(!profileConsistent(broken));
    CHECK(profileCompatibleWithPack(kProfile310916, "310.9.16", "310.9.16"));
    CHECK(!profileCompatibleWithPack(kProfile310916, "310.9", "310.9.16"));
}

TEST_CASE(backend_export_get_info_pending_and_installed) {
    using namespace dlssg::backend;
    resetState(state());

    DlssgModBackendInfo info{};
    info.size = 72;
    info.abi = 1;
    CHECK_EQ(DlssgMod_GetInfo(&info), 0u);
    CHECK_EQ(info.max_generated_frames, 5u);
    CHECK_EQ(std::string_view(info.id), "dlssg-310.9.16-d3d12-sm86");
    CHECK_EQ(std::string_view(info.runtime_sha256),
             "cadee1aa6db3907babdc3285da2aebc4553d92b89c38ba3eae8abd8bba1bea72");
    CHECK_EQ(std::string_view(info.runtime_version), "pending");
    CHECK_EQ(info.kernel_pack_found, 0u);
    CHECK(info.kernel_pack_model == nullptr);
    CHECK(info.kernel_pack_schema == nullptr);
    CHECK(info.kernel_pack_manifest == nullptr);
    CHECK_EQ(DlssgMod_TuringHost(), 0);

    DlssgModBackendInfo bad{};
    bad.size = 71;
    bad.abi = 1;
    CHECK_EQ(DlssgMod_GetInfo(&bad), 0xFFFFFFFFu);
    bad.size = 72;
    bad.abi = 2;
    CHECK_EQ(DlssgMod_GetInfo(&bad), 0xFFFFFFFFu);
    CHECK_EQ(DlssgMod_GetInfo(nullptr), 0xFFFFFFFFu);

    InstallInput input;
    input.actual_sm = 86;
    input.arch_code = 0x170;
    input.gpu_name = "NVIDIA GeForce RTX 3080";
    input.pack_found = true;
    input.pack_accepted = true;
    input.pack_has_cubin = true;
    input.pack_model = "310.9.16";
    input.pack_schema = "3";
    input.pack_manifest = "fg-310.9.16";
    input.runtime_version = "310.9.16.0";
    const auto decision = decideInstall(input);
    CHECK(decision.ok);
    CHECK(decision.active);
    CHECK_EQ(decision.image, dlssg::kernels::SelectedImage::CubinSm86);
    applyInstallDecision(state(), decision, input);

    DlssgModBackendInfo installed{};
    installed.size = 72;
    installed.abi = 1;
    CHECK_EQ(DlssgMod_GetInfo(&installed), 0u);
    CHECK_EQ(std::string_view(installed.runtime_version), "310.9.16.0");
    CHECK_EQ(installed.kernel_pack_found, 1u);
    CHECK_EQ(installed.kernel_pack_outcome, 1u);
    CHECK_EQ(std::string_view(installed.kernel_pack_model), "310.9.16");
    CHECK_EQ(std::string_view(installed.kernel_pack_schema), "3");
    CHECK_EQ(std::string_view(installed.kernel_pack_manifest), "fg-310.9.16");
    resetState(state());
}

TEST_CASE(backend_install_export_validates_abi) {
    DlssgModOptions options = dlssg::abi::defaultOptions();
    CHECK_EQ(DlssgMod_Install(nullptr), -1);
    CHECK_EQ(DlssgMod_Install(&options), -1); // module null
    options.module = reinterpret_cast<void*>(0x1);
    // Valid ABI reaches the hardware-dependent install and fails closed on
    // this GPU-less host.
    CHECK_EQ(DlssgMod_Install(&options), -1);
    options.tuning.abi = 2;
    CHECK_EQ(DlssgMod_Install(&options), -1);
}
