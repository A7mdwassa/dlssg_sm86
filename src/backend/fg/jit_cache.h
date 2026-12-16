#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "common/kernel_selection.h"

namespace dlssg::jit {

struct CacheKey {
    std::string ptx_sha256;
    uint32_t physical_sm = 0;
    uint32_t driver_version = 0;

    bool operator==(const CacheKey& other) const noexcept {
        return ptx_sha256 == other.ptx_sha256 && physical_sm == other.physical_sm &&
               driver_version == other.driver_version;
    }
};

enum class CacheFileCheck : uint8_t {
    Ok = 0,
    Truncated,
    NotElf,
    WrongClass,
    WrongEndian,
    WrongMachine,
};

bool isHexSha256(std::string_view value) noexcept;
std::string makeKey(const CacheKey& key);
std::string fileName(const CacheKey& key);
std::string directoryFor(std::string_view game_dir);
bool enabledForSm(uint32_t physical_sm) noexcept;
CacheFileCheck validateCubinElf(std::span<const std::uint8_t> bytes) noexcept;

} // namespace dlssg::jit
