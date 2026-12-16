#include "proxy/file_hash.h"

#include <cstring>
#include <fstream>
#ifdef _WIN32
#include <windows.h>
#endif

namespace dlssg::proxy {

namespace {

constexpr uint32_t kRoundConstants[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
    0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
    0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
    0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
    0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
    0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
    0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
    0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
};

inline constexpr uint32_t rotr(uint32_t value, uint32_t count) noexcept {
    return (value >> count) | (value << (32u - count));
}

} // namespace

Sha256::Sha256() noexcept : state_{0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u,
                                  0xa54ff53au, 0x510e527fu, 0x9b05688cu,
                                  0x1f83d9abu, 0x5be0cd19u},
                            buffer_{}, bit_count_(0), buffered_(0) {}

void Sha256::compress(const uint8_t block[64]) noexcept {
    uint32_t words[64];
    for (int i = 0; i < 16; ++i) {
        words[i] = (static_cast<uint32_t>(block[i * 4]) << 24) |
                   (static_cast<uint32_t>(block[i * 4 + 1]) << 16) |
                   (static_cast<uint32_t>(block[i * 4 + 2]) << 8) |
                   static_cast<uint32_t>(block[i * 4 + 3]);
    }
    for (int i = 16; i < 64; ++i) {
        const uint32_t s0 = rotr(words[i - 15], 7) ^ rotr(words[i - 15], 18) ^
                            (words[i - 15] >> 3);
        const uint32_t s1 = rotr(words[i - 2], 17) ^ rotr(words[i - 2], 19) ^
                            (words[i - 2] >> 10);
        words[i] = words[i - 16] + s0 + words[i - 7] + s1;
    }

    uint32_t a = state_[0];
    uint32_t b = state_[1];
    uint32_t c = state_[2];
    uint32_t d = state_[3];
    uint32_t e = state_[4];
    uint32_t f = state_[5];
    uint32_t g = state_[6];
    uint32_t h = state_[7];

    for (int i = 0; i < 64; ++i) {
        const uint32_t sum1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
        const uint32_t choose = (e & f) ^ (~e & g);
        const uint32_t temp1 = h + sum1 + choose + kRoundConstants[i] + words[i];
        const uint32_t sum0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
        const uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
        const uint32_t temp2 = sum0 + majority;
        h = g;
        g = f;
        f = e;
        e = d + temp1;
        d = c;
        c = b;
        b = a;
        a = temp1 + temp2;
    }

    state_[0] += a;
    state_[1] += b;
    state_[2] += c;
    state_[3] += d;
    state_[4] += e;
    state_[5] += f;
    state_[6] += g;
    state_[7] += h;
}

void Sha256::update(const void* data, std::size_t size) noexcept {
    const uint8_t* bytes = static_cast<const uint8_t*>(data);
    bit_count_ += static_cast<uint64_t>(size) * 8u;
    while (size > 0) {
        const std::size_t take = (size < 64 - buffered_) ? size : (64 - buffered_);
        std::memcpy(buffer_ + buffered_, bytes, take);
        buffered_ += take;
        bytes += take;
        size -= take;
        if (buffered_ == 64) {
            compress(buffer_);
            buffered_ = 0;
        }
    }
}

Sha256Digest Sha256::finish() noexcept {
    const uint64_t total_bits = bit_count_;
    buffer_[buffered_++] = 0x80;
    if (buffered_ > 56) {
        while (buffered_ < 64) buffer_[buffered_++] = 0;
        compress(buffer_);
        buffered_ = 0;
    }
    while (buffered_ < 56) buffer_[buffered_++] = 0;
    for (int i = 0; i < 8; ++i) {
        buffer_[56 + i] = static_cast<uint8_t>(total_bits >> (56 - i * 8));
    }
    compress(buffer_);
    buffered_ = 0;

    Sha256Digest digest{};
    for (int i = 0; i < 8; ++i) {
        digest[static_cast<std::size_t>(i * 4)] =
            static_cast<uint8_t>(state_[i] >> 24);
        digest[static_cast<std::size_t>(i * 4 + 1)] =
            static_cast<uint8_t>(state_[i] >> 16);
        digest[static_cast<std::size_t>(i * 4 + 2)] =
            static_cast<uint8_t>(state_[i] >> 8);
        digest[static_cast<std::size_t>(i * 4 + 3)] =
            static_cast<uint8_t>(state_[i]);
    }
    return digest;
}

std::string toHex(const Sha256Digest& digest) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.resize(digest.size() * 2);
    for (std::size_t i = 0; i < digest.size(); ++i) {
        out[i * 2] = kHex[digest[i] >> 4];
        out[i * 2 + 1] = kHex[digest[i] & 0x0f];
    }
    return out;
}

Sha256Digest sha256Bytes(std::string_view data) {
    Sha256 hash;
    hash.update(data);
    return hash.finish();
}

std::string sha256Hex(std::string_view data) {
    return toHex(sha256Bytes(data));
}

FileHash hashFile(const std::string& path) {
    FileHash result;
#ifdef _WIN32
    // Called from LoadLibrary hooks while the Windows loader lock is held.
    // Avoid CRT file streams / narrow <filesystem> conversion (which can throw
    // std::system_error under Wine and is unsafe under the loader lock): use
    // explicit UTF-8 -> UTF-16 conversion and Win32 file APIs.
    if (path.empty()) {
        result.error = "cannot_open";
        return result;
    }
    const int wide_len = MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, path.data(), static_cast<int>(path.size()),
        nullptr, 0);
    if (wide_len <= 0) {
        result.error = "cannot_open";
        return result;
    }
    std::wstring wide(static_cast<std::size_t>(wide_len), L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.data(),
                            static_cast<int>(path.size()), wide.data(),
                            wide_len) != wide_len) {
        result.error = "cannot_open";
        return result;
    }
    HANDLE file = CreateFileW(wide.c_str(), GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        result.error = "cannot_open";
        return result;
    }
    Sha256 hash;
    char buffer[65536];
    uint64_t total = 0;
    bool read_ok = true;
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(file, buffer, sizeof(buffer), &got, nullptr)) {
            read_ok = false;
            break;
        }
        if (got == 0) break;
        hash.update(buffer, static_cast<std::size_t>(got));
        total += static_cast<uint64_t>(got);
    }
    CloseHandle(file);
    if (!read_ok) {
        result.error = "read_error";
        return result;
    }
    result.ok = true;
    result.sha256 = toHex(hash.finish());
    result.bytes = total;
    return result;
#else
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) {
        result.error = "cannot_open";
        return result;
    }
    Sha256 hash;
    char buffer[65536];
    uint64_t total = 0;
    while (file) {
        file.read(buffer, sizeof(buffer));
        const std::streamsize got = file.gcount();
        if (got > 0) {
            hash.update(buffer, static_cast<std::size_t>(got));
            total += static_cast<uint64_t>(got);
        }
    }
    if (!file.eof()) {
        result.error = "read_error";
        return result;
    }
    result.ok = true;
    result.sha256 = toHex(hash.finish());
    result.bytes = total;
    return result;
#endif
}

} // namespace dlssg::proxy
