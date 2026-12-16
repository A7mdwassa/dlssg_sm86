#include "backend/fg/jit_cache.h"

#include <cstdio>
#include <string>

namespace dlssg::jit {

bool isHexSha256(std::string_view value) noexcept {
    if (value.size() != 64) return false;
    for (char c : value) {
        const bool digit = c >= '0' && c <= '9';
        const bool lower = c >= 'a' && c <= 'f';
        if (!digit && !lower) return false;
    }
    return true;
}

std::string makeKey(const CacheKey& key) {
    char sm[24];
    char drv[24];
    std::snprintf(sm, sizeof(sm), "%u", key.physical_sm);
    std::snprintf(drv, sizeof(drv), "%u", key.driver_version);
    return std::string(key.ptx_sha256) + "_sm" + sm + "_drv" + drv;
}

std::string fileName(const CacheKey& key) {
    return makeKey(key) + ".cubin";
}

std::string directoryFor(std::string_view game_dir) {
    std::string dir(game_dir);
    while (!dir.empty() && (dir.back() == '\\' || dir.back() == '/')) dir.pop_back();
    return dir + "\\dlssg_sm86\\jit";
}

bool enabledForSm(uint32_t physical_sm) noexcept {
    return kernels::cubinCacheUsable(physical_sm);
}

CacheFileCheck validateCubinElf(std::span<const std::uint8_t> bytes) noexcept {
    if (bytes.size() < 64) return CacheFileCheck::Truncated;
    if (bytes[0] != 0x7f || bytes[1] != 'E' || bytes[2] != 'L' || bytes[3] != 'F') {
        return CacheFileCheck::NotElf;
    }
    if (bytes[4] != 2) return CacheFileCheck::WrongClass;
    if (bytes[5] != 1) return CacheFileCheck::WrongEndian;
    const uint16_t machine = static_cast<uint16_t>(bytes[18] | (bytes[19] << 8));
    if (machine != 190u) return CacheFileCheck::WrongMachine; // EM_CUDA
    return CacheFileCheck::Ok;
}

} // namespace dlssg::jit
