#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "common/json_lite.h"
#include "set_summary.h"
#include "sha256.h"
#include "sr_pack.h"
#include "util.h"

namespace kernelSet {

struct PresetInfo {
    std::uint32_t preset_id = 0;
    bool folded = false;
    bool widths_declared = true;
    bool native_launches_present = false;
    std::string kernels;
    std::string images;
    std::vector<std::string> auxiliary;
    std::vector<std::uint32_t> native_launches;
};

struct LoadedSet {
    std::string directory;
    std::string id;
    std::string family;
    std::string network;
    std::string runtime_version;
    std::string runtime_sha256;
    std::uint32_t schema = 0;
    std::uint32_t feature_id = 0;
    std::uint32_t network_launches = 0;
    bool has_top_level_native_launches = false;
    std::vector<std::uint32_t> allowed_device_sm;
    std::vector<std::uint32_t> native_launches;
    std::map<std::string, PresetInfo> presets;
    setSummary::SetSummary summary;
};

struct OpenResult {
    bool ok = false;
    std::string reason;
    std::string detail;
    std::vector<LoadedSet> sets;
    setSummary::GateSummary summary;
};

using ResourceReader = std::function<std::optional<std::string>(std::uint32_t)>;

namespace detail {

inline bool safeRelativeDirectory(std::string_view value) {
    if (value.empty()) return false;
    if (value.front() == '/' || value.find('\\') != std::string_view::npos) return false;
    std::string why;
    return dlssg::packutil::isSafePackRelativePath(value, why);
}

inline bool parseOrdinalList(const json_lite::Value& object, std::string_view key,
                             bool required, std::uint32_t network_launches,
                             std::vector<std::uint32_t>& out, bool& present,
                             std::string& why) {
    out.clear();
    present = false;
    const json_lite::Value* value = object.find(key);
    if (value == nullptr) {
        if (required) {
            why = "native_launches is not a list of launch ordinals";
            return false;
        }
        return true;
    }
    present = true;
    if (!value->isArray()) {
        why = "native_launches is not a list of launch ordinals";
        return false;
    }
    std::set<std::uint32_t> seen;
    for (const auto& item : value->array_value) {
        std::uint32_t ordinal = 0;
        if (!dlssg::packutil::getUint32Value(item, ordinal)) {
            why = "native_launches holds something that is not a launch ordinal";
            return false;
        }
        if (network_launches != 0 && ordinal >= network_launches) {
            why = "native_launches names ordinal " + std::to_string(ordinal) +
                  " outside 0.." + std::to_string(network_launches - 1);
            return false;
        }
        if (!seen.insert(ordinal).second) {
            why = "native_launches names ordinal " + std::to_string(ordinal) + " twice";
            return false;
        }
        out.push_back(ordinal);
    }
    if (network_launches != 0 && out.size() == network_launches) {
        why = "native_launches names every launch: a set that replaces nothing is not a kernel set";
        return false;
    }
    return true;
}

inline bool parseSetJson(std::string_view bytes, srPack::Kind kind,
                         const std::string& directory,
                         const std::string& expected_runtime_sha,
                         const std::string& expected_runtime_version,
                         LoadedSet& out, std::string& why) {
    const auto parsed = json_lite::parse(bytes);
    if (!parsed.ok) {
        why = "set.json parse: " + parsed.error;
        return false;
    }
    const json_lite::Value& root = parsed.value;
    if (!root.isObject()) {
        why = "set.json is not a JSON object";
        return false;
    }
    std::string tool;
    if (!dlssg::packutil::getString(root, "tool", tool) ||
        tool != "dlss sm86 kernel set") {
        why = "set.json is not a dlss sm86 kernel set";
        return false;
    }
    if (!dlssg::packutil::getUint32(root, "schema", out.schema) || out.schema != 1) {
        why = "set.json schema is not 1";
        return false;
    }
    if (!dlssg::packutil::requireNonEmptyString(root, "id", out.id)) {
        why = "set.json has no id";
        return false;
    }
    if (!dlssg::packutil::requireNonEmptyString(root, "runtime_version",
                                                out.runtime_version) ||
        !dlssg::packutil::getString(root, "runtime_sha256", out.runtime_sha256) ||
        !dlssg::packutil::isLowerHexSha256(out.runtime_sha256)) {
        why = "the set does not name the snippet it was built for (no runtime_sha256)";
        return false;
    }
    if (!expected_runtime_sha.empty() && out.runtime_sha256 != expected_runtime_sha) {
        why = "the set was built for another snippet (runtime_sha256 mismatch)";
        return false;
    }
    if (!expected_runtime_version.empty() && out.runtime_version != expected_runtime_version) {
        why = "the set was built for another snippet version";
        return false;
    }
    if (!dlssg::packutil::requireNonEmptyString(root, "family", out.family)) {
        why = "set.json has no family";
        return false;
    }
    const json_lite::Value* sms = dlssg::packutil::arrayField(root, "allowed_device_sm");
    if (sms == nullptr || sms->array_value.empty()) {
        why = "the set names no architecture";
        return false;
    }
    std::set<std::uint32_t> seen_sm;
    for (const auto& item : sms->array_value) {
        std::uint32_t sm = 0;
        if (!dlssg::packutil::getUint32Value(item, sm) || sm == 0) {
            why = "device_sms holds something that is not a number";
            return false;
        }
        if (!seen_sm.insert(sm).second) {
            why = "allowed_device_sm names an architecture twice";
            return false;
        }
        out.allowed_device_sm.push_back(sm);
    }
    if (!dlssg::packutil::getUint32(root, "network_launches", out.network_launches) ||
        out.network_launches == 0) {
        why = "set.json declares no network_launches";
        return false;
    }
    if (!parseOrdinalList(root, "native_launches", false, out.network_launches,
                          out.native_launches, out.has_top_level_native_launches, why)) {
        return false;
    }
    out.network = kind == srPack::Kind::Sr ? "lm" : "rr2";
    out.feature_id = kind == srPack::Kind::Sr ? 1u : 13u;
    if (const auto* network = root.find("network")) {
        if (!network->isString() || network->string_value.empty()) {
            why = "set.json network is not a string";
            return false;
        }
        out.network = network->string_value;
    }
    if (root.contains("feature_id") &&
        !dlssg::packutil::getUint32(root, "feature_id", out.feature_id)) {
        why = "set.json feature_id is not a number";
        return false;
    }
    const json_lite::Value* presets = dlssg::packutil::objectField(root, "presets");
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
        PresetInfo preset;
        if (!dlssg::packutil::getUint32(preset_value, "preset_id", preset.preset_id)) {
            why = "preset " + preset_name + " has no preset_id";
            return false;
        }
        if (!dlssg::packutil::optBool(preset_value, "folded", false, preset.folded)) {
            why = "preset " + preset_name + " folded is not a bool";
            return false;
        }
        if (!dlssg::packutil::requireNonEmptyString(preset_value, "kernels",
                                                    preset.kernels) ||
            !safeRelativeDirectory(preset.kernels)) {
            why = "kernels path escapes the set directory";
            return false;
        }
        if (!dlssg::packutil::requireNonEmptyString(preset_value, "images",
                                                    preset.images) ||
            !safeRelativeDirectory(preset.images)) {
            why = "images path escapes the set directory";
            return false;
        }
        if (const auto* auxiliary = preset_value.find("auxiliary")) {
            if (!auxiliary->isArray()) {
                why = "preset " + preset_name + " auxiliary is not a list";
                return false;
            }
            for (const auto& item : auxiliary->array_value) {
                if (!item.isString() || !dlssg::packutil::isSafeResourceName(item.string_value)) {
                    why = "preset " + preset_name + " has a malformed auxiliary name";
                    return false;
                }
                preset.auxiliary.push_back(item.string_value);
            }
        }
        if (!parseOrdinalList(preset_value, "native_launches", false,
                              out.network_launches, preset.native_launches,
                              preset.native_launches_present, why)) {
            return false;
        }
        if (!dlssg::packutil::optBool(preset_value, "widths_declared", true,
                                      preset.widths_declared)) {
            why = "preset " + preset_name + " widths_declared is not a bool";
            return false;
        }
        out.presets.emplace(preset_name, std::move(preset));
    }

    // Derive the gate summary exactly as scripts/perf/sr_pack.py does.
    out.directory = directory;
    out.summary = setSummary::SetSummary{};
    out.summary.directory = out.directory;
    out.summary.id = out.id;
    out.summary.family = out.family;
    out.summary.network = out.network;
    out.summary.feature_id = out.feature_id;
    out.summary.runtime_sha256 = out.runtime_sha256;
    out.summary.allowed_device_sm = out.allowed_device_sm;
    out.summary.native_launches = out.native_launches;
    for (const auto& [name, preset] : out.presets) {
        setSummary::PresetSummary ps;
        if (preset.native_launches_present) {
            ps.native_launches = preset.native_launches;
        } else {
            ps.native_launches = out.native_launches;
        }
        ps.widths_declared = preset.widths_declared;
        out.summary.presets.emplace(name, std::move(ps));
    }
    return true;
}

} // namespace detail

inline setSummary::GateSummary summarize(const std::vector<LoadedSet>& sets) {
    setSummary::GateSummary summary;
    summary.schema = 1;
    for (const auto& set : sets) {
        summary.sets.push_back(set.summary);
    }
    return summary;
}

inline OpenResult checkAgainstIndex(const std::vector<LoadedSet>& sets,
                                    const srPack::Index& index) {
    OpenResult result;
    result.sets = sets;
    result.summary = summarize(sets);
    auto fail = [&](std::string reason, std::string detail) -> OpenResult {
        result.ok = false;
        result.reason = std::move(reason);
        result.detail = std::move(detail);
        return result;
    };
    std::set<std::string> manifest_sets;
    for (const auto& set : sets) manifest_sets.insert(set.directory);
    std::set<std::string> index_sets(index.sets.begin(), index.sets.end());
    if (manifest_sets != index_sets) {
        return fail("index", "the INDEX lists other sets than the MANIFEST");
    }
    if (!(result.summary == index.gate_summary)) {
        return fail("index", "the gate_summary does not match the sets");
    }
    result.ok = true;
    return result;
}

inline OpenResult openKernelSets(const srPack::Manifest& manifest,
                                 const srPack::Index& index,
                                 const ResourceReader& readResource) {
    OpenResult result;
    auto fail = [&](std::string reason, std::string detail) -> OpenResult {
        result.ok = false;
        result.reason = std::move(reason);
        result.detail = std::move(detail);
        return result;
    };
    if (!readResource) {
        return fail("unmappable", "no resource source was provided");
    }

    std::map<std::uint32_t, std::string> decoded;
    for (const auto& resource : manifest.resources) {
        auto bytes = readResource(resource.id);
        if (!bytes.has_value()) {
            return fail("missing_resource",
                        "resource id " + std::to_string(resource.id) + " is not in the pack");
        }
        if (bytes->size() != resource.bytes) {
            return fail("resource_size", "resource " + std::to_string(resource.id) +
                                             ": the MANIFEST says " +
                                             std::to_string(resource.bytes) + " bytes");
        }
        if (dlssg::sha256::hexDigest(*bytes) != resource.sha256) {
            return fail("resource_size", "resource " + std::to_string(resource.id) +
                                             ": size or SHA-256 malformed");
        }
        decoded.emplace(resource.id, std::move(*bytes));
    }

    std::map<std::string, const std::string*> files;
    for (const auto& file : manifest.files) {
        auto it = decoded.find(file.resource);
        if (it == decoded.end()) {
            return fail("missing_resource",
                        "resource id " + std::to_string(file.resource) +
                            " is not in the pack");
        }
        if (!files.emplace(file.path, &it->second).second) {
            return fail("structure", "duplicate file path: " + file.path);
        }
    }

    const srPack::Kind kind =
        manifest.tool == srPack::kRrTool ? srPack::Kind::Rr : srPack::Kind::Sr;
    std::vector<LoadedSet> loaded;
    for (const auto& directory : manifest.sets) {
        const std::string set_path = directory + "/set.json";
        auto it = files.find(set_path);
        if (it == files.end()) {
            return fail("set", "no set.json here and no subdirectory with one");
        }
        LoadedSet set;
        std::string why;
        if (!detail::parseSetJson(*it->second, kind, directory,
                                  manifest.runtime_sha256, manifest.runtime_version,
                                  set, why)) {
            return fail("set", directory + ": " + why);
        }
        loaded.push_back(std::move(set));
    }
    return checkAgainstIndex(loaded, index);
}

inline OpenResult openKernelSetsDirectory(const std::string& rootPath,
                                          srPack::Kind kind = srPack::Kind::Sr,
                                          std::string_view expectedRuntimeSha = {}) {
    OpenResult result;
    auto fail = [&](std::string reason, std::string detail) -> OpenResult {
        result.ok = false;
        result.reason = std::move(reason);
        result.detail = std::move(detail);
        return result;
    };
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path root(rootPath);
    if (!fs::is_directory(root, ec) || ec) {
        return fail("unmappable", "the set directory is not there");
    }
    fs::path index_path = root / "index.json";
    if (!fs::is_regular_file(index_path, ec) || ec) {
        return fail("index", "the INDEX is not an index.json that lists sets");
    }
    std::ifstream index_stream(index_path, std::ios::binary);
    if (!index_stream) return fail("index", "the index.json could not be read");
    std::ostringstream index_buffer;
    index_buffer << index_stream.rdbuf();
    const std::string index_bytes = index_buffer.str();
    const std::string expected =
        expectedRuntimeSha.empty() ? std::string() : std::string(expectedRuntimeSha);
    const auto summary = setSummary::gate_summary(index_bytes, expected);
    if (!summary.ok) {
        return fail("index", summary.detail.empty() ? summary.reason : summary.detail);
    }

    std::vector<LoadedSet> loaded;
    for (const auto& directory : summary.sets) {
        if (!dlssg::packutil::isSafeSetDirectoryName(directory)) {
            return fail("set", "\"" + directory + "\" is not a set directory name");
        }
        const fs::path set_path = root / directory / "set.json";
        // Ensure the path stays inside root before opening.
        const fs::path normalized = set_path.lexically_normal();
        const fs::path root_normalized = root.lexically_normal();
        std::string rel_why;
        const std::string rel =
            normalized.lexically_relative(root_normalized).generic_string();
        if (!dlssg::packutil::isSafePackRelativePath(rel, rel_why)) {
            return fail("set", "set path escapes the set directory");
        }
        std::ifstream stream(set_path, std::ios::binary);
        if (!stream) return fail("set", "no set.json here and no subdirectory with one");
        std::ostringstream buffer;
        buffer << stream.rdbuf();
        LoadedSet set;
        std::string why;
        if (!detail::parseSetJson(buffer.str(), kind, directory,
                                  summary.runtime_sha256, summary.runtime_version,
                                  set, why)) {
            return fail("set", directory + ": " + why);
        }
        loaded.push_back(std::move(set));
    }
    result.summary = summarize(loaded);
    if (!(result.summary == summary.summary)) {
        return fail("index", "the gate_summary does not match the sets");
    }
    result.sets = std::move(loaded);
    result.ok = true;
    return result;
}

} // namespace kernelSet
