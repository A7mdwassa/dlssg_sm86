#include "test_harness.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "proxy/loader/nvapi_cu_bridge_policy.h"

using namespace dlssg::proxy::nvapi_bridge;

namespace {

std::vector<uint8_t> makeFatbin(uint32_t elfArch, uint32_t ptxArch) {
    std::vector<uint8_t> out(16, 0);
    const uint32_t magic = 0xBA55ED50u;
    const uint16_t ver = 1;
    const uint16_t hdrSize = 16;
    std::memcpy(&out[0], &magic, 4);
    std::memcpy(&out[4], &ver, 2);
    std::memcpy(&out[6], &hdrSize, 2);
    auto appendEntry = [&](uint16_t kind, uint32_t arch, const std::vector<uint8_t>& payload) {
        const size_t base = out.size();
        const uint32_t hsz = 64;
        const uint64_t padded = (payload.size() + 7u) & ~uint64_t(7u);
        const uint32_t real = static_cast<uint32_t>(payload.size());
        out.resize(base + hsz + static_cast<size_t>(padded), 0);
        std::memcpy(&out[base + 0], &kind, 2);
        std::memcpy(&out[base + 4], &hsz, 4);
        std::memcpy(&out[base + 8], &padded, 8);
        std::memcpy(&out[base + 16], &real, 4);
        std::memcpy(&out[base + 28], &arch, 4);
        std::memcpy(&out[base + hsz], payload.data(), payload.size());
    };
    appendEntry(2, elfArch, {0x7f, 'E', 'L', 'F', 2, 1, 1, 0});
    const std::string ptxText = ".version 8.5\n.target sm_" + std::to_string(ptxArch) +
                                "\n.address_size 64\n";
    appendEntry(1, ptxArch, std::vector<uint8_t>(ptxText.begin(), ptxText.end()));
    const uint64_t bodySize = out.size() - 16;
    std::memcpy(&out[8], &bodySize, 8);
    return out;
}

std::vector<uint8_t> makeCubin(uint32_t sm, const std::string& kernel,
                               const std::vector<uint8_t>& textCode,
                               const std::vector<uint8_t>& c2Data,
                               uint64_t c0Size, uint64_t sharedBytes) {
    const std::string sText = ".text." + kernel;
    const std::string sC2 = ".nv.constant2." + kernel;
    const std::string sC0 = ".nv.constant0." + kernel;
    const std::string sShared = ".nv.shared." + kernel;
    const std::string sShstr = ".shstrtab";
    std::string strtab(1, '\0');
    auto addStr = [&](const std::string& s) -> uint32_t {
        const uint32_t idx = static_cast<uint32_t>(strtab.size());
        strtab += s;
        strtab.push_back('\0');
        return idx;
    };
    const uint32_t nText = addStr(sText);
    const uint32_t nC2 = addStr(sC2);
    const uint32_t nC0 = addStr(sC0);
    const uint32_t nShared = addStr(sShared);
    const uint32_t nShstr = addStr(sShstr);
    const uint64_t phoff = 64;
    const uint16_t phentsize = 56;
    const uint16_t phnum = 1;
    const uint64_t textOff = phoff + phentsize * phnum;
    const uint64_t c2Off = textOff + textCode.size();
    const uint64_t strOff = c2Off + c2Data.size();
    const uint64_t shoff = strOff + strtab.size();
    const uint16_t shentsize = 64;
    const uint16_t shnum = 6;
    const uint16_t shstrndx = 5;
    std::vector<uint8_t> elf(static_cast<size_t>(shoff + shentsize * shnum), 0);
    elf[0] = 0x7f; elf[1] = 'E'; elf[2] = 'L'; elf[3] = 'F';
    elf[4] = 2; elf[5] = 1;
    const uint16_t machine = 190;
    const uint32_t flags = sm & 0xFFu;
    std::memcpy(&elf[18], &machine, 2);
    std::memcpy(&elf[32], &phoff, 8);
    std::memcpy(&elf[40], &shoff, 8);
    std::memcpy(&elf[48], &flags, 4);
    std::memcpy(&elf[54], &phentsize, 2);
    std::memcpy(&elf[56], &phnum, 2);
    std::memcpy(&elf[58], &shentsize, 2);
    std::memcpy(&elf[60], &shnum, 2);
    std::memcpy(&elf[62], &shstrndx, 2);
    const uint32_t pType = 1;
    const uint32_t pFlags = 6;
    std::memcpy(&elf[phoff + 0], &pType, 4);
    std::memcpy(&elf[phoff + 4], &pFlags, 4);
    std::memcpy(&elf[phoff + 40], &sharedBytes, 8);
    if (!textCode.empty()) std::memcpy(&elf[textOff], textCode.data(), textCode.size());
    if (!c2Data.empty()) std::memcpy(&elf[c2Off], c2Data.data(), c2Data.size());
    std::memcpy(&elf[strOff], strtab.data(), strtab.size());
    auto writeSh = [&](int idx, uint32_t nameIdx, uint64_t off, uint64_t sz) {
        const size_t base = static_cast<size_t>(shoff) + static_cast<size_t>(idx) * shentsize;
        std::memcpy(&elf[base + 0], &nameIdx, 4);
        std::memcpy(&elf[base + 24], &off, 8);
        std::memcpy(&elf[base + 32], &sz, 8);
    };
    writeSh(1, nText, textOff, textCode.size());
    writeSh(2, nC2, c2Off, c2Data.size());
    writeSh(3, nC0, 0, c0Size);
    writeSh(4, nShared, 0, sharedBytes);
    writeSh(5, nShstr, strOff, strtab.size());
    return elf;
}

} // namespace

TEST_CASE(nvapi_cu_bridge_policy_ids_and_target_sm) {
    CHECK_EQ(kIdCreateCuModule, 0xAD1A677Du);
    CHECK_EQ(kIdCreateCuFunction, 0xE2436E22u);
    CHECK_EQ(kIdLaunchCuKernelChain, 0x24973538u);
    CHECK_EQ(kIdLaunchCuKernelChainEx, 0x846A9BF0u);
    CHECK_EQ(kIdDestroyCuModule, 0x41C65285u);
    CHECK_EQ(kIdDestroyCuFunction, 0xDF295EA6u);
    CHECK(isCuModuleInterfaceId(kIdCreateCuModule));
    CHECK(isCuModuleInterfaceId(kIdDestroyCuFunction));
    CHECK(!isCuModuleInterfaceId(kIdCreateCubinComputeShaderExV2));
    CHECK(isCubinShaderInterfaceId(kIdCreateCubinComputeShaderExV2));
    CHECK(!isCubinShaderInterfaceId(kIdCreateCuModule));

    CHECK(shouldProvideCuModuleBridge(true, false, true, nullptr));
    CHECK(shouldProvideCuModuleBridge(false, true, true, nullptr));
    CHECK(!shouldProvideCuModuleBridge(false, false, true, nullptr));
    CHECK(!shouldProvideCuModuleBridge(true, true, false, nullptr));
    int dummy = 0;
    CHECK(!shouldProvideCuModuleBridge(true, true, true, &dummy));

    CHECK(shouldWrapCubinShaders(true, true, true, 86, &dummy));
    CHECK(!shouldWrapCubinShaders(false, false, true, 86, &dummy));
    CHECK(!shouldWrapCubinShaders(true, true, true, 0, &dummy));
    CHECK(!shouldWrapCubinShaders(true, true, true, 86, nullptr));
    CHECK(BridgeAllowedByConfig(std::nullopt));
    CHECK(BridgeAllowedByConfig(true));
    CHECK(!BridgeAllowedByConfig(false));

    CHECK_EQ(resolveTargetSm(0x160, nullptr), 75);
    CHECK_EQ(resolveTargetSm(0x170, nullptr), 86);
    CHECK_EQ(resolveTargetSm(0x190, nullptr), 0);
    CHECK_EQ(resolveTargetSm(0x1B0, nullptr), 0);
    CHECK_EQ(resolveTargetSm(0x170, "0"), 0);
    CHECK_EQ(resolveTargetSm(0x170, "off"), 0);
    CHECK_EQ(resolveTargetSm(0x190, "86"), 86);
    CHECK_EQ(resolveTargetSm(0x170, "75"), 75);
}

TEST_CASE(nvapi_cu_bridge_policy_fatbin_retarget) {
    auto fb89 = makeFatbin(89, 89);
    std::vector<uint8_t> retargeted;
    uint32_t patched = 0;
    CHECK(retargetFatbin(fb89.data(), fb89.size(), 86, retargeted, &patched));
    CHECK_EQ(patched, 1u);
    CHECK_EQ(retargeted.size(), fb89.size());
    const std::string asStr(reinterpret_cast<const char*>(retargeted.data()), retargeted.size());
    CHECK(asStr.find(".target sm_86") != std::string::npos);
    CHECK(asStr.find(".target sm_89") == std::string::npos);

    std::vector<uint8_t> noop;
    uint32_t patched2 = 99;
    CHECK(!retargetFatbin(retargeted.data(), retargeted.size(), 86, noop, &patched2));
    CHECK_EQ(patched2, 0u);
    CHECK(!retargetFatbin(fb89.data(), fb89.size(), 0, noop, &patched2));
}

TEST_CASE(nvapi_cu_bridge_policy_cuda_elf_twins) {
    std::vector<uint8_t> codeA(64, 0x11);
    std::vector<uint8_t> codeB(64, 0x22);
    std::vector<uint8_t> c2Match = {1, 2, 3, 4};
    std::vector<uint8_t> c2Other = {9, 9, 9, 9};
    auto twin = makeCubin(86, "kernel_a", codeA, c2Match, 100, 64);
    auto unrelated = makeCubin(86, "kernel_b", codeB, c2Other, 200, 0);
    auto incoming = makeCubin(89, "kernel_a", codeA, c2Match, 100, 256);

    std::vector<ElfCubin> twins;
    const uint8_t* fileData = twin.data();
    CHECK_EQ(indexCubinsFromBuffer(fileData, twin.size(), 86, twins), 1u);
    CHECK_EQ(indexCubinsFromBuffer(unrelated.data(), unrelated.size(), 86, twins), 1u);
    CHECK_EQ(twins.size(), 2u);

    std::vector<uint8_t> out;
    std::string name;
    CHECK(substituteCubinTwin(incoming.data(), incoming.size(), 86, twins, out, &name));
    CHECK_EQ(name, "kernel_a");
    ElfCubin chosen;
    CHECK(parseElfCubin(out.data(), out.size(), chosen));
    CHECK_EQ(chosen.sm, 86u);
    CHECK_EQ(getElfSharedSize(chosen), 256u);

    ElfCubin parsedIncoming;
    CHECK(parseElfCubin(incoming.data(), incoming.size(), parsedIncoming));
    CHECK_EQ(parsedIncoming.sm, 89u);
    CHECK_EQ(parsedIncoming.kernel, "kernel_a");
    CHECK_EQ(parsedIncoming.c2, c2Match);
    CHECK_EQ(parsedIncoming.c0Size, 100u);
    setElfSharedSize(parsedIncoming, 512);
    CHECK_EQ(getElfSharedSize(parsedIncoming), 512u);

    CHECK(!substituteCubinTwin(twin.data(), twin.size(), 86, twins, out, &name));
    CHECK(!substituteCubinTwin(incoming.data(), 12, 86, twins, out, &name));
}
