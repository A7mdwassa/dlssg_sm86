#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "common/json_lite.h"
#include "util.h"

namespace fgPack {

struct RuntimeRow {
    std::string version;
    std::string sha256;
};

struct ImageEntry {
    std::uint32_t id = 0;
    std::string kind; // "cubin" or "ptx"
    std::uint32_t sm = 0;
    std::uint64_t bytes = 0;
    std::string sha256;
};

struct ImageIds {
    std::uint32_t cubin = 0;
    std::uint32_t ptx = 0;
};

struct FamilyImages {
    ImageIds sm86;
    ImageIds sm75;
};

struct KernelRow {
    std::string blob_sha256;
    std::uint64_t blob_bytes = 0;
    std::vector<std::string> entries;
    std::vector<std::string> roles;
    FamilyImages images;
};

struct VariantRow {
    std::string source;
    std::uint32_t kind = 0;
    std::string entry;
    std::string label;
    FamilyImages images;
    std::uint32_t block_x = 0;
    std::array<std::uint32_t, 2> tile{0, 0};
    std::uint32_t cout = 0;
    std::uint32_t cpb = 0;
    std::uint32_t w_offset = 0;
    std::uint32_t h_offset = 0;
    std::uint32_t param_bytes = 0;
    std::uint32_t extra = 0;
};

struct PatchRow {
    std::string source;
    std::uint32_t kind = 0;
    std::string entry;
    std::string label;
    FamilyImages images;
    std::uint32_t block_x = 0;
    std::uint32_t param_bytes = 0;
};

struct ApproxRow {
    std::string source;
    std::string entry;
    std::uint32_t slot = 0;
    std::uint32_t mask_bit = 0;
    std::string label;
    bool in_default_mask = false;
    FamilyImages images;
    std::uint32_t block_x = 0;
    std::uint32_t param_bytes = 0;
};

struct ApproxSection {
    std::uint32_t slots = 0;
    std::uint32_t known_mask = 0;
    std::uint32_t default_mask = 0;
    std::vector<ApproxRow> rows;
};

struct DetailRow {
    std::string source;
    std::string entry;
    std::uint32_t slot = 0;
    std::string label;
    FamilyImages images;
    std::uint32_t block_x = 0;
    std::uint32_t param_bytes = 0;
};

struct DetailSection {
    std::uint32_t slots = 0;
    std::uint32_t weight_probe_slot = 0;
    std::uint32_t alpha_milli = 0;
    std::uint32_t gate_milli = 0;
    std::vector<DetailRow> rows;
};

struct Manifest {
    std::string tool;
    std::uint32_t schema = 0;
    std::uint32_t fusion_abi = 0;
    std::string model;
    std::string id;
    std::vector<RuntimeRow> runtimes;
    std::vector<std::uint32_t> targets;
    std::vector<ImageEntry> images;
    std::vector<KernelRow> kernels;
    std::vector<VariantRow> variants;
    std::vector<PatchRow> patches;
    ApproxSection approx;
    DetailSection detail_restore;
};

struct OpenResult {
    bool ok = false;
    std::string reason;
    std::string detail;
    Manifest manifest;
    // Diagnostic fields populated even when the pack is rejected, matching the
    // backend's kernel_pack log record.
    std::string manifest_id;
    std::string model;
    std::string schema;
    std::string fusion_abi;

    const ImageEntry* findImage(std::uint32_t id) const noexcept {
        for (const auto& image : manifest.images) {
            if (image.id == id) return &image;
        }
        return nullptr;
    }
};

namespace detail {

inline constexpr const char* kTool = "dlssg fg kernel pack";

inline const std::set<std::string>& knownRoles() {
    static const std::set<std::string> roles = {
        "upscale", "element_wise", "initial_merge", "pooling", "central_block",
    };
    return roles;
}

inline bool validKernelName(std::string_view name) {
    if (name.empty()) return false;
    for (char c : name) {
        const unsigned char uc = static_cast<unsigned char>(c);
        if (uc <= 0x20 || uc == 0x7F) return false;
    }
    return true;
}

inline bool parseImageIds(const json_lite::Value& object, std::uint32_t sm,
                          ImageIds& out, std::string& why) {
    const json_lite::Value* entry = object.find(std::to_string(sm));
    if (entry == nullptr || !entry->isObject()) {
        why = "images has no " + std::to_string(sm) + " family";
        return false;
    }
    if (!dlssg::packutil::getUint32(*entry, "cubin", out.cubin) ||
        !dlssg::packutil::getUint32(*entry, "ptx", out.ptx)) {
        why = "images." + std::to_string(sm) + " needs cubin and ptx ids";
        return false;
    }
    return true;
}

inline bool parseFamilyImages(const json_lite::Value& row, FamilyImages& out,
                              std::string& why) {
    const json_lite::Value* images = dlssg::packutil::objectField(row, "images");
    if (images == nullptr) {
        why = "row images is not an object";
        return false;
    }
    return parseImageIds(*images, 86, out.sm86, why) &&
           parseImageIds(*images, 75, out.sm75, why);
}

inline bool checkImageRef(const Manifest& manifest, std::uint32_t id,
                          const char* expected_kind, std::uint32_t expected_sm,
                          std::string& why) {
    if (id == 0) {
        why = "image id 0 is not in the image table";
        return false;
    }
    for (const auto& image : manifest.images) {
        if (image.id != id) continue;
        if (image.kind != expected_kind || image.sm != expected_sm) {
            why = "image " + std::to_string(id) + " is not a " + expected_kind +
                  " for sm " + std::to_string(expected_sm);
            return false;
        }
        return true;
    }
    why = "image " + std::to_string(id) + " is not in the image table";
    return false;
}

inline bool checkFamilyImages(const Manifest& manifest, const FamilyImages& images,
                              std::string& why) {
    return checkImageRef(manifest, images.sm86.cubin, "cubin", 86, why) &&
           checkImageRef(manifest, images.sm86.ptx, "ptx", 86, why) &&
           checkImageRef(manifest, images.sm75.cubin, "cubin", 75, why) &&
           checkImageRef(manifest, images.sm75.ptx, "ptx", 75, why);
}

inline bool parseImageTable(const Manifest& manifest, const json_lite::Value& root,
                            std::vector<ImageEntry>& out, std::string& why) {
    const json_lite::Value* images = dlssg::packutil::arrayField(root, "images");
    if (images == nullptr || images->array_value.empty()) {
        why = "the MANIFEST lists no resources";
        return false;
    }
    std::set<std::uint32_t> ids;
    out.reserve(images->array_value.size());
    for (const auto& item : images->array_value) {
        if (!item.isObject()) {
            why = "image row is not an object";
            return false;
        }
        ImageEntry entry;
        if (!dlssg::packutil::getUint32(item, "id", entry.id) || entry.id == 0) {
            why = "image id is missing or zero";
            return false;
        }
        if (!dlssg::packutil::getString(item, "kind", entry.kind) ||
            (entry.kind != "cubin" && entry.kind != "ptx")) {
            why = "image " + std::to_string(entry.id) + " has an unknown kind";
            return false;
        }
        if (!dlssg::packutil::getUint32(item, "sm", entry.sm) ||
            (entry.sm != 75 && entry.sm != 86)) {
            why = "image " + std::to_string(entry.id) + " has an invalid sm";
            return false;
        }
        if (!dlssg::packutil::getUint64(item, "bytes", entry.bytes) || entry.bytes == 0) {
            why = "image " + std::to_string(entry.id) + " needs a nonzero size";
            return false;
        }
        if (!dlssg::packutil::getString(item, "sha256", entry.sha256) ||
            !dlssg::packutil::isLowerHexSha256(entry.sha256)) {
            why = "image " + std::to_string(entry.id) + ": size or SHA-256 malformed";
            return false;
        }
        if (!ids.insert(entry.id).second) {
            why = "duplicate image id " + std::to_string(entry.id);
            return false;
        }
        out.push_back(std::move(entry));
    }
    (void)manifest;
    return true;
}

inline bool parseKernels(Manifest& manifest, const json_lite::Value& root,
                         std::set<std::string>& blobSources, std::string& why) {
    const json_lite::Value* kernels = dlssg::packutil::arrayField(root, "kernels");
    if (kernels == nullptr || kernels->array_value.empty()) {
        why = "the MANIFEST has no kernels";
        return false;
    }
    std::set<std::pair<std::string, std::uint64_t>> identities;
    manifest.kernels.reserve(kernels->array_value.size());
    for (const auto& item : kernels->array_value) {
        if (!item.isObject()) {
            why = "kernel row is not an object";
            return false;
        }
        KernelRow row;
        if (!dlssg::packutil::getString(item, "blob_sha256", row.blob_sha256) ||
            !dlssg::packutil::getUint64(item, "blob_bytes", row.blob_bytes)) {
            why = "missing blob identity";
            return false;
        }
        if (!dlssg::packutil::isLowerHexSha256(row.blob_sha256) || row.blob_bytes == 0) {
            why = "malformed blob identity";
            return false;
        }
        const json_lite::Value* entries = dlssg::packutil::arrayField(item, "entries");
        if (entries == nullptr || entries->array_value.empty()) {
            why = "kernel " + row.blob_sha256 + " has no entry names";
            return false;
        }
        std::set<std::string> row_names;
        for (const auto& entry : entries->array_value) {
            if (!entry.isString() || !validKernelName(entry.string_value)) {
                why = "kernel " + row.blob_sha256 + ": malformed entry name";
                return false;
            }
            if (!row_names.insert(entry.string_value).second) {
                why = "duplicate kernel name: " + entry.string_value;
                return false;
            }
            row.entries.push_back(entry.string_value);
        }
        if (const json_lite::Value* roles = dlssg::packutil::arrayField(item, "roles")) {
            for (const auto& role : roles->array_value) {
                if (!role.isString() || knownRoles().count(role.string_value) == 0) {
                    why = "kernel " + row.blob_sha256 + ": unknown role";
                    return false;
                }
                row.roles.push_back(role.string_value);
            }
        } else if (item.contains("roles")) {
            why = "kernel roles is not an array";
            return false;
        }
        if (!parseFamilyImages(item, row.images, why)) return false;
        if (!checkFamilyImages(manifest, row.images, why)) return false;
        if (!identities.insert({row.blob_sha256, row.blob_bytes}).second) {
            why = "two kernels share one blob identity";
            return false;
        }
        blobSources.insert(row.blob_sha256);
        manifest.kernels.push_back(std::move(row));
    }
    return true;
}

inline bool parseVariants(Manifest& manifest, const json_lite::Value& root,
                          const std::set<std::string>& blobSources, std::string& why) {
    const json_lite::Value* variants = dlssg::packutil::arrayField(root, "variants");
    if (variants == nullptr) return true;
    manifest.variants.reserve(variants->array_value.size());
    for (const auto& item : variants->array_value) {
        if (!item.isObject()) {
            why = "variant row is not an object";
            return false;
        }
        VariantRow row;
        if (!dlssg::packutil::getString(item, "source", row.source) ||
            !dlssg::packutil::isLowerHexSha256(row.source) ||
            blobSources.count(row.source) == 0) {
            why = "variant row has an unknown source kernel";
            return false;
        }
        if (!dlssg::packutil::getUint32(item, "kind", row.kind) ||
            !dlssg::packutil::getString(item, "entry", row.entry) || row.entry.empty() ||
            !dlssg::packutil::getString(item, "label", row.label) || row.label.empty()) {
            why = "variant row is missing kind, entry or label";
            return false;
        }
        if (!parseFamilyImages(item, row.images, why)) return false;
        if (!checkFamilyImages(manifest, row.images, why)) return false;
        if (!dlssg::packutil::getUint32(item, "block_x", row.block_x) || row.block_x == 0) {
            why = "variant " + row.label + " has no block_x";
            return false;
        }
        const json_lite::Value* tile = dlssg::packutil::arrayField(item, "tile");
        if (tile == nullptr || tile->array_value.size() != 2 ||
            !dlssg::packutil::getUint32Value(tile->array_value[0], row.tile[0]) ||
            !dlssg::packutil::getUint32Value(tile->array_value[1], row.tile[1]) ||
            row.tile[0] == 0 || row.tile[1] == 0) {
            why = "variant " + row.label + " has a malformed tile";
            return false;
        }
        if (!dlssg::packutil::getUint32(item, "cout", row.cout) ||
            !dlssg::packutil::getUint32(item, "cpb", row.cpb) ||
            !dlssg::packutil::getUint32(item, "w_offset", row.w_offset) ||
            !dlssg::packutil::getUint32(item, "h_offset", row.h_offset) ||
            !dlssg::packutil::getUint32(item, "param_bytes", row.param_bytes) ||
            !dlssg::packutil::getUint32(item, "extra", row.extra)) {
            why = "variant " + row.label + " is missing geometry fields";
            return false;
        }
        if (row.param_bytes == 0) {
            why = "variant " + row.label + ": param_bytes is zero";
            return false;
        }
        manifest.variants.push_back(std::move(row));
    }
    return true;
}

inline bool parsePatches(Manifest& manifest, const json_lite::Value& root,
                         const std::set<std::string>& blobSources, std::string& why) {
    const json_lite::Value* patches = dlssg::packutil::arrayField(root, "patches");
    if (patches == nullptr) return true;
    manifest.patches.reserve(patches->array_value.size());
    for (const auto& item : patches->array_value) {
        if (!item.isObject()) {
            why = "patch row is not an object";
            return false;
        }
        PatchRow row;
        if (!dlssg::packutil::getString(item, "source", row.source) ||
            !dlssg::packutil::isLowerHexSha256(row.source) ||
            blobSources.count(row.source) == 0) {
            why = "patch row has an unknown source kernel";
            return false;
        }
        if (!dlssg::packutil::getUint32(item, "kind", row.kind)) {
            why = "patch row is missing kind";
            return false;
        }
        if (row.kind != 20) {
            why = "an image patch is kind 20";
            return false;
        }
        if (!dlssg::packutil::getString(item, "entry", row.entry) || row.entry.empty() ||
            !dlssg::packutil::getString(item, "label", row.label) || row.label.empty()) {
            why = "patch row is missing entry or label";
            return false;
        }
        if (!parseFamilyImages(item, row.images, why)) return false;
        if (!checkFamilyImages(manifest, row.images, why)) return false;
        if (!dlssg::packutil::getUint32(item, "block_x", row.block_x) || row.block_x == 0 ||
            !dlssg::packutil::getUint32(item, "param_bytes", row.param_bytes) ||
            row.param_bytes == 0) {
            why = "patch " + row.label + " is missing block_x or param_bytes";
            return false;
        }
        manifest.patches.push_back(std::move(row));
    }
    return true;
}

inline bool parseIntArray(const json_lite::Value& parent, std::string_view key,
                          std::vector<std::uint32_t>& out, bool required,
                          std::string& why) {
    const json_lite::Value* value = parent.find(key);
    if (value == nullptr) {
        if (required) {
            why = "missing " + std::string(key);
            return false;
        }
        return true;
    }
    if (!value->isArray()) {
        why = std::string(key) + " is not a list";
        return false;
    }
    out.clear();
    for (const auto& item : value->array_value) {
        std::uint32_t v = 0;
        if (!dlssg::packutil::getUint32Value(item, v)) {
            why = std::string(key) + " holds something that is not a number";
            return false;
        }
        out.push_back(v);
    }
    return true;
}

inline bool parseApprox(Manifest& manifest, const json_lite::Value& root,
                        const std::set<std::string>& blobSources, std::string& why,
                        std::string& reason_out) {
    const json_lite::Value* approx = dlssg::packutil::objectField(root, "approx");
    if (approx == nullptr) {
        if (root.contains("approx")) {
            reason_out = "detail_constants";
            why = "approx is not an object";
            return false;
        }
        return true;
    }
    ApproxSection section;
    if (!dlssg::packutil::getUint32(*approx, "slots", section.slots) ||
        !dlssg::packutil::getUint32(*approx, "known_mask", section.known_mask) ||
        !dlssg::packutil::getUint32(*approx, "default_mask", section.default_mask)) {
        reason_out = "detail_constants";
        why = "approx needs slots, known_mask and default_mask";
        return false;
    }
    if (section.slots > 64) {
        reason_out = "detail_constants";
        why = "approx slots outside 0..64";
        return false;
    }
    const json_lite::Value* rows = dlssg::packutil::arrayField(*approx, "rows");
    if (rows == nullptr) {
        reason_out = "detail_constants";
        why = "approx rows is not an array";
        return false;
    }
    std::set<std::uint32_t> usedSlots;
    std::uint32_t rowMask = 0;
    for (const auto& item : rows->array_value) {
        ApproxRow row;
        if (!item.isObject() ||
            !dlssg::packutil::getString(item, "source", row.source) ||
            !dlssg::packutil::isLowerHexSha256(row.source) ||
            blobSources.count(row.source) == 0 ||
            !dlssg::packutil::getString(item, "entry", row.entry) || row.entry.empty() ||
            !dlssg::packutil::getString(item, "label", row.label) || row.label.empty() ||
            !dlssg::packutil::getUint32(item, "slot", row.slot) ||
            !dlssg::packutil::getUint32(item, "mask_bit", row.mask_bit) ||
            !dlssg::packutil::getBool(item, "in_default_mask", row.in_default_mask) ||
            !dlssg::packutil::getUint32(item, "block_x", row.block_x) ||
            !dlssg::packutil::getUint32(item, "param_bytes", row.param_bytes)) {
            reason_out = "detail_constants";
            why = "approx row is malformed";
            return false;
        }
        if (row.slot >= section.slots) {
            reason_out = "detail_constants";
            why = "approx row " + row.label + ": slot outside the slot range";
            return false;
        }
        if (row.mask_bit != (1u << row.slot)) {
            reason_out = "detail_constants";
            why = "approx row " + row.label + ": slot / mask bit is not a fresh 1 << slot";
            return false;
        }
        if (!usedSlots.insert(row.slot).second) {
            reason_out = "detail_constants";
            why = "approx row " + row.label + ": duplicate slot";
            return false;
        }
        if ((section.known_mask & row.mask_bit) == 0) {
            reason_out = "detail_constants";
            why = "approx known_mask / default_mask disagree with the rows";
            return false;
        }
        if (row.in_default_mask != ((section.default_mask & row.mask_bit) != 0)) {
            reason_out = "detail_constants";
            why = "approx known_mask / default_mask disagree with the rows";
            return false;
        }
        if (!parseFamilyImages(item, row.images, why)) {
            reason_out = "structure";
            return false;
        }
        if (!checkFamilyImages(manifest, row.images, why)) {
            reason_out = "structure";
            return false;
        }
        rowMask |= row.mask_bit;
        section.rows.push_back(std::move(row));
    }
    if (section.known_mask != rowMask || (section.default_mask & ~section.known_mask) != 0) {
        reason_out = "detail_constants";
        why = "approx known_mask / default_mask disagree with the rows";
        return false;
    }
    manifest.approx = std::move(section);
    return true;
}

inline bool parseDetailRestore(Manifest& manifest, const json_lite::Value& root,
                               const std::set<std::string>& blobSources, std::string& why,
                               std::string& reason_out) {
    const json_lite::Value* detail = dlssg::packutil::objectField(root, "detail_restore");
    if (detail == nullptr) {
        if (root.contains("detail_restore")) {
            reason_out = "detail_constants";
            why = "detail_restore is not an object";
            return false;
        }
        return true;
    }
    DetailSection section;
    if (!dlssg::packutil::getUint32(*detail, "slots", section.slots) ||
        !dlssg::packutil::getUint32(*detail, "weight_probe_slot", section.weight_probe_slot) ||
        !dlssg::packutil::getUint32(*detail, "alpha_milli", section.alpha_milli) ||
        !dlssg::packutil::getUint32(*detail, "gate_milli", section.gate_milli)) {
        reason_out = "detail_constants";
        why = "detail_restore needs slots, weight_probe_slot, alpha_milli, gate_milli";
        return false;
    }
    if (section.slots > 64) {
        reason_out = "detail_constants";
        why = "detail_restore slots outside 0..64";
        return false;
    }
    const json_lite::Value* rows = dlssg::packutil::arrayField(*detail, "rows");
    if (rows == nullptr) {
        reason_out = "detail_constants";
        why = "detail_restore rows is not an array";
        return false;
    }
    if (!rows->array_value.empty()) {
        if (section.slots == 0 || section.weight_probe_slot >= section.slots) {
            reason_out = "detail_constants";
            why = "detail_restore row is not on weight_probe_slot";
            return false;
        }
        std::set<std::uint32_t> usedSlots;
        for (const auto& item : rows->array_value) {
            DetailRow row;
            if (!item.isObject() ||
                !dlssg::packutil::getString(item, "source", row.source) ||
                !dlssg::packutil::isLowerHexSha256(row.source) ||
                blobSources.count(row.source) == 0 ||
                !dlssg::packutil::getString(item, "entry", row.entry) || row.entry.empty() ||
                !dlssg::packutil::getUint32(item, "slot", row.slot) ||
                !dlssg::packutil::getUint32(item, "block_x", row.block_x) ||
                !dlssg::packutil::getUint32(item, "param_bytes", row.param_bytes)) {
                reason_out = "detail_constants";
                why = "detail row is malformed";
                return false;
            }
            if (row.slot >= section.slots || !usedSlots.insert(row.slot).second) {
                reason_out = "detail_constants";
                why = "detail row: slot outside the slot range";
                return false;
            }
            if (const json_lite::Value* lbl = item.find("label")) {
                if (!lbl->isString()) {
                    reason_out = "detail_constants";
                    why = "detail row is malformed";
                    return false;
                }
                row.label = lbl->string_value;
            }
            if (!parseFamilyImages(item, row.images, why)) {
                reason_out = "structure";
                return false;
            }
            if (!checkFamilyImages(manifest, row.images, why)) {
                reason_out = "structure";
                return false;
            }
            section.rows.push_back(std::move(row));
        }
    }
    manifest.detail_restore = std::move(section);
    return true;
}

} // namespace detail

inline OpenResult open(std::string_view manifestBytes, std::string_view backendModel) {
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

    // Capture diagnostic header fields before strict validation so a rejected
    // pack still reports which model/schema it claimed.
    if (const auto* id = root.find("id"); id != nullptr && id->isString()) {
        result.manifest_id = id->string_value;
    }
    if (const auto* model = root.find("model"); model != nullptr && model->isString()) {
        result.model = model->string_value;
    }
    if (const auto* schema = root.find("schema"); schema != nullptr && schema->isInt()) {
        result.schema = std::to_string(schema->int_value);
    }
    if (const auto* fabi = root.find("fusion_abi"); fabi != nullptr && fabi->isInt()) {
        result.fusion_abi = std::to_string(fabi->int_value);
    }

    if (!dlssg::packutil::getString(root, "tool", result.manifest.tool)) {
        return fail("tool", "the MANIFEST has no tool");
    }
    if (result.manifest.tool != detail::kTool) {
        return fail("tool", "the MANIFEST's tool is not \"" + std::string(detail::kTool) + "\"");
    }
    if (!dlssg::packutil::getUint32(root, "schema", result.manifest.schema)) {
        return fail("schema", "the MANIFEST has no schema");
    }
    if (result.manifest.schema != 1) {
        return fail("schema", "the MANIFEST is schema " + std::to_string(result.manifest.schema));
    }
    if (!dlssg::packutil::getUint32(root, "fusion_abi", result.manifest.fusion_abi)) {
        return fail("fusion_abi", "the MANIFEST has no fusion_abi");
    }
    if (result.manifest.fusion_abi != 1) {
        return fail("fusion_abi", "the MANIFEST is fusion_abi " +
                                     std::to_string(result.manifest.fusion_abi));
    }
    if (!dlssg::packutil::getString(root, "model", result.manifest.model)) {
        return fail("model", "the MANIFEST has no model");
    }
    if (result.manifest.model != backendModel) {
        return fail("model", "a pack for runtime model " + result.manifest.model);
    }
    if (!dlssg::packutil::requireNonEmptyString(root, "id", result.manifest.id)) {
        return fail("structure", "the MANIFEST has no id");
    }

    // runtimes
    const json_lite::Value* runtimes = dlssg::packutil::arrayField(root, "runtimes");
    if (runtimes == nullptr || runtimes->array_value.empty()) {
        return fail("structure", "the MANIFEST lists no runtimes");
    }
    for (const auto& item : runtimes->array_value) {
        if (!item.isObject()) return fail("structure", "runtime row is not an object");
        RuntimeRow row;
        if (!dlssg::packutil::requireNonEmptyString(item, "version", row.version) ||
            !dlssg::packutil::getString(item, "sha256", row.sha256) ||
            !dlssg::packutil::isLowerHexSha256(row.sha256)) {
            return fail("structure", "runtime row needs version and sha256");
        }
        result.manifest.runtimes.push_back(std::move(row));
    }

    // targets
    const json_lite::Value* targets = dlssg::packutil::arrayField(root, "targets");
    if (targets == nullptr || targets->array_value.empty()) {
        return fail("target", "the MANIFEST lists no targets");
    }
    for (const auto& item : targets->array_value) {
        std::uint32_t target = 0;
        if (!dlssg::packutil::getUint32Value(item, target) ||
            (target != 75 && target != 86)) {
            return fail("target", "target is not 75 or 86");
        }
        for (std::uint32_t existing : result.manifest.targets) {
            if (existing == target) return fail("target", "duplicate target");
        }
        result.manifest.targets.push_back(target);
    }

    std::string why;
    if (!detail::parseImageTable(result.manifest, root, result.manifest.images, why)) {
        return fail("structure", why);
    }

    std::set<std::string> blobSources;
    if (!detail::parseKernels(result.manifest, root, blobSources, why)) {
        return fail("structure", why);
    }
    if (!detail::parseVariants(result.manifest, root, blobSources, why)) {
        return fail("structure", why);
    }
    if (!detail::parsePatches(result.manifest, root, blobSources, why)) {
        return fail("structure", why);
    }
    std::string section_reason;
    if (!detail::parseApprox(result.manifest, root, blobSources, why, section_reason)) {
        return fail(section_reason.empty() ? "detail_constants" : section_reason, why);
    }
    section_reason.clear();
    if (!detail::parseDetailRestore(result.manifest, root, blobSources, why, section_reason)) {
        return fail(section_reason.empty() ? "detail_constants" : section_reason, why);
    }

    result.ok = true;
    return result;
}

} // namespace fgPack
