#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace dlssg::fg {

// "identity" of a kernel blob: the manifest recognizes kernels by byte size +
// SHA-256, never by runtime RVA (RVAs differ between runtime builds).
struct KernelIdentity {
    uint64_t size = 0;
    std::string sha256;
};

inline bool sameIdentity(const KernelIdentity& a, const KernelIdentity& b) noexcept {
    return a.size == b.size && a.sha256 == b.sha256;
}

inline bool matchesIdentity(const std::string& manifest_sha256, uint64_t manifest_size,
                            std::string_view runtime_sha256, uint64_t runtime_size) noexcept {
    return manifest_size == runtime_size && manifest_sha256 == runtime_sha256;
}

struct RuntimeBlobRef {
    uint32_t rva = 0;
    uint64_t size = 0;
    std::string sha256;
    std::string entry_name;
};

} // namespace dlssg::fg
