function(protocol_version_from_git source_dir out_tag)
    set(${out_tag} "" PARENT_SCOPE)
    if(NOT GIT_EXECUTABLE OR NOT EXISTS "${source_dir}/.git")
        return()
    endif()

    execute_process(
        COMMAND "${GIT_EXECUTABLE}" tag --merged HEAD --sort=-version:refname --list "protocol/v*"
        WORKING_DIRECTORY "${source_dir}"
        OUTPUT_VARIABLE tags
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
        TIMEOUT 10
    )
    string(REPLACE "\n" ";" tags "${tags}")
    foreach(tag IN LISTS tags)
        if(tag MATCHES "^protocol/v(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)$")
            set(${out_tag} "${tag}" PARENT_SCOPE)
            return()
        endif()
    endforeach()
endfunction()

macro(protocol_version_detect)
    protocol_version_from_git("${ASCIICHAT_SOURCE_DIR}" _protocol_tag)
    if(_protocol_tag)
        message(STATUS "ACIP version from Git tag ${_protocol_tag}")
    else()
        file(STRINGS "${ASCIICHAT_SOURCE_DIR}/cmake/install/ProtocolVersion.txt" _protocol_tag LIMIT_COUNT 1)
        message(STATUS "ACIP version from recorded Git tag ${_protocol_tag}")
    endif()

    if(NOT _protocol_tag MATCHES "^protocol/v(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)$")
        message(FATAL_ERROR "Invalid ACIP tag '${_protocol_tag}'; expected protocol/vX.Y.Z")
    endif()
    set(ASCIICHAT_PROTOCOL_VERSION_MAJOR "${CMAKE_MATCH_1}")
    set(ASCIICHAT_PROTOCOL_VERSION_MINOR "${CMAKE_MATCH_2}")
    set(ASCIICHAT_PROTOCOL_VERSION_PATCH "${CMAKE_MATCH_3}")
endmacro()

if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
    find_program(GIT_EXECUTABLE NAMES git REQUIRED)
    get_filename_component(source_dir "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
    protocol_version_from_git("${source_dir}" tag)
    if(NOT tag)
        message(FATAL_ERROR "No stable protocol/vX.Y.Z Git tag is reachable from HEAD")
    endif()
    file(WRITE "${CMAKE_CURRENT_LIST_DIR}/ProtocolVersion.txt" "${tag}\n")
    message(STATUS "Recorded ${tag} for builds without the Git tag")
endif()
