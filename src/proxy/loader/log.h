#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "proxy/loader/catalog.h"

// Proxy JSON-lines logger. This module opens/creates files and MUST NEVER be
// called from DllMain or any other loader-lock context. arch_spoof queues its
// early records and the loader drains them after settings are read.
//
// Every translation unit under src/proxy/loader/ stays constant-initialized
// or function-local-static-only; the logger state is a function-local static.

namespace dlssg::proxy::log {

enum class Level : uint8_t {
    Off = 0,
    Error = 1, // Level 1: errors/refusals (letter E)
    Info = 2,  // Level 2: configuration/loading (letter I)
    Trace = 3, // Level 3: per-create/evaluate/marker details (letter D)
};

inline constexpr char levelLetter(Level level) noexcept {
    switch (level) {
        case Level::Error: return 'E';
        case Level::Info: return 'I';
        case Level::Trace: return 'D';
        case Level::Off: return '-';
    }
    return '-';
}

inline constexpr const char* levelName(Level level) noexcept {
    switch (level) {
        case Level::Off: return "off";
        case Level::Error: return "error";
        case Level::Info: return "info";
        case Level::Trace: return "trace";
    }
    return "off";
}

struct Config {
    Level level = Level::Info; // absent [Logging] Level defaults to 2
    bool file = true;          // [Logging] File
    std::string directory = "dlssg_sm86\\logs";
    std::string proxy_dir;     // directory containing the proxy DLL
    std::string exe;           // game executable leaf name
    uint32_t pid = 0;
    std::string proxy_path;
    std::string proxy_sha256;
    std::string version = "0.4.3-bugfix2";
};

std::string jsonEscape(std::string_view input);
std::string jsonStringField(std::string_view name, std::string_view value);
inline std::string jsonRawField(std::string_view name, std::string_view raw) {
    return "\"" + std::string(name) + "\":" + std::string(raw);
}
inline std::string jsonBoolField(std::string_view name, bool value) {
    return jsonRawField(name, value ? "true" : "false");
}
inline std::string jsonNumberField(std::string_view name, int64_t value) {
    return jsonRawField(name, std::to_string(value));
}

// Relative log directories resolve against the proxy DLL's own directory.
std::string resolveLogDirectory(std::string_view proxy_dir,
                                std::string_view configured);

// `local_time` format: "YYYY-MM-DD HH:MM:SS.mmm".
// Output: "<time>  pid <pid>  <exe>  <E|I|D>  {"event":"...",<fields>}"
std::string formatLine(std::string_view local_time, uint32_t pid,
                       std::string_view exe, Level level,
                       std::string_view event, std::string_view fields = {});

std::string currentLocalTimestamp();

bool init(const Config& config);
void shutdown();
bool initialized() noexcept;
std::string logFilePath();
void write(Level level, std::string_view event, std::string_view fields = {});

} // namespace dlssg::proxy::log
