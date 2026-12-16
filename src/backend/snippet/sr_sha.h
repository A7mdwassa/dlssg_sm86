#pragma once

#include <cstdint>
#include <string_view>

namespace dlssg::snippet {

inline constexpr std::string_view kSrRuntimeSha256 =
    "858ccff96360c3098db9264cd6f13d04a027e09b6ce7ad5bbc297570e824b4f2";
inline constexpr uint64_t kSrRuntimeSize = 74187376ull;
inline constexpr std::string_view kSrRuntimeVersion = "310.9.16.0";

inline constexpr std::string_view kRrRuntimeSha256 =
    "8be37e0da7a04852a84e45315f7d231ca59a3c3c71f6b4ea9680e883966b3cbf";
inline constexpr uint64_t kRrRuntimeSize = 79669360ull;
inline constexpr std::string_view kRrRuntimeVersion = "310.9.0.0";

inline constexpr bool isSrRuntimeSha(std::string_view sha) noexcept {
    return sha == kSrRuntimeSha256;
}
inline constexpr bool isRrRuntimeSha(std::string_view sha) noexcept {
    return sha == kRrRuntimeSha256;
}
inline constexpr bool srRuntimeMatches(std::string_view sha, uint64_t size) noexcept {
    return isSrRuntimeSha(sha) && size == kSrRuntimeSize;
}
inline constexpr bool rrRuntimeMatches(std::string_view sha, uint64_t size) noexcept {
    return isRrRuntimeSha(sha) && size == kRrRuntimeSize;
}

} // namespace dlssg::snippet
