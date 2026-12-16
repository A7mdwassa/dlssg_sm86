#include "test_harness.h"

#include <array>
#include <string>
#include <vector>

#include "backend/fg/adapter_choice.h"
#include "backend/fg/asset_sources.h"
#include "backend/fg/jit_cache.h"
#include "backend/runtimes/310_9_x/backend_core.h"
#include "common/bridge.h"

using namespace dlssg::backend;

namespace {
InstallInput baseInput() {
    InstallInput in;
    in.actual_sm = 86;
    in.arch_code = 0x170;
    in.gpu_name = "NVIDIA GeForce RTX 3080";
    in.cuda_available = true;
    in.cuda_version = 13000;
    in.pack_found = true;
    in.pack_accepted = true;
    in.pack_has_cubin = true;
    in.pack_model = "310.9.16";
    in.pack_schema = "3";
    in.pack_manifest = "fg-pack";
    in.runtime_model = "310.9.16";
    in.max_generated_frames = 3;
    return in;
}
} // namespace

TEST_CASE(routing_decide_install_sm86_and_turing) {
    InstallInput in = baseInput();
    auto d = decideInstall(in);
    CHECK(d.ok);
    CHECK(d.active);
    CHECK(d.arch_bridge);
    CHECK(!d.newer_route);
    CHECK(!d.turing_host);
    CHECK_EQ(d.actual_sm, 86u);
    CHECK_EQ(d.target_sm, 86u);
    CHECK_EQ(d.image, dlssg::kernels::SelectedImage::CubinSm86);
    CHECK_EQ(d.kernel_pack_outcome, "accepted");
    CHECK(d.reason.empty());
    CHECK_EQ(d.arch_after_hook, 0x170u);

    in.actual_sm = 75;
    in.arch_code = 0x160;
    in.gpu_name = "NVIDIA GeForce RTX 2080 Ti";
    d = decideInstall(in);
    CHECK(d.ok);
    CHECK(d.turing_host);
    CHECK_EQ(d.target_sm, 75u);
    CHECK_EQ(d.image, dlssg::kernels::SelectedImage::CubinSm75);
    CHECK_EQ(d.arch_after_hook, 0x190u); // runtime told Ada on a Turing host

    // Pack only PTX -> Auto falls back to PTX without refusal.
    in.pack_has_cubin = false;
    d = decideInstall(in);
    CHECK(d.ok);
    CHECK_EQ(d.image, dlssg::kernels::SelectedImage::PtxSm75);
}

TEST_CASE(routing_decide_install_newer_gpus) {
    InstallInput in = baseInput();
    in.actual_sm = 89;
    in.arch_code = 0x190;
    in.gpu_name = "NVIDIA GeForce RTX 4090";
    auto d = decideInstall(in);
    CHECK(d.ok);
    CHECK(d.active);
    CHECK(d.newer_route);
    CHECK(!d.arch_bridge);
    CHECK_EQ(d.target_sm, 86u);
    CHECK_EQ(d.image, dlssg::kernels::SelectedImage::PtxSm86);

    in.actual_sm = 120;
    in.arch_code = 0x1b0;
    in.gpu_name = "NVIDIA GeForce RTX 5090";
    d = decideInstall(in);
    CHECK(d.ok);
    CHECK(d.newer_route);
    CHECK_EQ(d.image, dlssg::kernels::SelectedImage::PtxSm86);

    in.kernel_image_cubin = true;
    d = decideInstall(in);
    CHECK(!d.ok);
    CHECK_EQ(d.reason, "no_sm89_sm120_cubin");

    in.kernel_image_cubin = false;
    in.kernel_image_original = true;
    in.max_generated_frames = 3;
    d = decideInstall(in);
    CHECK(d.ok); // SM120 Original allowed
    CHECK_EQ(d.image, dlssg::kernels::SelectedImage::Original);
    CHECK_EQ(d.kernel_pack_outcome, "not_needed");

    in.actual_sm = 89;
    in.gpu_name = "NVIDIA GeForce RTX 4090";
    in.max_generated_frames = 3;
    d = decideInstall(in);
    CHECK(!d.ok);
    CHECK_EQ(d.reason, "max_generated_frames_unsupported:runtime_kernels");
    in.max_generated_frames = 1;
    d = decideInstall(in);
    CHECK(d.ok);
    CHECK_EQ(d.image, dlssg::kernels::SelectedImage::Original);
}

TEST_CASE(routing_decide_install_refusals) {
    InstallInput in = baseInput();
    in.cuda_version = 12090;
    auto d = decideInstall(in);
    CHECK(!d.ok);
    CHECK_EQ(d.reason, "driver_below_floor");

    in = baseInput();
    in.cuda_available = false;
    d = decideInstall(in);
    CHECK(!d.ok);
    CHECK_EQ(d.reason, "driver_below_floor");

    in = baseInput();
    in.kernel_image_original = true;
    in.kernel_image_ptx = true;
    d = decideInstall(in);
    CHECK(!d.ok);
    CHECK_EQ(d.reason, "kernel_image_requested_conflict");

    in = baseInput();
    in.actual_sm = 75;
    in.gpu_name = "NVIDIA GeForce RTX 2080 Ti";
    in.pin_target = true;
    d = decideInstall(in);
    CHECK(!d.ok);
    CHECK_EQ(d.reason, "GPU is below the selected kernel target");

    in = baseInput();
    in.actual_sm = 86;
    in.target_sm75 = true;
    d = decideInstall(in);
    CHECK(d.ok);
    CHECK_EQ(d.target_sm, 75u);
    CHECK_EQ(d.image, dlssg::kernels::SelectedImage::PtxSm75);

    in = baseInput();
    in.pack_found = false;
    d = decideInstall(in);
    CHECK(!d.ok);
    CHECK(!d.active);
    CHECK_EQ(d.kernel_pack_outcome, "missing");
    CHECK_EQ(d.reason, "kernel_pack_missing");

    in = baseInput();
    in.pack_accepted = false;
    in.pack_reason = "schema";
    d = decideInstall(in);
    CHECK(!d.ok);
    CHECK_EQ(d.kernel_pack_outcome, "rejected");
    CHECK_EQ(d.reason, "schema");

    in = baseInput();
    in.pack_model = "310.9";
    d = decideInstall(in);
    CHECK(!d.ok);
    CHECK_EQ(d.kernel_pack_outcome, "rejected");
    CHECK_EQ(d.reason, "model");

    in = baseInput();
    in.kernel_image_cubin = true;
    in.pack_has_cubin = false;
    d = decideInstall(in);
    CHECK(!d.ok);
    CHECK_EQ(d.reason, "pack_has_no_cubin");

    in = baseInput();
    in.actual_sm = 90;
    in.arch_code = 0x1b0;
    in.gpu_name = "NVIDIA RTX PRO 6000";
    d = decideInstall(in);
    CHECK(!d.ok);
    CHECK_EQ(d.reason, "not_rtx40_or_rtx50_architecture");

    // Forced SM86 route allows newer GPUs and refuses below SM86 when pinned
    // to SM86 through target flags.
    in = baseInput();
    in.actual_sm = 89;
    in.arch_code = 0x190;
    in.gpu_name = "NVIDIA GeForce RTX 4090";
    in.force_sm86_route = true;
    d = decideInstall(in);
    CHECK(d.ok);
    CHECK(d.arch_bridge);
    CHECK(!d.newer_route);
    CHECK_EQ(d.arch_after_hook, 0x170u);
}

TEST_CASE(routing_adapter_choice) {
    using namespace dlssg::fg;
    const std::vector<AdapterInfo> cards = {
        AdapterInfo{75, "RTX 2080 Ti", 1, 0},
        AdapterInfo{86, "RTX 3080", 2, 0},
        AdapterInfo{89, "RTX 4090", 3, 0},
    };
    const std::span<const AdapterInfo> span(cards);
    CHECK_EQ(chooseAdapterIndex(span, RouterMode::Auto), 1);
    CHECK_EQ(chooseAdapterIndex(span, RouterMode::Sm75), 0);
    CHECK_EQ(chooseAdapterIndex(span, RouterMode::Sm86), 1);
    CHECK_EQ(chooseAdapterIndex(span, RouterMode::Auto, false, 2), 2);

    const std::vector<AdapterInfo> only_turing = {cards[0]};
    CHECK_EQ(chooseAdapterIndex(only_turing, RouterMode::Auto), 0);
    CHECK_EQ(chooseAdapterIndex(only_turing, RouterMode::Sm86), -1);
    CHECK_EQ(chooseAdapterIndex(only_turing, RouterMode::Auto, true), -1);
    const std::vector<AdapterInfo> only_ada = {cards[2]};
    CHECK_EQ(chooseAdapterIndex(only_ada, RouterMode::Auto), 0);
    CHECK_EQ(chooseAdapterIndex(only_ada, RouterMode::Sm75), -1);
    CHECK_EQ(chooseAdapterIndex(only_ada, RouterMode::Auto, true), 0);
    const std::vector<AdapterInfo> empty;
    CHECK_EQ(chooseAdapterIndex(empty, RouterMode::Auto), -1);

    using namespace dlssg::bridge;
    CHECK_EQ(routerFromFlags(kFlagTargetSm75 | kFlagPinTarget, kFlagTargetSm75,
                             kFlagPinTarget),
             RouterMode::Sm75);
    CHECK_EQ(routerFromFlags(kFlagPinTarget, kFlagTargetSm75, kFlagPinTarget),
             RouterMode::Sm86);
    CHECK_EQ(routerFromFlags(0, kFlagTargetSm75, kFlagPinTarget), RouterMode::Auto);
}

TEST_CASE(routing_asset_paths) {
    using namespace dlssg::fg;
    CHECK(isAbsolutePath("C:\\Games\\X\\dlssg_sm86.ini"));
    CHECK(isAbsolutePath("\\\\server\\share\\file"));
    CHECK(!isAbsolutePath("dlssg_sm86\\kernels\\fg_kernels.dll"));
    CHECK_EQ(joinPath("C:\\Games\\X\\", "dlssg_sm86\\b.dll"), "C:\\Games\\X\\dlssg_sm86\\b.dll");
    CHECK_EQ(joinPath("C:\\Games\\X", "C:\\Other\\b.dll"), "C:\\Other\\b.dll");
    CHECK(isSafePath("dlssg_sm86\\kernels\\fg_kernels.dll"));
    CHECK(isSafePath("dlssg_sm86/sr/set_sm_86/file.bin"));
    CHECK(!isSafePath("..\\outside.dll"));
    CHECK(!isSafePath("a\\..\\b"));
    CHECK(!isSafePath(std::string_view("a\\b\0c", 5)));
    CHECK(!isSafePath("C:\\outside", false));
}

TEST_CASE(routing_jit_cache) {
    using namespace dlssg::jit;
    std::string sha(64, 'a');
    CacheKey key{sha, 89, 61074};
    CHECK(isHexSha256(sha));
    CHECK(!isHexSha256("AAA"));
    CHECK(!isHexSha256(std::string(64, 'A')));
    const std::string k = makeKey(key);
    CHECK(k.find(sha) != std::string::npos);
    CHECK(k.find("sm89") != std::string::npos);
    CHECK(k.find("61074") != std::string::npos);
    CHECK_EQ(fileName(key), k + ".cubin");
    CHECK_EQ(directoryFor("C:\\Games\\X\\"), "C:\\Games\\X\\dlssg_sm86\\jit");
    CHECK(enabledForSm(89));
    CHECK(!enabledForSm(100));
    CHECK(!enabledForSm(120));

    std::array<uint8_t, 64> elf{};
    elf[0] = 0x7f; elf[1] = 'E'; elf[2] = 'L'; elf[3] = 'F';
    elf[4] = 2; elf[5] = 1;
    elf[18] = 190; elf[19] = 0;
    CHECK_EQ(validateCubinElf(elf), CacheFileCheck::Ok);
    std::array<uint8_t, 10> tiny{};
    CHECK_EQ(validateCubinElf(tiny), CacheFileCheck::Truncated);
    auto bad = elf;
    bad[0] = 0;
    CHECK_EQ(validateCubinElf(bad), CacheFileCheck::NotElf);
    bad = elf;
    bad[4] = 1;
    CHECK_EQ(validateCubinElf(bad), CacheFileCheck::WrongClass);
    bad = elf;
    bad[5] = 2;
    CHECK_EQ(validateCubinElf(bad), CacheFileCheck::WrongEndian);
    bad = elf;
    bad[18] = 62;
    CHECK_EQ(validateCubinElf(bad), CacheFileCheck::WrongMachine);
}
