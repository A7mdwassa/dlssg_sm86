#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "common/runtime_identity.h"

// Classification of LoadLibrary requests and the pure
// [Runtime] Mode decision (COMPAT C9/C42/C99). Win32 path expansion and
// hashing stay in loader.cpp / file_hash.cpp; this header has no OS calls.

namespace dlssg::runtimeRequest {

inline constexpr uint32_t kDontResolveDllReferences = 0x00000001u;
inline constexpr uint32_t kLoadLibraryAsDatafile = 0x00000002u;
inline constexpr uint32_t kLoadLibraryAsImageResource = 0x00000020u;
inline constexpr uint32_t kLoadLibraryAsDatafileExclusive = 0x00000040u;

inline constexpr uint32_t kDatafileFlags =
    kLoadLibraryAsDatafile | kLoadLibraryAsImageResource |
    kLoadLibraryAsDatafileExclusive;

struct KnownDlssgRuntime {
    std::string_view version;
    std::string_view sha256;
    uint64_t bytes;
};

// Known DLSS-G runtime identities used to name a rejected [Runtime] Path file
// (e.g. "it is 310.9.1.0, and this build's backend serves 310.9.16.0").
// The retired 310.1 / 310.9.0 entries carry no hash because the release does
// not ship those files; the loader may identify them from their version
// resource, and the table still names the version string.
inline constexpr KnownDlssgRuntime kKnownDlssgRuntimes[] = {
    {"310.9.16.0", "cadee1aa6db3907babdc3285da2aebc4553d92b89c38ba3eae8abd8bba1bea72", 7506544ull},
    {"310.9.1.0", "ff6e90eb78b827927dff5b4ecc6b1c870c2e9bca29ed9f48c7d348cc9e170b82", 7460976ull},
    {"310.9.0.0", "", 0ull},
    {"310.1.0.0", "", 0ull},
};

inline constexpr std::optional<KnownDlssgRuntime> knownRuntimeBySha(
    std::string_view sha256) noexcept {
    for (const auto& entry : kKnownDlssgRuntimes) {
        if (!entry.sha256.empty() && entry.sha256 == sha256) return entry;
    }
    return std::nullopt;
}

inline constexpr std::optional<KnownDlssgRuntime> knownRuntimeByVersion(
    std::string_view version) noexcept {
    for (const auto& entry : kKnownDlssgRuntimes) {
        if (entry.version == version) return entry;
    }
    return std::nullopt;
}

inline std::string lowerAscii(std::string_view input) {
    std::string out(input);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        if (c == '/') c = '\\';
    }
    return out;
}

inline std::string_view leafOf(std::string_view path) noexcept {
    const auto slash = path.find_last_of("\\/");
    return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

inline bool startsWith(std::string_view s, std::string_view prefix) noexcept {
    return s.size() >= prefix.size() && s.substr(0, prefix.size()) == prefix;
}

inline bool contains(std::string_view s, std::string_view needle) noexcept {
    return s.find(needle) != std::string_view::npos;
}

enum class Kind : uint8_t {
    Other = 0,
    FrameGeneration,
    SuperResolution,
    RayReconstruction,
    Nvapi,
    Streamline,
};

enum class Source : uint8_t {
    Other = 0,
    GameDir,
    NgxModelStore,
    DriverStore,
};

inline constexpr std::string_view kindName(Kind kind) noexcept {
    switch (kind) {
        case Kind::FrameGeneration: return "frame_generation";
        case Kind::SuperResolution: return "super_resolution";
        case Kind::RayReconstruction: return "ray_reconstruction";
        case Kind::Nvapi: return "nvapi";
        case Kind::Streamline: return "streamline";
        case Kind::Other: return "other";
    }
    return "other";
}

inline constexpr std::string_view sourceName(Source source) noexcept {
    switch (source) {
        case Source::GameDir: return "game_dir";
        case Source::NgxModelStore: return "ngx_model_store";
        case Source::DriverStore: return "driver_store";
        case Source::Other: return "other";
    }
    return "other";
}

struct Classification {
    Kind kind = Kind::Other;
    Source source = Source::Other;
    std::string leaf;             // lower-case leaf name
    std::string normalized_path;  // lower-case with '/' -> '\\'
    bool ota_path = false;
    bool dont_resolve = false;
    bool datafile = false;

    bool isComputeRequest() const noexcept {
        return kind == Kind::FrameGeneration || kind == Kind::SuperResolution ||
               kind == Kind::RayReconstruction;
    }

    bool isCodeLoad() const noexcept { return !dont_resolve && !datafile; }

    // Only a normal code load of one of the three NVIDIA compute runtime names
    // can be intercepted. DONT_RESOLVE_DLL_REFERENCES and datafile/image
    // resource loads keep their original loading semantics.
    bool interceptable() const noexcept { return isComputeRequest() && isCodeLoad(); }
};

inline Classification classify(std::string_view request, uint32_t flags = 0) {
    Classification out;
    const std::string trimmed = lowerAscii([&] {
        std::size_t b = 0;
        std::size_t e = request.size();
        while (b < e && (request[b] == ' ' || request[b] == '\t')) ++b;
        while (e > b && (request[e - 1] == ' ' || request[e - 1] == '\t' ||
                         request[e - 1] == '"')) {
            --e;
        }
        if (b < e && request[b] == '"') ++b;
        return request.substr(b, e - b);
    }());
    out.normalized_path = trimmed;
    out.leaf = std::string(leafOf(trimmed));
    out.dont_resolve = (flags & kDontResolveDllReferences) != 0;
    out.datafile = (flags & kDatafileFlags) != 0;

    const bool has_dir = trimmed.find('\\') != std::string::npos;
    if (contains(trimmed, "\\ngx\\models\\") ||
        startsWith(trimmed, "ngx\\models\\")) {
        out.source = Source::NgxModelStore;
        out.ota_path = true;
    } else if (contains(trimmed, "\\driverstore\\filerepository\\")) {
        out.source = Source::DriverStore;
    } else if (has_dir) {
        out.source = Source::GameDir;
    } else {
        out.source = Source::Other;
    }

    if (out.ota_path) {
        if (contains(trimmed, "\\dlssg\\") || contains(trimmed, "\\sl_dlss_g")) {
            // The Streamline plugin itself lives under models\sl_dlss_g_0 and
            // is not the NGX snippet: the snippet path is models\dlssg\...
            if (contains(trimmed, "\\sl_dlss_g")) {
                out.kind = Kind::Streamline;
            } else {
                out.kind = Kind::FrameGeneration;
            }
        } else if (contains(trimmed, "\\dlssd\\")) {
            out.kind = Kind::RayReconstruction;
        } else if (contains(trimmed, "\\dlss\\")) {
            out.kind = Kind::SuperResolution;
        } else if (contains(trimmed, "\\sl_")) {
            out.kind = Kind::Streamline;
        }
        return out;
    }

    if (out.leaf == "nvngx_dlssg.dll") {
        out.kind = Kind::FrameGeneration;
    } else if (out.leaf == "nvngx_dlss.dll") {
        out.kind = Kind::SuperResolution;
    } else if (out.leaf == "nvngx_dlssd.dll") {
        out.kind = Kind::RayReconstruction;
    } else if (out.leaf == "nvapi64.dll" || out.leaf == "nvapi.dll") {
        out.kind = Kind::Nvapi;
    } else if (out.leaf == "sl.dlss_g.dll" || out.leaf == "sl.dlss.dll" ||
               out.leaf == "sl.dlss_d.dll" || out.leaf == "sl.common.dll" ||
               out.leaf == "sl.interposer.dll" || out.leaf == "sl.reflex.dll") {
        out.kind = Kind::Streamline;
    }
    return out;
}

namespace paths {
inline constexpr std::string_view kIni = "dlssg_sm86.ini";
inline constexpr std::string_view kFgRuntime =
    "dlssg_sm86\\runtime\\nvngx_dlssg.dll";
inline constexpr std::string_view kBackend =
    "dlssg_sm86\\backend\\sm86_backend.dll";
inline constexpr std::string_view kFgKernelPack =
    "dlssg_sm86\\kernels\\fg_kernels.dll";
inline constexpr std::string_view kSrRuntime =
    "dlssg_sm86\\sr\\nvngx_dlss.dll";
inline constexpr std::string_view kSrKernelPack =
    "dlssg_sm86\\sr\\sr_kernels.dll";
inline constexpr std::string_view kRrRuntime =
    "dlssg_sm86\\rr\\nvngx_dlssd.dll";
inline constexpr std::string_view kRrKernelSet =
    "dlssg_sm86\\rr";
inline constexpr std::string_view kXefgKernelPack =
    "dlssg_sm86\\xefg\\xefg_kernels.dll";
inline constexpr std::string_view kLogsDirectory = "dlssg_sm86\\logs";
inline constexpr std::string_view kLogFile = "dlssg_sm86.log";
inline constexpr std::string_view kCaptureDirectory = "dlssg_sm86\\capture";
inline constexpr std::string_view kCaptureSrDirectory = "dlssg_sm86\\capture_sr";
inline constexpr std::string_view kCaptureRrDirectory = "dlssg_sm86\\capture_rr";
} // namespace paths

struct FgPaths {
    std::string_view ini;
    std::string_view runtime;
    std::string_view backend;
    std::string_view kernel_pack;
    std::string_view sr_runtime;
    std::string_view sr_kernel_pack;
    std::string_view rr_runtime;
    std::string_view rr_kernel_set;
    std::string_view xefg_kernel_pack;
    std::string_view logs_directory;
    std::string_view log_file;
    std::string_view capture_directory;
    std::string_view capture_sr_directory;
    std::string_view capture_rr_directory;
};

inline constexpr FgPaths fgPaths{
    paths::kIni,
    paths::kFgRuntime,
    paths::kBackend,
    paths::kFgKernelPack,
    paths::kSrRuntime,
    paths::kSrKernelPack,
    paths::kRrRuntime,
    paths::kRrKernelSet,
    paths::kXefgKernelPack,
    paths::kLogsDirectory,
    paths::kLogFile,
    paths::kCaptureDirectory,
    paths::kCaptureSrDirectory,
    paths::kCaptureRrDirectory,
};

inline bool isAbsolutePath(std::string_view path) noexcept {
    if (path.empty()) return false;
    if (path.front() == '\\' || path.front() == '/') return true;
    return path.size() >= 2 && ((path[0] >= 'A' && path[0] <= 'Z') ||
                                (path[0] >= 'a' && path[0] <= 'z')) &&
           path[1] == ':';
}

// Relative configured paths resolve against the proxy DLL's own directory
// (never the process working directory). Paths are kept in the configured
// separator style for Win32 APIs; '/' is converted to '\\'.
inline std::string resolveAgainst(std::string_view base_directory,
                                  std::string_view configured) {
    std::string path(configured);
    for (char& c : path) {
        if (c == '/') c = '\\';
    }
    if (isAbsolutePath(path)) return path;
    std::string base(base_directory);
    for (char& c : base) {
        if (c == '/') c = '\\';
    }
    while (base.size() > 1 && base.back() == '\\') base.pop_back();
    while (!path.empty() && path.front() == '\\') path.erase(path.begin());
    if (base.empty()) return path;
    return base + "\\" + path;
}

enum class RuntimeMode : uint8_t {
    Bundled = 0,
    External,
    Pinned,
};

inline constexpr std::string_view runtimeModeName(RuntimeMode mode) noexcept {
    switch (mode) {
        case RuntimeMode::Bundled: return "bundled";
        case RuntimeMode::External: return "external";
        case RuntimeMode::Pinned: return "pinned";
    }
    return "bundled";
}

struct RuntimeModeParse {
    bool valid = true;
    bool warning = false;
    RuntimeMode mode = RuntimeMode::Bundled;
    std::string reason;
};

inline RuntimeModeParse parseRuntimeMode(std::string_view raw) {
    RuntimeModeParse out;
    std::string value = lowerAscii(raw);
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) {
        value.erase(value.begin());
    }
    while (!value.empty() && (value.back() == ' ' || value.back() == '\t' ||
                              value.back() == '\r' || value.back() == '\n')) {
        value.pop_back();
    }
    if (value == "bundled") {
        out.mode = RuntimeMode::Bundled;
    } else if (value == "external") {
        out.mode = RuntimeMode::External;
    } else if (value == "pinned") {
        out.mode = RuntimeMode::Pinned;
    } else if (value == "auto") {
        out.mode = RuntimeMode::Bundled;
        out.warning = true;
        out.reason = "Auto was removed in 0.4.0: it only ever ran the game's own file when that file was the packaged build, and otherwise left the feature off";
    } else {
        out.valid = false;
        out.mode = RuntimeMode::Bundled;
        out.reason = "not Bundled, External or Pinned";
    }
    return out;
}

enum class SelectedSource : uint8_t {
    GameOwn = 0,
    Bundled,
    External,
    Pinned,
};

inline constexpr std::string_view selectedSourceName(
    SelectedSource source) noexcept {
    switch (source) {
        case SelectedSource::GameOwn: return "game_own";
        case SelectedSource::Bundled: return "bundled";
        case SelectedSource::External: return "external";
        case SelectedSource::Pinned: return "pinned";
    }
    return "game_own";
}

enum class Action : uint8_t {
    PassThrough = 0, // forward to the real system LoadLibrary / game's own copy
    Substitute,      // map our verified file and install the backend
    Refuse,          // fail the load (C99: no silent fallback to the game's copy)
};

struct DecisionInput {
    Classification request;
    RuntimeMode mode = RuntimeMode::Bundled;
    std::string_view sha256;       // of the resolved file; empty when missing
    std::string_view expected_sha256 = runtime::kDefaultRuntimeSha256;
    std::string_view expected_version = runtime::kDefaultRuntimeVersion;
    bool resolved_exists = true;
    bool runtime_model_can_serve = true;
};

struct Decision {
    Action action = Action::PassThrough;
    SelectedSource selected = SelectedSource::GameOwn;
    std::string_view log_event;      // e.g. runtime_redirect / bundled_runtime_unavailable
    std::string_view reason;         // empty when not a refusal
    std::string_view feature;        // frame_generation / super_resolution / ray_reconstruction
    std::string_view expected_sha256;
    std::string_view expected_version;
    bool game_runtime_used = false;
};

inline constexpr std::string_view redirectEvent(Kind kind) noexcept {
    switch (kind) {
        case Kind::SuperResolution: return "sr_runtime_redirect";
        case Kind::RayReconstruction: return "rr_runtime_redirect";
        default: return "runtime_redirect";
    }
}

inline std::string_view refusalEvent(Kind kind, RuntimeMode mode) noexcept {
    if (mode == RuntimeMode::External) return "external_runtime_rejected";
    if (mode == RuntimeMode::Pinned) {
        if (kind == Kind::SuperResolution) return "sr_pinned_runtime_rejected";
        return "pinned_runtime_rejected";
    }
    switch (kind) {
        case Kind::SuperResolution: return "sr_runtime_unavailable";
        case Kind::RayReconstruction: return "rr_runtime_unavailable";
        default: return "bundled_runtime_unavailable";
    }
}

inline constexpr SelectedSource selectedForMode(RuntimeMode mode) noexcept {
    switch (mode) {
        case RuntimeMode::Bundled: return SelectedSource::Bundled;
        case RuntimeMode::External: return SelectedSource::External;
        case RuntimeMode::Pinned: return SelectedSource::Pinned;
    }
    return SelectedSource::Bundled;
}

// Pure decision for one intercepted LoadLibrary request.
//   - non-compute requests, DONT_RESOLVE and datafile/image-resource flags pass
//     through unchanged;
//   - Bundled/External/Pinned must present a file whose SHA-256 equals the
//     runtime this build's backend serves. A missing or mismatched file is
//     refused, never replaced by the game's own runtime (C42/C99);
//   - Ray Reconstruction keeps its older rule when Bundled is missing/wrong:
//     the game's own snippet is kept (rr_runtime_unavailable).
inline Decision decide(const DecisionInput& input) {
    Decision out;
    out.feature = kindName(input.request.kind);
    out.expected_sha256 = input.expected_sha256;
    out.expected_version = input.expected_version;
    if (!input.request.isComputeRequest()) {
        out.action = Action::PassThrough;
        return out;
    }
    if (input.request.dont_resolve) {
        out.action = Action::PassThrough;
        out.reason = "dont_resolve_dll_references";
        return out;
    }
    if (input.request.datafile) {
        out.action = Action::PassThrough;
        out.reason = "datafile";
        return out;
    }

    const bool present = input.resolved_exists && !input.sha256.empty();
    const bool hash_ok = present && input.sha256 == input.expected_sha256;
    if (present && hash_ok && input.runtime_model_can_serve) {
        out.action = Action::Substitute;
        out.selected = selectedForMode(input.mode);
        out.log_event = redirectEvent(input.request.kind);
        return out;
    }

    out.log_event = refusalEvent(input.request.kind, input.mode);
    out.reason = !present ? "missing" : (!hash_ok ? "sha256_mismatch"
                                                  : "backend_cannot_serve_runtime");
    out.expected_sha256 = input.expected_sha256;
    out.expected_version = input.expected_version;

    if (input.request.kind == Kind::RayReconstruction &&
        input.mode == RuntimeMode::Bundled) {
        // RR's documented rule for the packaged snippet: keep the game's own
        // Ray Reconstruction rather than refusing the load.
        out.action = Action::PassThrough;
        out.selected = SelectedSource::GameOwn;
        out.game_runtime_used = true;
        return out;
    }

    out.action = Action::Refuse;
    out.selected = SelectedSource::GameOwn;
    return out;
}

} // namespace dlssg::runtimeRequest
