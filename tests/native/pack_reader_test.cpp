#include "test_harness.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "common/json_lite.h"
#include "pack/fg_manifest.h"
#include "pack/kernel_set.h"
#include "pack/set_summary.h"
#include "pack/sha256.h"
#include "pack/sr_pack.h"
#include "pack/util.h"
#include "pack/xefg_manifest.h"

namespace {

std::string fixtureDir() {
    const std::filesystem::path here = std::filesystem::path(__FILE__).parent_path();
    return (here.parent_path() / "fixtures" / "pack").string();
}

std::string readFile(const std::string& path) {
    std::ifstream stream(path, std::ios::binary);
    CHECK(stream.good());
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    return buffer.str();
}

std::string fixture(const char* name) {
    return readFile(fixtureDir() + "/" + name);
}

std::string replaceFirst(std::string text, std::string_view from, std::string_view to) {
    const auto pos = text.find(from);
    CHECK(pos != std::string::npos);
    text.replace(pos, from.size(), to);
    return text;
}

std::string replaceAll(std::string text, std::string_view from, std::string_view to) {
    std::size_t pos = 0;
    bool found = false;
    while ((pos = text.find(from, pos)) != std::string::npos) {
        found = true;
        text.replace(pos, from.size(), to);
        pos += to.size();
    }
    CHECK(found);
    return text;
}

std::string insertBeforeLastBrace(std::string text, std::string_view extra) {
    const auto pos = text.find_last_of('}');
    CHECK(pos != std::string::npos);
    text.insert(pos, "," + std::string(extra));
    return text;
}

struct TempDir {
    std::filesystem::path path;
    explicit TempDir(const char* name) {
        const auto base = std::filesystem::temp_directory_path();
        path = base / (std::string("dlssg_pack_test_") + name + "_" +
                       std::to_string(static_cast<unsigned long long>(
                           std::hash<std::string>{}(name + std::to_string(nowValue())))));
    }
    static std::uint64_t nowValue() {
        return static_cast<std::uint64_t>(
            std::filesystem::file_time_type::clock::now().time_since_epoch().count());
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

} // namespace

TEST_CASE(pack_json_parser_strictness) {
    const auto ok = json_lite::parse(R"({"a":1,"b":["x",true,null,-2],"c":1.5,"u":"\u00e9\ud83d\ude00"})");
    CHECK(ok.ok);
    CHECK(ok.value.isObject());
    const auto* a = ok.value.find("a");
    CHECK(a != nullptr && a->isInt() && a->int_value == 1);
    const auto* u = ok.value.find("u");
    CHECK(u != nullptr && u->isString());
    CHECK_EQ(u->string_value, std::string("\xc3\xa9\xf0\x9f\x98\x80"));

    CHECK(!json_lite::parse("{\"a\":1,}").ok);
    CHECK(!json_lite::parse("{\"a\":1} trailing").ok);
    CHECK(!json_lite::parse("{\"a\":1").ok);
    CHECK(!json_lite::parse("{\"a\":1,\"a\":2}").ok);
    CHECK(!json_lite::parse("{\"a\":\"\xff\"}").ok);
    CHECK(!json_lite::parse("{\"a\":\"\\ud800\"}").ok);
    CHECK(!json_lite::parse("{\"a\":01}").ok);
    CHECK(!json_lite::parse("{\"a\":\"line\nbreak\"}").ok);

    CHECK_EQ(dlssg::sha256::hexDigest("abc"),
             "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK_EQ(dlssg::sha256::hexDigest(""),
             "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
}

TEST_CASE(pack_fg_manifest_accepts_valid_and_unknown_fields) {
    const std::string good = fixture("fg_manifest.json");
    auto result = fgPack::open(good, "310.9.16");
    CHECK(result.ok);
    CHECK_EQ(result.manifest.model, std::string("310.9.16"));
    CHECK_EQ(result.manifest.schema, 1u);
    CHECK_EQ(result.manifest.fusion_abi, 1u);
    CHECK_EQ(result.manifest.images.size(), 4u);
    CHECK_EQ(result.manifest.kernels.size(), 2u);
    CHECK_EQ(result.manifest.variants.size(), 1u);
    CHECK_EQ(result.manifest.patches.size(), 1u);
    CHECK_EQ(result.manifest.approx.rows.size(), 1u);

    const std::string with_unknown =
        insertBeforeLastBrace(good, "\"future_section\":{\"value\":123}");
    result = fgPack::open(with_unknown, "310.9.16");
    CHECK(result.ok);
}

TEST_CASE(pack_fg_manifest_rejections) {
    const std::string good = fixture("fg_manifest.json");

    auto r = fgPack::open(good, "310.9");
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("model"));
    CHECK_EQ(r.model, std::string("310.9.16"));

    r = fgPack::open(replaceFirst(good, "\"blob_sha256\":", "\"blob_sha256_missing\":"),
                     "310.9.16");
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("structure"));
    CHECK(r.detail.find("missing blob identity") != std::string::npos);

    r = fgPack::open(replaceFirst(good, "\"Kernel_A\"", "\"Kernel_A\", \"Kernel_A\""),
                     "310.9.16");
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("structure"));
    CHECK(r.detail.find("duplicate kernel name") != std::string::npos);

    r = fgPack::open(replaceFirst(good, "\"blob_bytes\": 100", "\"blob_bytes\": \"100\""),
                     "310.9.16");
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("structure"));

    std::string truncated = good;
    truncated.resize(truncated.size() - 12);
    r = fgPack::open(truncated, "310.9.16");
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("manifest_parse"));

    std::string invalid_utf8 = good;
    invalid_utf8 = replaceFirst(invalid_utf8, "\"Kernel_A\"", "\"Kernel_\xff\"");
    r = fgPack::open(invalid_utf8, "310.9.16");
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("manifest_parse"));

    r = fgPack::open(replaceFirst(good, "\"schema\": 1", "\"schema\": 2"), "310.9.16");
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("schema"));

    r = fgPack::open(replaceFirst(good, "\"fusion_abi\": 1", "\"fusion_abi\": 2"),
                     "310.9.16");
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("fusion_abi"));

    r = fgPack::open(replaceFirst(good, "\"kind\": 20", "\"kind\": 21"), "310.9.16");
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("structure"));
    CHECK(r.detail.find("kind 20") != std::string::npos);

    r = fgPack::open(replaceFirst(good, "\"default_mask\": 1", "\"default_mask\": 0"),
                     "310.9.16");
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("detail_constants"));

    r = fgPack::open(replaceFirst(good, "\"cubin\": 1", "\"cubin\": 999"), "310.9.16");
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("structure"));
    CHECK(r.detail.find("not in the image table") != std::string::npos);
}

TEST_CASE(pack_fg_manifest_role_validation) {
    const std::string good = fixture("fg_manifest.json");
    auto r = fgPack::open(replaceFirst(good, "\"upscale\"", "\"bogus_role\""), "310.9.16");
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("structure"));
    CHECK(r.detail.find("unknown role") != std::string::npos);
}

TEST_CASE(pack_sr_rr_open_and_index_validation) {
    const std::string sr_manifest = fixture("sr_manifest.json");
    const std::string sr_index = fixture("sr_index.json");
    auto r = srPack::open(sr_manifest, sr_index, srPack::Kind::Sr);
    CHECK(r.ok);
    CHECK_EQ(r.manifest.sets.size(), 1u);
    CHECK_EQ(r.index.sets.size(), 1u);
    CHECK_EQ(r.index.gate_summary.sets.size(), 1u);
    CHECK_EQ(r.index.gate_summary.sets[0].directory, std::string("set_sm_86"));
    CHECK(r.index.gate_summary.sets[0].declaresSm(86));
    CHECK(!r.index.gate_summary.sets[0].declaresSm(75));

    const std::string rr_manifest = fixture("rr_manifest.json");
    const std::string rr_index = fixture("rr_index.json");
    r = srPack::open(rr_manifest, rr_index, srPack::Kind::Rr);
    CHECK(r.ok);
    CHECK_EQ(r.index.gate_summary.sets[0].network, std::string("rr2"));
    CHECK_EQ(r.index.gate_summary.sets[0].feature_id, 13u);

    // Wrong pack kind/tool.
    r = srPack::open(sr_manifest, sr_index, srPack::Kind::Rr);
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("tool"));

    // Runtime model mismatch.
    std::string bad_runtime = replaceAll(
        sr_manifest, "858ccff96360c3098db9264cd6f13d04a027e09b6ce7ad5bbc297570e824b4f2",
        std::string(64, '0'));
    r = srPack::open(bad_runtime, sr_index, srPack::Kind::Sr);
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("runtime"));

    // INDEX SHA mismatch (same length).
    std::string altered_index = replaceFirst(sr_index, "fixture", "fixtur3");
    r = srPack::open(sr_manifest, altered_index, srPack::Kind::Sr);
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("index"));
    CHECK(r.detail.find("INDEX SHA-256") != std::string::npos);

    // INDEX size mismatch.
    r = srPack::open(sr_manifest, sr_index + " ", srPack::Kind::Sr);
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("index"));

    // Truncated / invalid INDEX JSON with matching digest and size.
    r = srPack::open(sr_manifest, "", srPack::Kind::Sr);
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("index"));
    CHECK(r.detail.find("INDEX resource") != std::string::npos);

    // INDEX listing sets the MANIFEST does not list.
    r = srPack::open(fixture("sr_manifest_other_sets.json"),
                     fixture("sr_index_other_sets.json"), srPack::Kind::Sr);
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("index"));
    CHECK(r.detail.find("lists other sets") != std::string::npos);

    // Truncated MANIFEST JSON and non-UTF8 names.
    std::string truncated = sr_manifest;
    truncated.resize(truncated.size() - 5);
    r = srPack::open(truncated, sr_index, srPack::Kind::Sr);
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("manifest_parse"));

    auto invalid_utf8 = replaceFirst(sr_manifest, "sr-kernels fixture", "sr-kernels fixt\xffre");
    r = srPack::open(invalid_utf8, sr_index, srPack::Kind::Sr);
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("manifest_parse"));

    // Path traversal in a file row.
    r = srPack::open(fixture("path_traversal_manifest.json"), sr_index, srPack::Kind::Sr);
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("structure"));
    CHECK(r.detail.find("relative path") != std::string::npos);

    // Unknown fields tolerated in MANIFEST and INDEX.
    const std::string unknown_manifest =
        insertBeforeLastBrace(sr_manifest, "\"future\":true");
    r = srPack::open(unknown_manifest, sr_index, srPack::Kind::Sr);
    CHECK(r.ok);
}

TEST_CASE(pack_set_summary_validation_and_locate) {
    const std::string sr_index = fixture("sr_index.json");
    auto summary = setSummary::gate_summary(sr_index);
    CHECK(summary.ok);
    CHECK_EQ(summary.summary.schema, 1u);
    CHECK_EQ(summary.summary.sets.size(), 1u);
    CHECK_EQ(summary.summary.sets[0].family, std::string("mvlo_hdr"));
    CHECK_EQ(summary.summary.sets[0].presets.at("M").native_launches.size(), 1u);

    auto bad = setSummary::gate_summary(replaceFirst(sr_index, "\"schema\": 1,\n \"sets\":",
                                                     "\"schema\": 2,\n \"sets\":"));
    CHECK(!bad.ok);
    CHECK_EQ(bad.reason, std::string("schema"));

    bad = setSummary::gate_summary(
        replaceFirst(sr_index, "\"directory\": \"set_sm_86\"", "\"directory\": \"../escape\""));
    CHECK(!bad.ok);
    CHECK(bad.detail.find("set directory name") != std::string::npos);

    TempDir tmp("locate");
    std::filesystem::create_directories(tmp.path / "pack_dir");
    std::filesystem::create_directories(tmp.path / "index_only");
    std::filesystem::create_directories(tmp.path / "empty");
    {
        std::ofstream(tmp.path / "pack_dir" / "sr_kernels.dll") << "not a real dll";
        std::ofstream(tmp.path / "pack_dir" / "index.json") << "{}";
        std::ofstream(tmp.path / "index_only" / "index.json") << "{}";
        std::ofstream(tmp.path / "loose.dll") << "x";
    }
    auto loc = setSummary::locate((tmp.path / "pack_dir").string());
    CHECK(loc.kind == setSummary::LocationKind::PackDll);
    CHECK(loc.pack_dll.find("sr_kernels.dll") != std::string::npos);

    loc = setSummary::locate((tmp.path / "index_only").string());
    CHECK(loc.kind == setSummary::LocationKind::Directory);
    CHECK(loc.index_json.find("index.json") != std::string::npos);

    loc = setSummary::locate((tmp.path / "loose.dll").string());
    CHECK(loc.kind == setSummary::LocationKind::PackDll);

    loc = setSummary::locate((tmp.path / "empty").string());
    CHECK(loc.kind == setSummary::LocationKind::Missing);

    loc = setSummary::locate((tmp.path / "does_not_exist").string());
    CHECK(loc.kind == setSummary::LocationKind::Missing);
}

TEST_CASE(pack_kernel_set_validation) {
    const std::string manifest_bytes = fixture("sr_manifest.json");
    const std::string index_bytes = fixture("sr_index.json");
    const std::string set_bytes = fixture("sr_set.json");
    auto pack = srPack::open(manifest_bytes, index_bytes, srPack::Kind::Sr);
    CHECK(pack.ok);

    kernelSet::ResourceReader good_reader = [&](std::uint32_t id) -> std::optional<std::string> {
        if (id == 1) return set_bytes;
        return std::nullopt;
    };
    auto opened = kernelSet::openKernelSets(pack.manifest, pack.index, good_reader);
    CHECK(opened.ok);
    CHECK_EQ(opened.sets.size(), 1u);
    CHECK_EQ(opened.sets[0].family, std::string("mvlo_hdr"));
    CHECK_EQ(opened.sets[0].network, std::string("lm"));
    CHECK_EQ(opened.sets[0].feature_id, 1u);
    CHECK_EQ(opened.sets[0].presets.at("M").preset_id, 13u);
    CHECK_EQ(opened.summary.sets.size(), 1u);
    CHECK(opened.summary == pack.index.gate_summary);

    kernelSet::ResourceReader missing_reader = [](std::uint32_t) -> std::optional<std::string> {
        return std::nullopt;
    };
    opened = kernelSet::openKernelSets(pack.manifest, pack.index, missing_reader);
    CHECK(!opened.ok);
    CHECK_EQ(opened.reason, std::string("missing_resource"));

    kernelSet::ResourceReader truncated_reader = [&](std::uint32_t id) -> std::optional<std::string> {
        if (id == 1) return set_bytes.substr(0, set_bytes.size() / 2);
        return std::nullopt;
    };
    opened = kernelSet::openKernelSets(pack.manifest, pack.index, truncated_reader);
    CHECK(!opened.ok);
    CHECK_EQ(opened.reason, std::string("resource_size"));

    kernelSet::ResourceReader tampered_reader = [&](std::uint32_t id) -> std::optional<std::string> {
        if (id == 1) {
            std::string copy = set_bytes;
            copy[0] = copy[0] == '{' ? '[' : '{';
            return copy;
        }
        return std::nullopt;
    };
    opened = kernelSet::openKernelSets(pack.manifest, pack.index, tampered_reader);
    CHECK(!opened.ok);
    CHECK_EQ(opened.reason, std::string("resource_size"));

    const std::string bad_set_bytes =
        replaceFirst(set_bytes, "\"schema\": 1", "\"schema\": 2");
    auto bad_pack = pack;
    bad_pack.manifest.resources[0].bytes = bad_set_bytes.size();
    bad_pack.manifest.resources[0].sha256 = dlssg::sha256::hexDigest(bad_set_bytes);
    kernelSet::ResourceReader bad_set_reader = [&](std::uint32_t id) -> std::optional<std::string> {
        if (id == 1) return bad_set_bytes;
        return std::nullopt;
    };
    opened = kernelSet::openKernelSets(bad_pack.manifest, bad_pack.index, bad_set_reader);
    CHECK(!opened.ok);
    CHECK_EQ(opened.reason, std::string("set"));

    // Directory pack round trip.
    TempDir tmp("dirpack");
    std::filesystem::create_directories(tmp.path / "set_sm_86");
    {
        std::ofstream(tmp.path / "index.json") << index_bytes;
        std::ofstream(tmp.path / "set_sm_86" / "set.json") << set_bytes;
    }
    auto dir = kernelSet::openKernelSetsDirectory(
        tmp.path.string(), srPack::Kind::Sr, srPack::defaultRuntimeSha(srPack::Kind::Sr));
    CHECK(dir.ok);
    CHECK_EQ(dir.sets.size(), 1u);
    CHECK(dir.summary == pack.index.gate_summary);

    std::filesystem::remove(tmp.path / "set_sm_86" / "set.json");
    dir = kernelSet::openKernelSetsDirectory(
        tmp.path.string(), srPack::Kind::Sr, srPack::defaultRuntimeSha(srPack::Kind::Sr));
    CHECK(!dir.ok);
    CHECK_EQ(dir.reason, std::string("set"));
}

TEST_CASE(pack_xefg_manifest_validation) {
    auto r = xefgPack::openModel18(fixture("xefg_manifest18.json"));
    CHECK(r.ok);
    CHECK_EQ(r.manifest.entries.size(), 3u);
    std::uint64_t total = 0;
    for (const auto& entry : r.manifest.entries) total += entry.bytes;
    CHECK_EQ(r.manifest.bytes, total);
    r = xefgPack::openModel15(fixture("xefg_manifest15.json"));
    CHECK(r.ok);
    CHECK_EQ(r.manifest.entries.size(), 2u);
    r = xefgPack::openPerf(fixture("xefg_manifest_perf.json"));
    CHECK(r.ok);
    CHECK_EQ(r.manifest.entries.size(), 2u);

    const std::string good = fixture("xefg_manifest18.json");
    r = xefgPack::openPerf(good);
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("tool"));

    r = xefgPack::openModel18(replaceFirst(good, "\"schema\": 1", "\"schema\": 2"));
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("schema"));

    r = xefgPack::openModel18(replaceFirst(good, "\"files\": 3", "\"files\": 4"));
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("structure"));

    r = xefgPack::openModel18(replaceAll(good, "xhdet_86", "cs_AAAA"));
    CHECK(!r.ok);
    CHECK(r.detail.find("duplicate entry") != std::string::npos);

    r = xefgPack::openModel18(replaceFirst(good, "\"kind\": \"cuda\"", "\"kind\": \"binary\""));
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("structure"));

    std::string truncated = good;
    truncated.resize(truncated.size() - 9);
    r = xefgPack::openModel18(truncated);
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("manifest_parse"));

    r = xefgPack::openModel18(replaceFirst(good, "cs_AAAA", "cs_AAAA/../../x"));
    CHECK(!r.ok);
    CHECK_EQ(r.reason, std::string("structure"));
}
