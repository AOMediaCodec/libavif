set(AVIF_FUZZTEST_TAG "704efb341c23011cab2a750efcdd16ad04882c80") # 2026-06-29

set(FUZZTEST_SOURCE_DIR "${AVIF_SOURCE_DIR}/ext/fuzztest")

if(EXISTS "${FUZZTEST_SOURCE_DIR}")
    message(STATUS "libavif(AVIF_FUZZTEST=LOCAL): folder found at ${FUZZTEST_SOURCE_DIR}")
    set(FUZZTEST_BINARY_DIR "${FUZZTEST_SOURCE_DIR}/build.libavif")
    add_subdirectory(${FUZZTEST_SOURCE_DIR} ${FUZZTEST_BINARY_DIR} EXCLUDE_FROM_ALL)
else()
    message(STATUS "libavif(AVIF_FUZZTEST=LOCAL): compiled library not found at ${LIB_FILENAME}; using FetchContent")

    message(CHECK_START "libavif(AVIF_FUZZTEST=LOCAL): configuring fuzztest")

    avif_git_download_args(_fuzztest_download_args "https://github.com/google/fuzztest.git" "${AVIF_FUZZTEST_TAG}")
    FetchContent_Declare(
        fuzztest
        EXCLUDE_FROM_ALL ${_fuzztest_download_args}
        # Fixes for https://github.com/google/fuzztest/issues/1124
        PATCH_COMMAND
            sed -i.bak -e "s/-fsanitize=address//g" cmake/FuzzTestFlagSetup.cmake && sed -i.bak -e "s/-DADDRESS_SANITIZER//g"
            cmake/FuzzTestFlagSetup.cmake &&
            # Fixes for https://github.com/google/fuzztest/issues/1125
            sed -i.bak -e "s/if (IsEnginePlaceholderInput(data))/if (data.size() == 0)/" fuzztest/internal/compatibility_mode.cc
            && sed -i.bak -e "s/set(GTEST_HAS_ABSL ON)/set(GTEST_HAS_ABSL OFF)/" cmake/BuildDependencies.cmake
    )

    avif_fetchcontent_makeavailable_cmake(fuzztest)

    message(CHECK_PASS "complete")
endif()
