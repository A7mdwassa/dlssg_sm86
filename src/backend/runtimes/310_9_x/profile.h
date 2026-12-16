#pragma once

#include <cstdint>
#include <cstddef>
#include <string_view>

#include "common/device_sm.h"
#include "common/runtime_identity.h"

namespace dlssg::profile {

// RuntimeProfile is the exact 216-byte (0xD8) table stored at RVA 0x20AE40
// (310.9.1 entry) and RVA 0x20AF18 (310.9.16 entry) in sm86_backend.dll.
// Field names marked rva_* correspond to offsets whose precise semantic label
// was not recoverable from docs; values are byte-exact from the binary.
struct RuntimeProfile {
    const char* sha256;                  // +0x00
    const char* version;                 // +0x08
    uint32_t version_code;               // +0x10 0x01360910 = 310.9.16, 0x01360901 = 310.9.1
    uint32_t size_of_image;              // +0x14
    uint32_t rva_0018;                   // +0x18
    uint32_t rva_001c;                   // +0x1c
    uint32_t rva_0020;                   // +0x20
    uint32_t rva_0024;                   // +0x24
    uint32_t rva_0028;                   // +0x28
    uint32_t rva_002c;                   // +0x2c
    uint32_t rva_0030;                   // +0x30
    uint32_t rva_0034;                   // +0x34
    uint32_t rva_0038;                   // +0x38
    uint32_t rva_003c;                   // +0x3c
    uint32_t rva_0040;                   // +0x40
    uint32_t rva_0044;                   // +0x44
    uint32_t rva_0048;                   // +0x48
    uint32_t rva_minimum_arch;           // +0x4c hookMinimum (310.9.16: 0x13fc0, 310.9.1: 0x13eb0)
    uint32_t rva_0050;                   // +0x50
    uint32_t rva_0054;                   // +0x54
    uint32_t rva_populate;               // +0x58 internal PopulateParameters (3-arg on 310.9.x)
    uint32_t rva_005c;                   // +0x5c
    uint32_t max_generated_frames;       // +0x60 advertised 5 (6X)
    uint32_t rva_0064;                   // +0x64
    uint32_t drs_limit_key;              // +0x68 0x104C9A99 driver profile frame-count key
    uint32_t rva_006c;                   // +0x6c
    uint32_t rva_0070;                   // +0x70
    uint32_t rva_0074;                   // +0x74
    uint32_t rva_0078;                   // +0x78
    uint32_t rva_007c;                   // +0x7c
    uint32_t rva_uir_param;              // +0x80 UI recomposition argument hook
    uint32_t rva_preset_select;          // +0x84 presetSelect (audited, not hooked)
    uint32_t dword_0088;                 // +0x88
    uint32_t dword_008c;                 // +0x8c
    uint32_t rva_0090;                   // +0x90
    uint32_t dword_0094;                 // +0x94
    uint32_t dword_0098;                 // +0x98
    uint32_t dword_009c;                 // +0x9c
    uint32_t rva_get_sm;                 // +0xa0 getSM (310.9.1: 0x1b6c0, 310.9.16: 0x1b7d0)
    uint32_t rva_00a4;                   // +0xa4
    uint32_t rva_00a8;                   // +0xa8
    uint32_t rva_00ac;                   // +0xac
    uint32_t rva_00b0;                   // +0xb0
    uint32_t dword_00b4;                 // +0xb4
    uint32_t dword_00b8;                 // +0xb8
    uint32_t dword_00bc;                 // +0xbc
    uint32_t dword_00c0;                 // +0xc0
    uint32_t dword_00c4;                 // +0xc4
    uint32_t dword_00c8;                 // +0xc8
    uint32_t dword_00cc;                 // +0xcc
    uint32_t rva_00d0;                   // +0xd0
    uint32_t rva_00d4;                   // +0xd4
};

static_assert(sizeof(RuntimeProfile) == 0xD8);

inline constexpr RuntimeProfile kProfile310916{
    runtime::kDlssg310916.sha256.data(),
    "310.9.16.0",
    0x01360910u, 0x00744000u,
    0x00001fe0u, 0x000020b0u, 0x000021c0u, 0x000022f0u,
    0x00002410u, 0x00002520u, 0x00002790u, 0x00002880u,
    0x00002960u, 0x00002a50u, 0x00002b40u, 0x000026c0u,
    0x00001690u, 0x00013fc0u, 0x00033b30u, 0x000333c0u,
    0x000166d0u, 0x00016b11u, 0x00000005u, 0x0001696eu,
    0x104c9a99u, 0x000370c0u, 0x000376aau, 0x00036330u,
    0x00036edfu, 0x00096210u, 0x000342b0u, 0x000344f0u,
    0x00000050u, 0x00000000u, 0x0009a7f8u, 0x00000056u,
    0x000003b0u, 0x00000368u, 0x0001b7d0u, 0x0001b7c0u,
    0x00030890u, 0x00032140u, 0x000314f0u, 0x0000000cu,
    0x00000001u, 0x00000028u, 0x00000008u, 0x00000007u,
    0x00000064u, 0x0000cee0u, 0x00002c20u, 0x00002cf0u,
};

inline constexpr RuntimeProfile kProfile3109{
    runtime::kDlssg3109.sha256.data(),
    "310.9.1.0",
    0x01360901u, 0x00737000u,
    0x00001fe0u, 0x000020b0u, 0x000021c0u, 0x000022f0u,
    0x00002410u, 0x00002520u, 0x00002790u, 0x00002880u,
    0x00002960u, 0x00002a50u, 0x00002b40u, 0x000026c0u,
    0x00001690u, 0x00013eb0u, 0x00033a20u, 0x000332b0u,
    0x000165d0u, 0x00016a11u, 0x00000005u, 0x0001686eu,
    0x104c9a99u, 0x00036ba0u, 0x0003718au, 0x00035dd0u,
    0x000369b8u, 0x00095170u, 0x00033e80u, 0x000340e0u,
    0x00000050u, 0x00000064u, 0x00099758u, 0x00000056u,
    0x000003b0u, 0x00000368u, 0x0001b6c0u, 0x0001b6b0u,
    0x00030780u, 0x00032030u, 0x000313e0u, 0x0000000cu,
    0x00000001u, 0x00000028u, 0x00000008u, 0x00000007u,
    0x00000000u, 0x0000cde0u, 0x00002c20u, 0x00002cf0u,
};

inline const RuntimeProfile* profileForSha256(std::string_view sha256) noexcept {
    if (sha256 == kProfile310916.sha256) return &kProfile310916;
    if (sha256 == kProfile3109.sha256) return &kProfile3109;
    return nullptr;
}

inline constexpr bool validRva(const RuntimeProfile& p, uint32_t rva) noexcept {
    return rva >= 0x1000u && rva < p.size_of_image;
}

inline bool profileConsistent(const RuntimeProfile& p) noexcept {
    if (!p.sha256 || !p.version) return false;
    if (!runtime::isValidSha256Hex(p.sha256)) return false;
    if (p.version[0] == '\0') return false;
    if (p.max_generated_frames != 5u) return false;
    if (p.size_of_image < 0x100000u) return false;
    if (!validRva(p, p.rva_minimum_arch)) return false;
    if (!validRva(p, p.rva_populate)) return false;
    if (!validRva(p, p.rva_uir_param)) return false;
    if (!validRva(p, p.rva_preset_select)) return false;
    if (!validRva(p, p.rva_get_sm)) return false;
    if (p.drs_limit_key == 0) return false;
    return true;
}

} // namespace dlssg::profile
