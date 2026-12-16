#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "backend/diag/debug_hud.h"

namespace dlssg::diag {

enum class ModuleRole : uint8_t {
    Unknown = 0,
    Backend,
    Proxy,
    Runtime,
    Other,
};

std::string_view exceptionName(uint32_t code) noexcept;
ModuleRole classifyModule(std::string_view module_path) noexcept;
bool isOurModule(ModuleRole role) noexcept;

struct CrashRecord {
    uint32_t code = 0;
    uint32_t thread = 0;
    uint64_t address = 0;
    uint64_t module_offset = 0;
    std::string module;
    std::string access; // read / write / execute / empty
    uint64_t target = 0;
    ModuleRole role = ModuleRole::Unknown;
    bool ours = false;
    bool chained = false;
    bool rearmed = false;
};

std::string_view moduleRoleName(ModuleRole role) noexcept;
std::string crashRecordJson(const CrashRecord& record);

// Debug HUD tests and helpers.
struct HudFormattingResult {
    std::vector<Badge> row0;
    std::optional<std::string> row1;
};

HudFormattingResult formatHud(const HudSnapshot& snapshot);

} // namespace dlssg::diag
