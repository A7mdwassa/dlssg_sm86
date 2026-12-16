#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "common/json_lite.h"
#include "util.h"

namespace setSummary {

struct PresetSummary {
    std::vector<std::uint32_t> native_launches;
    bool widths_declared = false;

    bool operator==(const PresetSummary&) const = default;
};

struct SetSummary {
    std::string directory;
    std::string id;
    std::string family;
    std::string network;
    std::uint32_t feature_id = 0;
    std::string runtime_sha256;
    std::vector<std::uint32_t> allowed_device_sm;
    std::vector<std::uint32_t> native_launches;
    std::map<std::string, PresetSummary> presets;

    bool declaresSm(std::uint32_t sm) const noexcept {
        for (const auto value : allowed_device_sm) {
            if (value == sm) return true;
        }
        return false;
    }

    bool operator==(const SetSummary&) const = default;
};

struct GateSummary {
    std::uint32_t schema = 1;
    std::vector<SetSummary> sets;

    bool operator==(const GateSummary&) const = default;
};

struct Result {
    bool ok = false;
    std::string reason;
    std::string detail;
    GateSummary summary;
    std::string tool;
    std::uint32_t schema = 0;
    std::string runtime_version;
    std::string runtime_sha256;
    std::vector<std::string> sets;
};

namespace detail {

inline bool parseLaunchList(const json_lite::Value& object, std::string_view key,
                            bool required, std::vector<std::uint32_t>& out,
                            std::string& why) {
    out.clear();
    const json_lite::Value* value = object.find(key);
    if (value == nullptr) {
        if (required) {
            why = std::string(key) + " is not a list of launch ordinals";
            return false;
        }
        return true;
    }
    if (!value->isArray()) {
        why = std::string(key) + " is not a list of launch ordinals";
        return false;
    }
    std::set<std::uint32_t> seen;
    for (const auto& item : value->array_value) {
        std::uint32_t ordinal = 0;
        if (!dlssg::packutil::getUint32Value(item, ordinal)) {
            why = std::string(key) + " holds something that is not a launch ordinal";
            return false;
        }
        if (!seen.insert(ordinal).second) {
            why = std::string(key) + " names a launch ordinal twice";
            return false;
        }
        out.push_back(ordinal);
    }
    return true;
}

inline bool parseSetSummary(const json_lite::Value& item, const std::string& top_runtime_sha,
                            SetSummary& out, std::string& why) {
    if (!item.isObject()) {
        why = "gate_summary set is not an object";
        return false;
    }
    if (!dlssg::packutil::requireNonEmptyString(item, "directory", out.directory) ||
        !dlssg::packutil::isSafeSetDirectoryName(out.directory)) {
        why = std::string("\"") + out.directory + "\" is not a set directory name";
        return false;
    }
    if (!dlssg::packutil::requireNonEmptyString(item, "id", out.id)) {
        why = "the set " + out.directory + " has no id";
        return false;
    }
    if (!dlssg::packutil::requireNonEmptyString(item, "family", out.family)) {
        why = "the set " + out.directory + " has no family";
        return false;
    }
    if (!dlssg::packutil::requireNonEmptyString(item, "network", out.network)) {
        why = "the set " + out.directory + " has no network";
        return false;
    }
    if (!dlssg::packutil::getUint32(item, "feature_id", out.feature_id)) {
        why = "the set " + out.directory + " has no feature_id";
        return false;
    }
    if (!dlssg::packutil::getString(item, "runtime_sha256", out.runtime_sha256) ||
        !dlssg::packutil::isLowerHexSha256(out.runtime_sha256)) {
        why = "the set does not name the snippet it was built for (no runtime_sha256)";
        return false;
    }
    if (!top_runtime_sha.empty() && out.runtime_sha256 != top_runtime_sha) {
        why = "the set was built for another snippet (runtime_sha256 mismatch)";
        return false;
    }
    const json_lite::Value* sms = dlssg::packutil::arrayField(item, "allowed_device_sm");
    if (sms == nullptr || sms->array_value.empty()) {
        why = "the set names no architecture";
        return false;
    }
    std::set<std::uint32_t> seen_sm;
    for (const auto& value : sms->array_value) {
        std::uint32_t sm = 0;
        if (!dlssg::packutil::getUint32Value(value, sm) || sm == 0) {
            why = "device_sms holds something that is not a number";
            return false;
        }
        if (!seen_sm.insert(sm).second) {
            why = "allowed_device_sm names an architecture twice";
            return false;
        }
        out.allowed_device_sm.push_back(sm);
    }
    if (!parseLaunchList(item, "native_launches", false, out.native_launches, why)) {
        return false;
    }
    const json_lite::Value* presets = dlssg::packutil::objectField(item, "presets");
    if (presets == nullptr || presets->objectSize() == 0) {
        why = "set.json has no presets object";
        return false;
    }
    for (std::size_t i = 0; i < presets->objectSize(); ++i) {
        const std::string& preset_name = presets->object_keys[i];
        const json_lite::Value& preset_value = presets->object_values[i];
        if (preset_name.empty()) {
            why = "preset name is empty";
            return false;
        }
        if (!preset_value.isObject()) {
            why = "preset " + preset_name + " is not an object";
            return false;
        }
        PresetSummary preset;
        if (!parseLaunchList(preset_value, "native_launches", true,
                             preset.native_launches, why)) {
            return false;
        }
        if (!dlssg::packutil::getBool(preset_value, "widths_declared",
                                      preset.widths_declared)) {
            why = "preset " + preset_name + " has no widths_declared bool";
            return false;
        }
        out.presets.emplace(preset_name, std::move(preset));
    }
    return true;
}

} // namespace detail

// Parses the pack INDEX / directory index.json document and extracts the
// gate_summary. Unknown JSON fields are tolerated per schema.
inline Result gate_summary(std::string_view jsonBytes,
                           std::string_view expectedRuntimeSha = {}) {
    Result result;
    auto fail = [&](std::string reason, std::string detail) -> Result {
        result.ok = false;
        result.reason = std::move(reason);
        result.detail = std::move(detail);
        return result;
    };

    const auto parsed = json_lite::parse(jsonBytes);
    if (!parsed.ok) return fail("manifest_parse", parsed.error);
    const json_lite::Value& root = parsed.value;
    if (!root.isObject()) return fail("manifest_parse", "the INDEX is not a JSON object");

    if (!dlssg::packutil::getString(root, "tool", result.tool)) {
        return fail("tool", "the MANIFEST's tool is not \"dlss sm86 kernel set pack\"");
    }
    if (result.tool != "dlss sm86 kernel set pack") {
        return fail("tool", "the MANIFEST's tool is not \"dlss sm86 kernel set pack\"");
    }
    if (!dlssg::packutil::getUint32(root, "schema", result.schema)) {
        return fail("schema", "the MANIFEST has no schema");
    }
    if (result.schema != 1) {
        return fail("schema", "the MANIFEST is schema " + std::to_string(result.schema));
    }
    if (!dlssg::packutil::requireNonEmptyString(root, "runtime_version",
                                                result.runtime_version)) {
        return fail("structure", "the MANIFEST names no snippet version");
    }
    if (!dlssg::packutil::getString(root, "runtime_sha256", result.runtime_sha256) ||
        !dlssg::packutil::isLowerHexSha256(result.runtime_sha256)) {
        return fail("structure", "the MANIFEST names no snippet (runtime_sha256)");
    }
    if (!expectedRuntimeSha.empty() && result.runtime_sha256 != expectedRuntimeSha) {
        return fail("runtime", "the pack was built for another snippet (runtime_sha256 mismatch)");
    }

    const json_lite::Value* sets = dlssg::packutil::arrayField(root, "sets");
    if (sets == nullptr || sets->array_value.empty()) {
        return fail("structure", "the MANIFEST lists no sets");
    }
    std::set<std::string> listed;
    for (const auto& item : sets->array_value) {
        if (!item.isString()) {
            return fail("structure", "a set name is not a string");
        }
        if (!dlssg::packutil::isSafeSetDirectoryName(item.string_value)) {
            return fail("structure", "\"" + item.string_value +
                                         "\" is not a set directory name");
        }
        if (!listed.insert(item.string_value).second) {
            return fail("structure", "duplicate set name: " + item.string_value);
        }
        result.sets.push_back(item.string_value);
    }

    const json_lite::Value* summary = dlssg::packutil::objectField(root, "gate_summary");
    if (summary == nullptr) {
        return fail("structure", "the INDEX is not an index.json that lists sets");
    }
    if (!dlssg::packutil::getUint32(*summary, "schema", result.summary.schema)) {
        return fail("structure", "gate_summary has no schema");
    }
    if (result.summary.schema != 1) {
        return fail("structure", "gate_summary schema is not 1");
    }
    const json_lite::Value* summary_sets = dlssg::packutil::arrayField(*summary, "sets");
    if (summary_sets == nullptr || summary_sets->array_value.empty()) {
        return fail("structure", "the MANIFEST lists no sets");
    }
    std::set<std::string> directories;
    for (const auto& item : summary_sets->array_value) {
        SetSummary entry;
        std::string why;
        if (!detail::parseSetSummary(item, result.runtime_sha256, entry, why)) {
            return fail("structure", why);
        }
        if (!directories.insert(entry.directory).second) {
            return fail("structure", "duplicate gate_summary set " + entry.directory);
        }
        if (listed.count(entry.directory) == 0) {
            return fail("structure", "the INDEX lists other sets than the MANIFEST");
        }
        result.summary.sets.push_back(std::move(entry));
    }
    if (directories.size() != listed.size()) {
        return fail("structure", "the INDEX lists other sets than the MANIFEST");
    }
    result.ok = true;
    return result;
}

enum class LocationKind { Missing, PackDll, Directory };

struct Location {
    LocationKind kind = LocationKind::Missing;
    std::string path;       // configured path as given
    std::string pack_dll;   // resolved pack DLL when kind == PackDll
    std::string index_json; // resolved index.json when kind == Directory
    std::string reason;     // why no pack/directory was found
};

// locate() implements the [SuperResolution]/[RayReconstruction] KernelSet rule:
// - a regular file is a pack DLL;
// - a directory holding <name>_kernels.dll is a pack even if a stale index.json
//   sits beside it;
// - any other directory is a directory pack requiring index.json;
// - everything else is missing.
inline Location locate(const std::string& configuredPath,
                       std::string_view packDllName = {}) {
    Location location;
    location.path = configuredPath;
    namespace fs = std::filesystem;
    std::error_code ec;
    if (configuredPath.empty()) {
        location.reason = "empty path";
        return location;
    }
    const fs::path configured(configuredPath);
    const auto status = fs::status(configured, ec);
    if (ec || !fs::exists(status)) {
        location.reason = "the file is not there";
        return location;
    }
    if (fs::is_regular_file(status)) {
        location.kind = LocationKind::PackDll;
        location.pack_dll = configuredPath;
        return location;
    }
    if (!fs::is_directory(status)) {
        location.reason = "not a directory or file";
        return location;
    }
    std::vector<std::string> names;
    if (!packDllName.empty()) {
        names.emplace_back(packDllName);
    } else {
        names = {"sr_kernels.dll", "rr_kernels.dll"};
    }
    for (const auto& name : names) {
        const fs::path candidate = configured / name;
        std::error_code candidate_ec;
        if (fs::is_regular_file(candidate, candidate_ec) && !candidate_ec) {
            location.kind = LocationKind::PackDll;
            location.pack_dll = candidate.string();
            return location;
        }
    }
    const fs::path index = configured / "index.json";
    std::error_code index_ec;
    if (fs::is_regular_file(index, index_ec) && !index_ec) {
        location.kind = LocationKind::Directory;
        location.index_json = index.string();
        return location;
    }
    location.reason = "no kernel pack DLL or index.json in the directory";
    return location;
}

} // namespace setSummary
