#include "test_harness.h"

#include <array>
#include <cstdint>
#include <cstring>

#include "common/bridge.h"
#include "common/mod_api.h"

TEST_CASE(backend_export_options_validation) {
    struct CrashOptions { uint32_t size = 12; uint32_t abi = 1; uint32_t enabled = 1; };
    CrashOptions crash;
    CHECK_EQ(DlssgMod_ConfigureCrashRecord(&crash), 0);
    crash.size = 11;
    CHECK_EQ(DlssgMod_ConfigureCrashRecord(&crash), -2);

    std::array<uint32_t, 8> tiers = {32, 1, 0, 1, 2, 3, 4, 5};
    CHECK_EQ(DlssgMod_ConfigureSrTiers(tiers.data()), 0);
    tiers[7] = 8;
    CHECK_EQ(DlssgMod_ConfigureSrTiers(tiers.data()), -3);
    tiers[1] = 2;
    CHECK_EQ(DlssgMod_ConfigureSrTiers(tiers.data()), -1);

    std::array<uint32_t, 14> sr{};
    sr[0] = 56; sr[1] = 2;
    CHECK_EQ(DlssgMod_ConfigureSr(sr.data()), 0);
    sr[1] = 1;
    CHECK_EQ(DlssgMod_ConfigureSr(sr.data()), -1);

    std::array<uint32_t, 12> rr{};
    rr[0] = 48; rr[1] = 2;
    CHECK_EQ(DlssgMod_ConfigureRr(rr.data()), 0);
    rr[0] = 47;
    CHECK_EQ(DlssgMod_ConfigureRr(rr.data()), -1);

    alignas(8) std::array<uint8_t, 96> overlay{};
    *reinterpret_cast<uint32_t*>(overlay.data()) = 36;
    *reinterpret_cast<uint32_t*>(overlay.data() + 4) = 1;
    CHECK_EQ(DlssgMod_ConfigureDebugOverlay(overlay.data()), 0);
    CHECK_EQ(DlssgMod_ConfigureDebugOverlay(overlay.data() + 8), -1);

    std::array<uint32_t, 5> approx = {20, 1, 0x3, 0, 1};
    CHECK_EQ(DlssgMod_ConfigureImageApprox(approx.data()), 0);
    approx[0] = 21;
    CHECK_EQ(DlssgMod_ConfigureImageApprox(approx.data()), -2);

    std::array<uint32_t, 8> xefg = {28, 1, 0, 0, 0, 0, 0, 0};
    CHECK_EQ(DlssgMod_ConfigureXefg(xefg.data()), 0);
    xefg[0] = 32;
    CHECK_EQ(DlssgMod_ConfigureXefg(xefg.data()), 0);
    xefg[1] = 2;
    CHECK_EQ(DlssgMod_ConfigureXefg(xefg.data()), -2);

    std::array<uint8_t, 80> timing{};
    *reinterpret_cast<uint32_t*>(timing.data()) = 80;
    *reinterpret_cast<uint32_t*>(timing.data() + 4) = 1;
    *reinterpret_cast<void**>(timing.data() + 8) = reinterpret_cast<void*>(0x10);
    *reinterpret_cast<uint32_t*>(timing.data() + 24) = 44;
    *reinterpret_cast<uint32_t*>(timing.data() + 28) = 1;
    CHECK_EQ(DlssgMod_InstallFrameTiming(timing.data()), 0);
    *reinterpret_cast<void**>(timing.data() + 8) = nullptr;
    CHECK_EQ(DlssgMod_InstallFrameTiming(timing.data()), -1);

    std::array<uint8_t, 64> capture_sr{};
    *reinterpret_cast<uint32_t*>(capture_sr.data()) = 64;
    *reinterpret_cast<uint32_t*>(capture_sr.data() + 4) = 1;
    *reinterpret_cast<uint32_t*>(capture_sr.data() + 16) = 44;
    *reinterpret_cast<uint32_t*>(capture_sr.data() + 20) = 1;
    CHECK_EQ(DlssgMod_InstallCaptureSr(capture_sr.data()), 0);
    *reinterpret_cast<uint32_t*>(capture_sr.data() + 20) = 2;
    CHECK_EQ(DlssgMod_InstallCaptureSr(capture_sr.data()), -1);

    std::array<uint8_t, 80> install80{};
    *reinterpret_cast<uint32_t*>(install80.data()) = 80;
    *reinterpret_cast<uint32_t*>(install80.data() + 4) = 1;
    CHECK_EQ(DlssgMod_InstallSr(install80.data()), 0);
    CHECK_EQ(DlssgMod_InstallRr(install80.data()), 0);

    std::array<uint8_t, 104> stats{};
    *reinterpret_cast<uint32_t*>(stats.data()) = 104;
    CHECK_EQ(SM86Bridge_GetStats(stats.data()), 0);
    CHECK_EQ(*reinterpret_cast<uint32_t*>(stats.data()), 104u);
    CHECK_EQ(*reinterpret_cast<uint64_t*>(stats.data() + 88), 0u);
    *reinterpret_cast<uint32_t*>(stats.data()) = 100;
    CHECK_EQ(SM86Bridge_GetStats(stats.data()), -1);

    CHECK_EQ(SM86Bridge_ProbeRequirements(nullptr, nullptr, nullptr),
             static_cast<int32_t>(0xbad00005u));
    uint32_t flags = 99, status = 99;
    const int32_t probe = SM86Bridge_ProbeRequirements(reinterpret_cast<void*>(0x1), &flags, &status);
    CHECK(probe == 1 || probe == static_cast<int32_t>(0xbad00002u));
}
