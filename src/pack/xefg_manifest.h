#pragma once

#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "common/json_lite.h"
#include "util.h"

namespace xefgPack {

enum class Kind { Model18, Model15, Perf };

inline constexpr std::string_view kModelTool = "dlssg xefg model pack";
inline constexpr std::string_view kPerfTool = "dlssg xefg perf pack";

struct Entry {
    std::string name;
    std::string kind; // "shader", "weight" or "cuda"
    std::uint64_t bytes = 0;
    std::string sha256;
};

struct Manifest {
    std::string tool;
    std::uint32_t schema = 0;
    std::string model;
    std::string source;
    std::string source_sha256;
    std::uint64_t files = 0;
    std::uint64_t bytes = 0;
    std::vector<Entry> entries;
};

struct OpenResult {
    bool ok = false;
    std::string reason;
    std::string detail;
    Manifest manifest;
};

namespace detail {

inline bool knownKind(std::string_view kind) {
    return kind == "shader" || kind == "weight" || kind == "cuda";
}

} // namespace detail

inline OpenResult open(std::string_view manifestBytes, Kind kind) {
    OpenResult result;
    auto fail = [&](std::string reason, std::string detail) -> OpenResult {
        result.ok = false;
        result.reason = std::move(reason);
        result.detail = std::move(detail);
        return result;
    };
    const auto parsed = json_lite::parse(manifestBytes);
    if (!parsed.ok) return fail("manifest_parse", parsed.error);
    const json_lite::Value& root = parsed.value;
    if (!root.isObject()) return fail("manifest_parse", "the MANIFEST is not a JSON object");

    Manifest& manifest = result.manifest;
    if (!dlssg::packutil::getString(root, "tool", manifest.tool)) {
        return fail("tool", "the MANIFEST has no tool");
    }
    const std::string expected_tool =
        kind == Kind::Perf ? std::string(kPerfTool) : std::string(kModelTool);
    if (manifest.tool != expected_tool) {
        return fail("tool", "the MANIFEST's tool is not \"" + expected_tool + "\"");
    }
    if (!dlssg::packutil::getUint32(root, "schema", manifest.schema)) {
        return fail("schema", "the MANIFEST has no schema");
    }
    if (manifest.schema != 1) {
        return fail("schema", "the MANIFEST is schema " + std::to_string(manifest.schema));
    }
    if (kind != Kind::Perf) {
        if (!dlssg::packutil::requireNonEmptyString(root, "model", manifest.model)) {
            return fail("structure", "the MANIFEST has no model");
        }
        if (!dlssg::packutil::requireNonEmptyString(root, "source", manifest.source)) {
            return fail("structure", "the MANIFEST has no source");
        }
        if (!dlssg::packutil::getString(root, "source_sha256", manifest.source_sha256) ||
            !dlssg::packutil::isLowerHexSha256(manifest.source_sha256)) {
            return fail("structure", "the MANIFEST has no valid source_sha256");
        }
    }
    if (!dlssg::packutil::getUint64(root, "files", manifest.files) ||
        !dlssg::packutil::getUint64(root, "bytes", manifest.bytes)) {
        return fail("structure", "the MANIFEST has no files/bytes totals");
    }
    const json_lite::Value* entries = dlssg::packutil::arrayField(root, "entries");
    if (entries == nullptr || entries->array_value.empty()) {
        return fail("structure", "the MANIFEST lists no entries");
    }
    std::set<std::string> names;
    std::uint64_t total_bytes = 0;
    for (const auto& item : entries->array_value) {
        if (!item.isObject()) return fail("structure", "entry row is not an object");
        Entry entry;
        if (!dlssg::packutil::requireNonEmptyString(item, "name", entry.name) ||
            !dlssg::packutil::isSafeResourceName(entry.name)) {
            return fail("structure", "entry has a malformed name");
        }
        if (!dlssg::packutil::requireNonEmptyString(item, "kind", entry.kind) ||
            !detail::knownKind(entry.kind)) {
            return fail("structure", "entry " + entry.name + " has an unknown kind");
        }
        if (!dlssg::packutil::getUint64(item, "bytes", entry.bytes) || entry.bytes == 0) {
            return fail("structure", "entry " + entry.name + " needs nonzero bytes");
        }
        if (!dlssg::packutil::getString(item, "sha256", entry.sha256) ||
            !dlssg::packutil::isLowerHexSha256(entry.sha256)) {
            return fail("structure", "entry " + entry.name + ": size or SHA-256 malformed");
        }
        const std::string upper = dlssg::packutil::upperAscii(entry.name);
        if (!names.insert(upper).second) {
            return fail("structure", "duplicate entry name: " + entry.name);
        }
        total_bytes += entry.bytes;
        manifest.entries.push_back(std::move(entry));
    }
    if (manifest.files != manifest.entries.size()) {
        return fail("structure", "the MANIFEST files count does not match its entries");
    }
    if (manifest.bytes != total_bytes) {
        return fail("structure", "the MANIFEST bytes total does not match its entries");
    }
    result.ok = true;
    return result;
}

inline OpenResult openModel18(std::string_view manifestBytes) {
    return open(manifestBytes, Kind::Model18);
}
inline OpenResult openModel15(std::string_view manifestBytes) {
    return open(manifestBytes, Kind::Model15);
}
inline OpenResult openPerf(std::string_view manifestBytes) {
    return open(manifestBytes, Kind::Perf);
}

} // namespace xefgPack
