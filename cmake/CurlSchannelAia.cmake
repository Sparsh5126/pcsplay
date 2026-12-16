# Apply the tracked extension to a build-local copy, leaving the submodule clean.
find_package(Git REQUIRED)
set(_aia_patch "${CMAKE_CURRENT_LIST_DIR}/curl-schannel-aia.patch")
set(CHIAKI_CURL_SOURCE_DIR "${CMAKE_CURRENT_BINARY_DIR}/curl-patched-source")
file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/curl/"
    DESTINATION "${CHIAKI_CURL_SOURCE_DIR}" PATTERN ".git" EXCLUDE)
# Refresh patch inputs even if the previous patched copy has newer timestamps.
foreach(_input include/curl/curl.h lib/vtls/schannel_verify.c)
    configure_file("${CMAKE_CURRENT_SOURCE_DIR}/curl/${_input}"
        "${CHIAKI_CURL_SOURCE_DIR}/${_input}" COPYONLY)
endforeach()
# Run git apply from inside the copy, which gets its own empty repository.
# Otherwise git finds the enclosing source repository, skips every path in the
# (ignored) build directory and still exits 0, leaving the copy unpatched.
# GIT_CEILING_DIRECTORIES and GIT_DIR do not prevent this with MSYS2 git.
if(NOT EXISTS "${CHIAKI_CURL_SOURCE_DIR}/.git")
    execute_process(COMMAND "${GIT_EXECUTABLE}" init -q .
        WORKING_DIRECTORY "${CHIAKI_CURL_SOURCE_DIR}"
        RESULT_VARIABLE _init_result)
    if(NOT _init_result EQUAL 0)
        message(FATAL_ERROR "Failed to create a repository for the Schannel AIA patch")
    endif()
endif()
set(_aia_git "${GIT_EXECUTABLE}" apply)
execute_process(COMMAND ${_aia_git} --check "${_aia_patch}"
    WORKING_DIRECTORY "${CHIAKI_CURL_SOURCE_DIR}"
    RESULT_VARIABLE _can_apply)
if(NOT _can_apply EQUAL 0)
    message(FATAL_ERROR "Bundled curl does not match the Schannel AIA patch")
endif()
execute_process(COMMAND ${_aia_git} "${_aia_patch}"
    WORKING_DIRECTORY "${CHIAKI_CURL_SOURCE_DIR}"
    RESULT_VARIABLE _apply_result)
if(NOT _apply_result EQUAL 0)
    message(FATAL_ERROR "Failed to apply the Schannel AIA patch")
endif()
file(STRINGS "${CHIAKI_CURL_SOURCE_DIR}/include/curl/curl.h" _aia_define
    REGEX "CURLSSLOPT_SCHANNEL_AIA")
if(NOT _aia_define)
    message(FATAL_ERROR "Schannel AIA patch reported success but curl.h is unpatched")
endif()
