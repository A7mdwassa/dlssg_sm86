cmake_minimum_required(VERSION 3.20)
project(dlssg_sm86_reconstructed VERSION 0.4.3 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(DLSSG_BUILD_WINDOWS_TARGETS "Build Windows x64 target binaries (requires MSVC and Windows SDK)" OFF)
option(DLSSG_BUILD_GPU_TESTS "Build optional Windows/GPU test tools" OFF)

enable_testing()

file(GLOB DLSSG_NATIVE_TESTS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/native/*_test.cpp"
)
add_executable(sm86_tests
    tests/native/test_main.cpp
    ${DLSSG_NATIVE_TESTS}
)
target_include_directories(sm86_tests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/native"
)
if(MSVC)
    target_compile_options(sm86_tests PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(sm86_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
add_test(NAME sm86_tests COMMAND sm86_tests)
