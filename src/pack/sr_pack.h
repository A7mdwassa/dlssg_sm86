#pragma once

#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "common/json_lite.h"
#include "set_summary.h"
#include "sha256.h"
#include "util.h"

namespace srPack {

enum class Kind { Sr, Rr };

inline constexpr std::string_view kSrTool = "dlssg sr kernel pack";
inline constexpr std::string_view kRrTool = "dlssg rr kernel pack";
inline constexpr std::string_view kSrRuntimeVersion = "310_9_16";
inline constexpr std::string_view kRrRuntimeVersion = "310.9.0.0";
inline constexpr std::string_view kSrRuntimeSha =
    "858ccff96360c3098db9264cd6f13d04a027e09b6ce7ad5bbc297570e824b4f2";
inline constexpr std::string_view kRrRuntimeSha =
    "8be37e0da7a04852a84e45315f7d231ca59a3c3c71f6b4ea9680e883966b3cbf";

inline constexpr std::string_view defaultRuntimeSha(Kind kind) noexcept {
    return kind == Kind::Sr ? kSrRuntimeSha : kRrRuntimeSha;
}
inline constexpr std::string_view defaultRuntimeVersion(Kind kind) noexcept {
    return kind == Kind::Sr ? kSrRuntimeVersion : kRrRuntimeVersion;
}
inline constexpr std::string_view toolFor(Kind kind) noexcept {
    return kind == Kind::Sr ? kSrTool : kRrTool;
}

struct IndexRef {
    std::uint64_t bytes = 0;
    std::string sha256;
};

struct ResourceRow {
    std::uint32_t id = 0;
    std::uint64_t bytes = 0;
    std::string sha256;
    std::string encoding; // "raw" or "zlib"
    std::uint64_t stored_bytes = 0;
    std::string stored_sha256;
};

struct FileRow {
    std::string path;
    std::uint32_t resource = 0;
};

struct Manifest {
    std::string tool;
    std::string id;
    std::uint32_t schema = 0;
    std::string runtime_version;
    std::string runtime_sha256;
    std::vector<std::uint32_t> device_sms;
    std::vector<std::string> sets;
    IndexRef index;
    std::vector<ResourceRow> resources;
    std::vector<FileRow> files;
};

struct Index {
    std::string tool;
    std::uint32_t schema = 0;
    std::string runtime_version;
    std::string runtime_sha256;
    std::vector<std::string> sets;
    setSummary::GateSummary gate_summary;
};

struct OpenResult {
    bool ok = false;
    std::string reason;
    std::string detail;
    Manifest manifest;
    Index index;
    std::string manifest_id;
};

namespace detail {

inline bool parseStringArray(const json_lite::Value& parent, std::string_view key,
                             bool required, std::vector<std::string>& out,
                             std::string& why) {
    out.clear();
    const json_lite::Value* value = parent.find(key);
    if (value == nullptr) {
        if (required) {
            why = "the MANIFEST lists no " + std::string(key);
            return false;
        }
        return true;
    }
    if (!value->isArray()) {
        why = std::string(key) + " is not a list";
        return false;
    }
    std::set<std::string> seen;
    for (const auto& item : value->array_value) {
        if (!item.isString()) {
            why = "a set name is not a string";
            return false;
        }
        if (!seen.insert(item.string_value).second) {
            why = "duplicate entry: " + item.string_value;
            return false;
        }
        out.push_back(item.string_value);
    }
    return true;
}

inline bool parseUintArray(const json_lite::Value& parent, std::string_view key,
                           std::vector<std::uint32_t>& out, std::string& why) {
    const json_lite::Value* value = parent.find(key);
    if (value == nullptr) {
        why = std::string(key) + " is not a list";
        return false;
    }
    if (!value->isArray() || value->array_value.empty()) {
        why = std::string(key) + " is not a non-empty list";
        return false;
    }
    std::set<std::uint32_t> seen;
    for (const auto& item : value->array_value) {
        std::uint32_t number = 0;
        if (!dlssg::packutil::getUint32Value(item, number)) {
            why = "device_sms holds something that is not a number";
            return false;
        }
        if (!seen.insert(number).second) {
            why = "device_sms names an architecture twice";
            return false;
        }
        out.push_back(number);
    }
    return true;
}

} // namespace detail

inline OpenResult parseManifest(std::string_view manifestBytes, Kind kind,
                                std::string_view expectedRuntimeSha = {}) {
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

    if (const auto* id = root.find("id"); id != nullptr && id->isString()) {
        result.manifest_id = id->string_value;
    }

    Manifest& manifest = result.manifest;
    if (!dlssg::packutil::getString(root, "tool", manifest.tool)) {
        return fail("tool", "the MANIFEST has no tool");
    }
    if (manifest.tool != toolFor(kind)) {
        return fail("tool", "the MANIFEST's tool is not \"" +
                                std::string(toolFor(kind)) + "\"");
    }
    if (!dlssg::packutil::getUint32(root, "schema", manifest.schema)) {
        return fail("schema", "the MANIFEST has no schema");
    }
    if (manifest.schema != 2) {
        return fail("schema", "the MANIFEST is schema " + std::to_string(manifest.schema));
    }
    if (!dlssg::packutil::requireNonEmptyString(root, "id", manifest.id)) {
        return fail("structure", "the MANIFEST has no id");
    }
    if (!dlssg::packutil::requireNonEmptyString(root, "runtime_version",
                                                manifest.runtime_version)) {
        return fail("structure", "the MANIFEST names no snippet version");
    }
    if (!dlssg::packutil::getString(root, "runtime_sha256", manifest.runtime_sha256) ||
        !dlssg::packutil::isLowerHexSha256(manifest.runtime_sha256)) {
        return fail("structure", "the MANIFEST names no snippet (runtime_sha256)");
    }
    const std::string expected_sha =
        expectedRuntimeSha.empty() ? std::string(defaultRuntimeSha(kind))
                                   : std::string(expectedRuntimeSha);
    if (manifest.runtime_sha256 != expected_sha ||
        manifest.runtime_version != defaultRuntimeVersion(kind)) {
        if (kind == Kind::Rr) {
            return fail("runtime",
                        "the set was built for another ray-reconstruction snippet "
                        "(runtime_sha256 is not 310.9.0.0's)");
        }
        return fail("runtime", "the MANIFEST was built for another super-resolution snippet");
    }

    std::string why;
    if (!detail::parseUintArray(root, "device_sms", manifest.device_sms, why)) {
        return fail("structure", why);
    }
    const json_lite::Value* sets = dlssg::packutil::arrayField(root, "sets");
    if (sets == nullptr || sets->array_value.empty()) {
        return fail("structure", "the MANIFEST lists no sets");
    }
    for (const auto& item : sets->array_value) {
        if (!item.isString()) {
            return fail("structure", "a set name is not a string");
        }
        if (!dlssg::packutil::isSafeSetDirectoryName(item.string_value)) {
            return fail("structure", "\"" + item.string_value +
                                         "\" is not a set directory name");
        }
        for (const auto& existing : manifest.sets) {
            if (existing == item.string_value) {
                return fail("structure", "duplicate set name: " + item.string_value);
            }
        }
        manifest.sets.push_back(item.string_value);
    }

    const json_lite::Value* index = dlssg::packutil::objectField(root, "index");
    if (index == nullptr) {
        return fail("index", "the MANIFEST does not describe its INDEX");
    }
    if (!dlssg::packutil::getUint64(*index, "bytes", manifest.index.bytes) ||
        manifest.index.bytes == 0 ||
        !dlssg::packutil::getString(*index, "sha256", manifest.index.sha256) ||
        !dlssg::packutil::isLowerHexSha256(manifest.index.sha256)) {
        return fail("index", "the INDEX entry needs bytes and a sha256");
    }

    const json_lite::Value* resources = dlssg::packutil::arrayField(root, "resources");
    if (resources == nullptr || resources->array_value.empty()) {
        return fail("structure", "the MANIFEST lists no resources");
    }
    std::set<std::uint32_t> resource_ids;
    for (const auto& item : resources->array_value) {
        if (!item.isObject()) return fail("structure", "resource row is not an object");
        ResourceRow row;
        if (!dlssg::packutil::getUint32(item, "id", row.id) || row.id == 0 ||
            !dlssg::packutil::getUint64(item, "bytes", row.bytes) || row.bytes == 0 ||
            !dlssg::packutil::getString(item, "sha256", row.sha256) ||
            !dlssg::packutil::isLowerHexSha256(row.sha256)) {
            return fail("structure", "a resource row needs id, bytes and a sha256");
        }
        if (!resource_ids.insert(row.id).second) {
            return fail("structure", "duplicate resource id " + std::to_string(row.id));
        }
        row.encoding = "raw";
        if (const auto* encoding = item.find("encoding")) {
            if (!encoding->isString()) {
                return fail("structure", "resource " + std::to_string(row.id) +
                                             " encoding is not a string");
            }
            row.encoding = encoding->string_value;
        }
        if (row.encoding == "zlib") {
            if (!dlssg::packutil::getUint64(item, "stored_bytes", row.stored_bytes) ||
                row.stored_bytes == 0 ||
                !dlssg::packutil::getString(item, "stored_sha256", row.stored_sha256) ||
                !dlssg::packutil::isLowerHexSha256(row.stored_sha256)) {
                return fail("structure", "compressed resource " + std::to_string(row.id) +
                                             " needs nonzero stored_bytes");
            }
        } else if (row.encoding == "raw" || row.encoding == "none") {
            row.stored_bytes = row.bytes;
            row.stored_sha256 = row.sha256;
            if (item.contains("stored_bytes") || item.contains("stored_sha256")) {
                if (!dlssg::packutil::getUint64(item, "stored_bytes", row.stored_bytes) ||
                    row.stored_bytes == 0 ||
                    !dlssg::packutil::getString(item, "stored_sha256", row.stored_sha256) ||
                    !dlssg::packutil::isLowerHexSha256(row.stored_sha256)) {
                    return fail("structure", "uncompressed resource " +
                                                 std::to_string(row.id) +
                                                 " needs valid stored fields");
                }
            }
        } else {
            return fail("structure", "resource " + std::to_string(row.id) +
                                         " has unsupported encoding");
        }
        manifest.resources.push_back(std::move(row));
    }

    const json_lite::Value* files = dlssg::packutil::arrayField(root, "files");
    if (files == nullptr || files->array_value.empty()) {
        return fail("structure", "the MANIFEST lists no files");
    }
    std::set<std::string> paths;
    std::set<std::string> sets_with_files;
    for (const auto& item : files->array_value) {
        if (!item.isObject()) return fail("structure", "file row is not an object");
        FileRow row;
        if (!dlssg::packutil::requireNonEmptyString(item, "path", row.path) ||
            !dlssg::packutil::getUint32(item, "resource", row.resource)) {
            return fail("structure", "a file row needs a path and a resource");
        }
        std::string path_why;
        if (!dlssg::packutil::isSafePackRelativePath(row.path, path_why)) {
            return fail("structure", "\"" + row.path +
                                         "\" is not a relative path inside the pack (" +
                                         path_why + ")");
        }
        bool in_set = false;
        std::string owning_set;
        for (const auto& set : manifest.sets) {
            if (dlssg::packutil::pathIsInsideSet(row.path, set)) {
                in_set = true;
                owning_set = set;
                break;
            }
        }
        if (!in_set) {
            return fail("structure", "\"" + row.path + "\" is not inside a listed set");
        }
        if (!paths.insert(row.path).second) {
            return fail("structure", "duplicate file path: " + row.path);
        }
        if (resource_ids.count(row.resource) == 0) {
            return fail("structure", "resource id " + std::to_string(row.resource) +
                                         " is not in the pack");
        }
        sets_with_files.insert(owning_set);
        manifest.files.push_back(std::move(row));
    }
    for (const auto& set : manifest.sets) {
        if (sets_with_files.count(set) == 0) {
            return fail("structure", "the MANIFEST lists no files for set " + set);
        }
    }
    result.ok = true;
    return result;
}

inline OpenResult parseIndex(std::string_view indexBytes, Kind kind,
                             std::string_view expectedRuntimeSha = {}) {
    OpenResult result;
    auto fail = [&](std::string detail) -> OpenResult {
        result.ok = false;
        result.reason = "index";
        result.detail = std::move(detail);
        return result;
    };
    const std::string expected =
        expectedRuntimeSha.empty() ? std::string(defaultRuntimeSha(kind))
                                   : std::string(expectedRuntimeSha);
    const auto summary = setSummary::gate_summary(indexBytes, expected);
    if (!summary.ok) {
        return fail(summary.detail.empty() ? summary.reason : summary.detail);
    }
    Index& index = result.index;
    index.tool = summary.tool;
    index.schema = summary.schema;
    index.runtime_version = summary.runtime_version;
    index.runtime_sha256 = summary.runtime_sha256;
    index.sets = summary.sets;
    index.gate_summary = summary.summary;
    result.ok = true;
    return result;
}

inline OpenResult open(std::string_view manifestBytes, std::string_view indexBytes,
                       Kind kind = Kind::Sr, std::string_view expectedRuntimeSha = {}) {
    OpenResult result = parseManifest(manifestBytes, kind, expectedRuntimeSha);
    if (!result.ok) return result;
    auto fail = [&](std::string reason, std::string detail) -> OpenResult {
        result.ok = false;
        result.reason = std::move(reason);
        result.detail = std::move(detail);
        return result;
    };

    if (indexBytes.empty()) {
        return fail("index", "the INDEX resource is not in the pack");
    }
    if (indexBytes.size() != result.manifest.index.bytes) {
        return fail("index", "the INDEX entry needs bytes and a sha256");
    }
    if (dlssg::sha256::hexDigest(indexBytes) != result.manifest.index.sha256) {
        return fail("index", "the INDEX SHA-256 does not match the MANIFEST");
    }
    OpenResult parsed_index =
        parseIndex(indexBytes, kind, result.manifest.runtime_sha256);
    if (!parsed_index.ok) {
        if (parsed_index.detail == "the INDEX resource is not in the pack" ||
            parsed_index.detail.empty()) {
            parsed_index.detail = "the INDEX is not an index.json that lists sets";
        }
        return fail("index", parsed_index.detail);
    }
    if (parsed_index.index.runtime_sha256 != result.manifest.runtime_sha256 ||
        parsed_index.index.runtime_version != result.manifest.runtime_version) {
        return fail("index", "the INDEX is for another snippet");
    }
    std::set<std::string> manifest_sets(result.manifest.sets.begin(),
                                        result.manifest.sets.end());
    std::set<std::string> index_sets(parsed_index.index.sets.begin(),
                                     parsed_index.index.sets.end());
    if (manifest_sets != index_sets) {
        return fail("index", "the INDEX lists other sets than the MANIFEST");
    }
    result.index = std::move(parsed_index.index);
    result.ok = true;
    return result;
}

} // namespace srPack
