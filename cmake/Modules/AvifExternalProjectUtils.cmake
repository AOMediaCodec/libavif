# Builds DOWNLOAD_COMMAND / UPDATE_COMMAND arguments for FetchContent_Declare or
# ExternalProject_Add to shallow-fetch a pinned Git revision via AvifGitClone.cmake
# (with retries on transient network errors) and stores them in ${out_var}.
#
# Parameters:
#   out_var  - Output variable name set in the caller's scope.
#   repo     - Git repository URL.
#   rev      - Full 40-character commit SHA-1 (or ref) to shallow-fetch.
#   tag_name - (Optional 4th argument) Local lightweight tag name to create on the
#              checked-out HEAD via -DGIT_TAG_NAME. Shallow-fetching by raw SHA-1
#              does not fetch remote tags, so projects whose build runs
#              `git describe` (e.g., SVT-AV1, dav1d) need this to report their
#              release version instead of a bare commit hash.
function(avif_git_download_args out_var repo rev)
    find_package(Git REQUIRED)
    set(_tag_arg)
    if(ARGC GREATER 3)
        set(_tag_arg "-DGIT_TAG_NAME=${ARGV3}")
    endif()
    set(${out_var}
        DOWNLOAD_COMMAND
        "${CMAKE_COMMAND}"
        "-DGIT_EXECUTABLE=${GIT_EXECUTABLE}"
        "-DGIT_REPOSITORY=${repo}"
        "-DGIT_TAG=${rev}"
        ${_tag_arg}
        "-DSOURCE_DIR=<SOURCE_DIR>"
        -P
        "${AVIF_SOURCE_DIR}/cmake/Modules/AvifGitClone.cmake"
        UPDATE_COMMAND
        ""
        PARENT_SCOPE
    )
endfunction()

function(avif_fetchcontent_makeavailable_cmake name)
    FetchContent_GetProperties(${name})
    if(NOT ${name}_POPULATED)
        # Force static build
        set(BUILD_SHARED_LIBS OFF)
        set(BUILD_TESTING OFF)

        # Build FetchContent dependencies with Release flags in single-config Debug builds
        # (matching ext/*.cmd, LocalDav1d.cmake, and LocalJpeg.cmake) to keep debug tests
        # fast and avoid bloating static links and caches with third-party debug info.
        # Skip MSVC where mixing /RTC1 or debug CRTs with Release flags is invalid.
        if(NOT MSVC AND NOT CMAKE_CONFIGURATION_TYPES)
            set(CMAKE_POLICY_DEFAULT_CMP0126 NEW)
            set(CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_RELEASE}")
            set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_RELEASE}")
            set(CMAKE_ASM_FLAGS_DEBUG "${CMAKE_ASM_FLAGS_RELEASE}")
            if(CMAKE_BUILD_TYPE STREQUAL "Debug")
                set(_avif_build_type_orig "${CMAKE_BUILD_TYPE}")
                set(CMAKE_BUILD_TYPE Release CACHE INTERNAL "")
            endif()
        endif()

        FetchContent_MakeAvailable(${name})

        if(DEFINED _avif_build_type_orig)
            set(CMAKE_BUILD_TYPE "${_avif_build_type_orig}" CACHE STRING "" FORCE)
            unset(_avif_build_type_orig)
        endif()

        if(ANDROID_ABI)
            set(${name}_BINARY_DIR "${${name}_BINARY_DIR}/${ANDROID_ABI}")
        endif()

        # We must explicitly move the path variables to the parent scope
        FetchContent_GetProperties(${name})
        set(${name}_SOURCE_DIR ${${name}_SOURCE_DIR} PARENT_SCOPE)
        set(${name}_BINARY_DIR ${${name}_BINARY_DIR} PARENT_SCOPE)
        set(${name}_POPULATED ${${name}_POPULATED} PARENT_SCOPE)
    endif()
endfunction()
