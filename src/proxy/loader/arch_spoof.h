#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "common/spoof_policy.h"

// Architecture spoofing adapter.
//
// Early arming happens in DllMain / LoadLibrary before the full INI parse, so
// the peek below uses kernel32's GetPrivateProfileStringW with fixed stack
// buffers only (no heap, no STL, no filesystem, no logging, no file I/O).
// The early peek decides the whole process; the full parse only compares and
// records spoof_policy_mismatch.
//
// All arch_spoof_* records go through a DelayedLog queue, drained by the
// loader after settingsRead (right after the configuration record). The
// automatic setting additionally holds its records until the host is known
// to be Turing (first rewrite or backend Turing verdict).

namespace dlssg::proxy::arch_spoof {

inline constexpr uint32_t kNvapiGpuGetArchInfoInterfaceId = 0xD8265D24u;

enum class Trigger : uint8_t {
    DllMain = 0,
    NvapiLoad,
    DependencyLoad,
    Settings,
    Backend,
};

inline constexpr const char* triggerName(Trigger trigger) noexcept {
    switch (trigger) {
        case Trigger::DllMain: return "dllmain";
        case Trigger::NvapiLoad: return "nvapi_load";
        case Trigger::DependencyLoad: return "dependency_load";
        case Trigger::Settings: return "settings";
        case Trigger::Backend: return "backend";
    }
    return "dllmain";
}

inline constexpr bool isEarlyTrigger(Trigger trigger) noexcept {
    return trigger == Trigger::DllMain || trigger == Trigger::NvapiLoad ||
           trigger == Trigger::DependencyLoad;
}

struct SpoofRecord {
    bool automatic = false;
    int level = 2;
    std::string event;
    std::string fields;
};

// Portable delayed queue semantics (tested on Linux):
//   push() never emits anything;
//   setSettingsParsed() unblocks explicit records;
//   releaseAutomatic() unblocks automatic records;
//   drain() returns ready records in original order and retains held ones.
class DelayedLog {
public:
    void push(bool automatic, std::string event, std::string fields = {},
              int level = 2);
    void setSettingsParsed() noexcept { settings_ready_ = true; }
    void releaseAutomatic() noexcept { automatic_released_ = true; }
    bool settingsReady() const noexcept { return settings_ready_; }
    bool automaticReleased() const noexcept { return automatic_released_; }
    std::size_t pending() const noexcept { return pending_.size(); }
    bool empty() const noexcept { return pending_.empty(); }
    std::vector<SpoofRecord> drain();

private:
    struct Pending {
        SpoofRecord record;
        bool emitted = false;
    };
    bool settings_ready_ = false;
    bool automatic_released_ = false;
    std::vector<Pending> pending_;
};

// Fields builders keep the exact recovered field names and order testable.
std::string installedFields(Trigger trigger, bool automatic,
                            spoof::ArchSpoofValue value);
std::string appliedFields(std::string_view module_path, uint32_t offset,
                          uint32_t real_arch, uint32_t reported_arch);
std::string excludedFields(std::string_view module_path, uint32_t real_arch);
std::string inertFields(uint32_t real_arch);
std::string mismatchFields(const spoof::Peek& peek, bool parsed_enabled,
                           bool parsed_install,
                           spoof::ArchSpoofValue parsed_value);

#ifdef _WIN32
// Kernel32-only early read: fixed <=64 wchar_t stack buffers, static path
// from the caller, no heap/STL/filesystem/logger/file I/O. Malformed or empty
// values count as automatic (spoof::parsePeek).
spoof::Peek peekSpoofPolicy(const wchar_t* ini_path) noexcept;

void install(Trigger trigger, const spoof::Peek& peek);
void onNvapiLoaded();
void onDependencyLoaded();
void onSettingsParsed(bool parsed_enabled, bool parsed_install,
                      spoof::ArchSpoofValue parsed_value);
void releaseSpoofRecords();
void shutdown();
bool installed() noexcept;
#endif

} // namespace dlssg::proxy::arch_spoof
