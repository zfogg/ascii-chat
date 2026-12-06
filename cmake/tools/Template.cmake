cmake_minimum_required(VERSION 3.21)
cmake_path(ABSOLUTE_PATH BUILD_DIR NORMALIZE)
get_filename_component(source "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
include("${source}/cmake/init/Raplace.cmake")
asciichat_raplace_host("${source}" "${BUILD_DIR}" raplace)
set(cache "${BUILD_DIR}/raplace")
set(output "${cache}/generated")
set(browser "web/packages/shared/src/wasm/catalog.ts")
execute_process(
  COMMAND "${raplace}" render --root "${source}" --config-dir .raplace
    --cache "${cache}" --output "${output}"
  COMMAND_ERROR_IS_FATAL ANY)
file(COPY_FILE "${output}/${browser}" "${source}/${browser}" ONLY_IF_DIFFERENT)
