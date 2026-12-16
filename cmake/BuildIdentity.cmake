# Runtime model table and SHA-256 identity gate for shipping Windows builds.
set(DLSSG_RUNTIME_MODEL "310.9.16" CACHE STRING "Private runtime model (310.9.16 or 310.9)")
set_property(CACHE DLSSG_RUNTIME_MODEL PROPERTY STRINGS "310.9.16" "310.9")

set(DLSSG_RUNTIME_310916 "" CACHE FILEPATH "Path to unmodified nvngx_dlssg.dll 310.9.16.0")
set(DLSSG_RUNTIME_3109 "" CACHE FILEPATH "Path to unmodified nvngx_dlssg.dll 310.9.1.0")
set(DLSSG_KERNEL_PACK "" CACHE FILEPATH "Path to matching fg_kernels.dll release pack")

set(DLSSG_SHA_310_9_16 "cadee1aa6db3907babdc3285da2aebc4553d92b89c38ba3eae8abd8bba1bea72")
set(DLSSG_SHA_310_9 "ff6e90eb78b827927dff5b4ecc6b1c870c2e9bca29ed9f48c7d348cc9e170b82")

if(DLSSG_RUNTIME_MODEL STREQUAL "310.9.16")
    set(DLSSG_RUNTIME_FILE "${DLSSG_RUNTIME_310916}")
    set(DLSSG_RUNTIME_SHA256 "${DLSSG_SHA_310_9_16}")
    set(DLSSG_BACKEND_VERSION "310.9.16.0")
elseif(DLSSG_RUNTIME_MODEL STREQUAL "310.9")
    set(DLSSG_RUNTIME_FILE "${DLSSG_RUNTIME_3109}")
    set(DLSSG_RUNTIME_SHA256 "${DLSSG_SHA_310_9}")
    set(DLSSG_BACKEND_VERSION "310.9.1.0")
else()
    message(FATAL_ERROR "Unsupported DLSSG_RUNTIME_MODEL '${DLSSG_RUNTIME_MODEL}' (use 310.9.16 or 310.9)")
endif()

if(DLSSG_RUNTIME_FILE)
    if(NOT EXISTS "${DLSSG_RUNTIME_FILE}")
        message(FATAL_ERROR "Runtime file does not exist: ${DLSSG_RUNTIME_FILE}")
    endif()
    file(SHA256 "${DLSSG_RUNTIME_FILE}" _runtime_actual_sha)
    if(NOT _runtime_actual_sha STREQUAL DLSSG_RUNTIME_SHA256)
        message(FATAL_ERROR
            "Runtime SHA-256 mismatch for ${DLSSG_RUNTIME_FILE}: expected "
            "${DLSSG_RUNTIME_SHA256}, got ${_runtime_actual_sha}")
    endif()
    message(STATUS "BuildIdentity: ${DLSSG_RUNTIME_FILE} matches ${DLSSG_RUNTIME_SHA256}")
endif()

set(DLSSG_BACKEND_MODEL "${DLSSG_RUNTIME_MODEL}")
set(DLSSG_BACKEND_RUNTIME_SHA256 "${DLSSG_RUNTIME_SHA256}")
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/config/dlssg_sm86.ini"
               "${CMAKE_CURRENT_BINARY_DIR}/config/dlssg_sm86.ini" COPYONLY)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/build_identity.h.in")
    configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/build_identity.h.in"
                   "${CMAKE_CURRENT_BINARY_DIR}/generated/build_identity.h" @ONLY)
endif()
