# Helper script invoked via cmake -P to shallow-fetch a specific git commit or ref
# with up to 3 retries on transient network errors.
cmake_minimum_required(VERSION 3.22)

set(error_code 1)
set(number_of_tries 0)
while(error_code AND number_of_tries LESS 3)
    if(EXISTS "${SOURCE_DIR}")
        # Clear contents rather than deleting SOURCE_DIR itself so Windows does not
        # fail if ExternalProject_Add runs DOWNLOAD_COMMAND with SOURCE_DIR as CWD.
        file(GLOB _entries LIST_DIRECTORIES true "${SOURCE_DIR}/*" "${SOURCE_DIR}/.*")
        foreach(_entry IN LISTS _entries)
            get_filename_component(_name "${_entry}" NAME)
            if(NOT _name STREQUAL "." AND NOT _name STREQUAL "..")
                file(REMOVE_RECURSE "${_entry}")
            endif()
        endforeach()
    endif()
    execute_process(COMMAND "${GIT_EXECUTABLE}" init -q "${SOURCE_DIR}" RESULT_VARIABLE error_code)
    if(NOT error_code)
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" -C "${SOURCE_DIR}" fetch --depth 1 "${GIT_REPOSITORY}" "${GIT_TAG}"
            RESULT_VARIABLE error_code
        )
    endif()
    math(EXPR number_of_tries "${number_of_tries} + 1")
endwhile()
if(number_of_tries GREATER 1)
    message(NOTICE "Had to git fetch more than once: ${number_of_tries} times.")
endif()
if(error_code)
    message(FATAL_ERROR "Failed to shallow-fetch '${GIT_TAG}' from '${GIT_REPOSITORY}'")
endif()

execute_process(
    COMMAND "${GIT_EXECUTABLE}" -C "${SOURCE_DIR}" -c advice.detachedHead=false checkout -q FETCH_HEAD RESULT_VARIABLE error_code
)
if(error_code)
    message(FATAL_ERROR "Failed to checkout '${GIT_TAG}' in '${SOURCE_DIR}'")
endif()

if(GIT_TAG_NAME)
    execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${SOURCE_DIR}" tag -f "${GIT_TAG_NAME}" HEAD RESULT_VARIABLE error_code)
    if(error_code)
        message(FATAL_ERROR "Failed to tag '${GIT_TAG_NAME}' in '${SOURCE_DIR}'")
    endif()
endif()
