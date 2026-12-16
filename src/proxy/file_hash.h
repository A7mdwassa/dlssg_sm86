#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace dlssg::proxy {

using Sha256Digest = std::array<uint8_t, 32>;

class Sha256 {
public:
    Sha256() noexcept;

    void update(const void* data, std::size_t size) noexcept;
    void update(std::string_view data) noexcept { update(data.data(), data.size()); }
    Sha256Digest finish() noexcept;

private:
    void compress(const uint8_t block[64]) noexcept;

    uint32_t state_[8];
    uint8_t buffer_[64];
    uint64_t bit_count_;
    std::size_t buffered_;
};

std::string toHex(const Sha256Digest& digest);
Sha256Digest sha256Bytes(std::string_view data);
std::string sha256Hex(std::string_view data);

struct FileHash {
    bool ok = false;
    std::string sha256;
    uint64_t bytes = 0;
    std::string error;
};

// Computes SHA-256 over a file in 64 KiB chunks (streaming, no full-file
// buffer). Returns ok=false with a stable reason when the file cannot be read.
FileHash hashFile(const std::string& path);

} // namespace dlssg::proxy
