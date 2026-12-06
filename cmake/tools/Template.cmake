cmake_minimum_required(VERSION 3.24)

get_filename_component(source "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
if(NOT BUILD_DIR)
  set(BUILD_DIR "${source}/build/templates")
endif()
cmake_path(ABSOLUTE_PATH BUILD_DIR NORMALIZE)
if(NOT SCOPE)
  set(SCOPE all)
endif()
if(NOT SCOPE MATCHES "^(all|native|web)$")
  message(FATAL_ERROR "Set SCOPE to all, native, or web")
endif()

include("${source}/cmake/init/Raplace.cmake")
asciichat_raplace_host("${source}" "${BUILD_DIR}" raplace)
set(archive "${BUILD_DIR}/raplace")
set(output "${archive}/generated")
execute_process(
  COMMAND
    "${raplace}"
    render
    --root
    "${source}"
    --config-dir
    .raplace
    --cache
    "${archive}"
    --output
    "${output}"
  COMMAND_ERROR_IS_FATAL ANY)

if(SCOPE STREQUAL "native")
  return()
endif()

set(snapshots
    web/packages/shared/src/wasm/catalog.ts
    web/packages/shared/src/utils/service.ts web/discovery/src/config/key.ts
    web/discovery/index.html)
if(SCOPE STREQUAL "all")
  list(APPEND snapshots rust/src/catalog.rs
       tests/python/ascii_chat_tests/service.py)
endif()
foreach(path IN LISTS snapshots)
  if(CHECK)
    execute_process(
      COMMAND
        "${CMAKE_COMMAND}" -E compare_files --ignore-eol "${output}/${path}"
        "${source}/${path}"
      RESULT_VARIABLE different)
    if(different)
      message(
        SEND_ERROR
          "Stale generated file ${path}. Run make templates and commit the result."
      )
    endif()
  else()
    file(COPY_FILE "${output}/${path}" "${source}/${path}" ONLY_IF_DIFFERENT)
  endif()
endforeach()
