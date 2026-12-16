cmake_minimum_required(VERSION 3.20)
project(dlssg_sm86_reconstructed VERSION 0.4.3 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(DLSSG_BUILD_WINDOWS_TARGETS "Build Windows x64 target binaries (requires MSVC and Windows SDK)" OFF)
option(DLSSG_BUILD_GPU_TESTS "Build optional Windows/GPU test tools" OFF)

enable_testing()

file(GLOB_RECURSE DLSSG_CORE_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)
add_library(dlssg_core STATIC ${DLSSG_CORE_SOURCES})
target_include_directories(dlssg_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
if(WIN32)
    target_sources(dlssg_core PRIVATE
        third_party/Detours/src/detours.cpp
        third_party/Detours/src/modules.cpp
        third_party/Detours/src/disasm.cpp
        third_party/Detours/src/disolx64.cpp
        third_party/Detours/src/image.cpp
        third_party/Detours/src/creatwth.cpp
    )
    target_include_directories(dlssg_core PRIVATE third_party/Detours/src)
endif()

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
target_link_libraries(sm86_tests PRIVATE dlssg_core)
if(MSVC)
    target_compile_options(dlssg_core PRIVATE /W4 /permissive- /utf-8)
    target_compile_options(sm86_tests PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(dlssg_core PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_compile_options(sm86_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
add_test(NAME sm86_tests COMMAND sm86_tests)

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME python_tests
        COMMAND "${Python3_EXECUTABLE}" -m unittest discover -s tests/python -p "test_*.py"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    )
endif()

if(DLSSG_BUILD_WINDOWS_TARGETS)
    include(cmake/BuildIdentity.cmake OPTIONAL)
    include(cmake/SmallStack.cmake OPTIONAL)
    include(cmake/Package.cmake OPTIONAL)
endif()
