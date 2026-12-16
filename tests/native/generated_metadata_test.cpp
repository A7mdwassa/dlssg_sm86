#include "test_harness.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "backend/generated/pack_metadata.h"
#include "pack/sha256.h"

namespace {

std::string metadataDir() {
    const std::filesystem::path here = std::filesystem::path(__FILE__).parent_path();
    return (here.parent_path().parent_path() / "generated" / "metadata").string();
}

std::string readGenerated(const char* name) {
    std::ifstream stream(std::filesystem::path(metadataDir()) / name, std::ios::binary);
    CHECK(stream.good());
    return std::string(std::istreambuf_iterator<char>(stream),
                       std::istreambuf_iterator<char>());
}

} // namespace

TEST_CASE(generated_metadata_file_hashes) {
    using namespace dlssg::generated::pack_metadata;
    CHECK_EQ(kMetadataFileCount, 13u);
    CHECK_EQ(std::size(kMetadataFiles), 13u);
    for (const auto& file : kMetadataFiles) {
        const std::string data = readGenerated(file.name);
        CHECK_EQ(static_cast<std::uint64_t>(data.size()), file.bytes);
        CHECK_EQ(dlssg::sha256::hexDigest(data), std::string(file.sha256));
    }
}

TEST_CASE(generated_pack_descriptor_counts) {
    using namespace dlssg::generated::pack_metadata;
    CHECK_EQ(std::size(kReleasePacks), 4u);
    CHECK_EQ(kFgImageCount, 460u);
    CHECK_EQ(kFgKernelRows, 71u);
    CHECK_EQ(kFgVariantCount, 34u);
    CHECK_EQ(kFgPatchCount, 7u);
    CHECK_EQ(kFgApproxRowCount, 3u);
    CHECK_EQ(kFgDetailRowCount, 0u);
    CHECK_EQ(kFgResourceCount, 567u);
    CHECK_EQ(kFgReferencedResourceCount, 460u);
    CHECK_EQ(std::size(kFgKernels), 71u);
    CHECK_EQ(kSrSetRows, 8u);
    CHECK_EQ(std::size(kSrSets), 8u);
    CHECK_EQ(kSrResourceCount, 636u);
    CHECK_EQ(kSrFileCount, 864u);
    CHECK_EQ(kRrSetRows, 4u);
    CHECK_EQ(std::size(kRrSets), 4u);
    CHECK_EQ(kRrResourceCount, 139u);
    CHECK_EQ(kRrFileCount, 284u);
    CHECK_EQ(kXefgManifest18FileCount, 361u);
    CHECK_EQ(kXefgManifestPerfFileCount, 54u);
    CHECK_EQ(kXefgManifest15FileCount, 230u);
    CHECK_EQ(kXefgNamedResourceCount, 627u);
    CHECK_EQ(std::size(kXefgManifests), 3u);
    CHECK_EQ(std::size(kXefgResources), 627u);

    CHECK_EQ(std::string(kFgKernels[0].entries),
             std::string("custom_block0_conv_bot1_hf_kernel"));
    CHECK_EQ(std::string(kFgKernels[0].blob_sha256),
             std::string("4d35017769f6338b6f8ba3ac3079756c32410eeacca7f817e48ad5d7dc59eb3c"));
    CHECK_EQ(kFgKernels[0].cubin86, 1025u);
    CHECK_EQ(kFgKernels[0].ptx86, 2025u);
    CHECK_EQ(kFgKernels[0].cubin75, 6025u);
    CHECK_EQ(kFgKernels[0].ptx75, 7025u);

    CHECK_EQ(std::string(kSrSets[0].directory), std::string("set_sm_75"));
    CHECK_EQ(kSrSets[0].feature_id, 1u);
    CHECK_EQ(std::string(kRrSets[0].directory), std::string("set_sm_86"));
    CHECK_EQ(kRrSets[0].feature_id, 13u);

    CHECK_EQ(std::string(kXefgManifests[0].resource), std::string("MANIFEST"));
    CHECK_EQ(kXefgManifests[0].files, 361u);
    CHECK_EQ(kXefgManifests[0].bytes, 10207136ULL);
    CHECK_EQ(std::string(kXefgManifests[2].resource), std::string("MANIFEST15"));
    CHECK_EQ(kXefgManifests[2].files, 230u);
    CHECK_EQ(kXefgManifests[2].bytes, 6419256ULL);
}

TEST_CASE(generated_key_hashes) {
    using namespace dlssg::generated::pack_metadata;
    CHECK_EQ(std::string(kFgManifestResourceSha256),
             std::string("327a4619aefbe7f3e061f2b84d6662058d95c1e4780591b9866c96f9e1877bee"));
    CHECK_EQ(std::string(kSrManifestResourceSha256),
             std::string("bd1130a9c94086452d2e362d0932d5c627a9fce5455166e1cd960b5f780cefa4"));
    CHECK_EQ(std::string(kSrIndexResourceSha256),
             std::string("0f48c50722b13be42a0835bd90c30bcb5ec31fd41009e9056e63b55ae090fece"));
    CHECK_EQ(std::string(kRrManifestResourceSha256),
             std::string("9bfb9581618cfea918fa57876549a55a69b9bc378f7d10c4ae7226deb90a3753"));
    CHECK_EQ(std::string(kRrIndexResourceSha256),
             std::string("ff6040bcee09fbdd792f4a57b0ccab410f1b073d07a60b422ab0994889004eee"));
    CHECK_EQ(std::string(kXefgManifestSha256),
             std::string("91dba35ba42972200b5f9585266ac1118b193a0c55b1f5ab8396a1181f21cda2"));
    CHECK_EQ(std::string(kXefgManifestPerfSha256),
             std::string("f893ff9b31c58ca1e3335ac3d34219a94479abb9eacf77faa5eb209615da8337"));
    CHECK_EQ(std::string(kXefgManifest15Sha256),
             std::string("2d2360a3f7e3504041c15cd66ef50210bc7815d211232d301bd14296b909282f"));

    CHECK_EQ(std::string(kReleasePacks[0].name), std::string("fg_kernels.dll"));
    CHECK_EQ(std::string(kReleasePacks[0].sha256),
             std::string("1b98a185873edefbfac0fbc2874b1da85289b84c963d340f87c7cc5e7eaff7b3"));
    CHECK_EQ(kReleasePacks[0].bytes, 19995936ULL);
    CHECK_EQ(std::string(kReleasePacks[2].name), std::string("sr_kernels.dll"));
    CHECK_EQ(std::string(kReleasePacks[2].sha256),
             std::string("da77fb2ee39137145545511b68a179c85942b32615ddc615dcc4807a9c48801c"));
}
