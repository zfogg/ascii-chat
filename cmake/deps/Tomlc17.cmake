# =============================================================================
# Tomlc17 Configuration Module
# =============================================================================
# This module handles tomlc17 dependency patching and setup.
#
# Prerequisites:
#   - cmake/utils/Patching.cmake must be included
#
# Outputs:
#   - Applies tomlc17-fix-align8-overflow.patch if needed
#   - Applies tomlc17-fix-windows-deprecation.patch if needed
# =============================================================================

get_filename_component(_tomlc17_repo "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
include("${_tomlc17_repo}/cmake/utils/Patching.cmake")
include("${_tomlc17_repo}/cmake/utils/CachedSource.cmake")

# Function definition (applies to all platforms)
function(configure_tomlc17)
  set(PATCHES_DIR "${_tomlc17_repo}/cmake/deps/patches")
  asciichat_cached_source_copy(
    DEP_DIR
    "${_tomlc17_repo}/deps/ascii-chat-deps/tomlc17"
    tomlc17
    PATCHES
    "${PATCHES_DIR}/tomlc17-upgrade-checked-align8.patch"
    "${PATCHES_DIR}/tomlc17-0-fix-align8-overflow.patch"
    "${PATCHES_DIR}/tomlc17-1-fix-windows-deprecation.patch")
  set(TOMLC17_SOURCE_DIR "${DEP_DIR}" PARENT_SCOPE)
  if(NOT TARGET asciichat-tomlc17)
    add_library(asciichat-tomlc17 INTERFACE)
    target_include_directories(asciichat-tomlc17 INTERFACE "${DEP_DIR}/src")
  endif()
  if(NOT TARGET asciichat::tomlc17)
    add_library(asciichat::tomlc17 ALIAS asciichat-tomlc17)
  endif()
  # Apply patch #0: align8 overflow fix (all platforms)
  apply_patch(
    TARGET_DIR
    "${DEP_DIR}"
    PATCH_FILE
    "${PATCHES_DIR}/tomlc17-0-fix-align8-overflow.patch"
    UPGRADE_FILE
    "${PATCHES_DIR}/tomlc17-upgrade-checked-align8.patch"
    PATCH_NUM
    0
    DESCRIPTION
    "Use checked arithmetic for align8"
    ASSUME_UNCHANGED
    src/tomlc17.c)

  # Apply patch #1: Windows deprecation fix (Windows only)
  apply_patch(
    TARGET_DIR
    "${DEP_DIR}"
    PATCH_FILE
    "${PATCHES_DIR}/tomlc17-1-fix-windows-deprecation.patch"
    PATCH_NUM
    1
    DESCRIPTION
    "Fix Windows deprecation warnings"
    PLATFORM
    WIN32
    ASSUME_UNCHANGED
    src/tomlc17.c)

  # Verify the source file exists
  if(NOT EXISTS "${DEP_DIR}/src/tomlc17.c")
    message(
      FATAL_ERROR "tomlc17 source file not found: ${DEP_DIR}/src/tomlc17.c")
  endif()

  set(_tomlc17_source_properties SKIP_PRECOMPILE_HEADERS ON SKIP_LINTING ON)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang")
    list(APPEND _tomlc17_source_properties COMPILE_FLAGS
         "-fno-sanitize=implicit-conversion")
  endif()
  set_source_files_properties(
    ${DEP_DIR}/src/tomlc17.c
    PROPERTIES ${_tomlc17_source_properties}
    DIRECTORY ${CMAKE_SOURCE_DIR})
  if((WIN32 OR (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT USE_MUSL)) AND NOT EMSCRIPTEN)
    include("${_tomlc17_repo}/cmake/utils/CachedChildLibrary.cmake")
    set(TOMLC17_SANITIZER_COMPILE_FLAGS "${ASCIICHAT_SANITIZER_COMPILE_FLAGS}")
    asciichat_cached_child_library(
      tomlc17
      "${_tomlc17_repo}/cmake/deps/tomlc17"
      "${DEP_DIR}"
      TOMLC17_SOURCE_DIR
      tomlc17
      asciichat-tomlc17-cached
      tomlc17
      _tomlc17_binary)
    target_link_libraries(asciichat-tomlc17 INTERFACE asciichat-tomlc17-cached)
  endif()
endfunction()
