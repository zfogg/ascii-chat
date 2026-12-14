# =============================================================================
# yyjson - Fast JSON library
# =============================================================================
# yyjson is a fast JSON library used for structured logging output (writer)
# and GitHub API response parsing in the update checker (reader).
#
# Build Strategy:
#   1. Try to find system package via CMake config and pkg-config
#   2. If not found, build from submodule source (deps/ascii-chat-deps/yyjson)
#   3. Reuse a cached shared or static build matching the application

# Helper: build yyjson in its persistent child graph.
# The helper publishes only the canonical ascii-chat interface target.
include(${CMAKE_CURRENT_LIST_DIR}/../utils/SourceDependency.cmake)
set(_yyjson_module_dir "${CMAKE_CURRENT_LIST_DIR}")
macro(_yyjson_build_from_submodule source_dir label)
  asciichat_dependency_defaults()
  if(NOT EXISTS "${${source_dir}}/CMakeLists.txt")
    message(
      FATAL_ERROR
        "yyjson submodule not found at ${${source_dir}}\n"
        "Did you run 'git submodule update --init --recursive'?")
  endif()

  include("${_yyjson_module_dir}/../utils/CachedSource.cmake")
  asciichat_cached_source_copy(_yyjson_cached_source "${${source_dir}}" yyjson)

  # Build options — disable unused features to reduce binary size
  set(YYJSON_DISABLE_READER OFF)
  set(YYJSON_DISABLE_UTILS ON)
  set(YYJSON_DISABLE_INCR_READER OFF)
  set(YYJSON_BUILD_TESTS OFF)
  set(YYJSON_BUILD_FUZZER OFF)
  set(YYJSON_BUILD_MISC OFF)
  set(YYJSON_BUILD_DOC OFF)
  include("${_yyjson_module_dir}/../utils/CachedChildLibrary.cmake")
  set(ASCIICHAT_CACHED_LIBRARY_SHARED "${BUILD_SHARED_LIBS}")
  set(ASCIICHAT_YYJSON_DISABLE_UTILS ON)
  asciichat_cached_child_library(
    yyjson
    "${_yyjson_module_dir}/yyjson"
    "${_yyjson_cached_source}"
    YYJSON_SOURCE_DIR
    yyjson
    asciichat-yyjson-cached
    yyjson
    _yyjson_child_binary)
  unset(ASCIICHAT_CACHED_LIBRARY_SHARED)
  unset(ASCIICHAT_YYJSON_DISABLE_UTILS)
  target_include_directories(
    asciichat-yyjson-cached
    INTERFACE "${_yyjson_cached_source}/src")
  if(WIN32 AND BUILD_SHARED_LIBS)
    target_compile_definitions(
      asciichat-yyjson-cached
      INTERFACE YYJSON_IMPORTS=1)
    install(
      FILES "$<TARGET_FILE:asciichat-yyjson-cached>"
      DESTINATION bin
      COMPONENT Runtime)
  elseif(BUILD_SHARED_LIBS)
    # Preserve the versioned library and its soname symlinks from upstream.
    install(
      DIRECTORY "${_yyjson_child_binary}/lib/"
      DESTINATION lib
      COMPONENT Runtime
      FILES_MATCHING
      PATTERN "*yyjson*")
  endif()

  if(NOT TARGET asciichat-yyjson)
    add_library(asciichat-yyjson INTERFACE)
    target_link_libraries(asciichat-yyjson INTERFACE asciichat-yyjson-cached)
    target_include_directories(
      asciichat-yyjson
      INTERFACE "${_yyjson_cached_source}/src")
  endif()

  message(
    STATUS
      "Configured ${BoldGreen}yyjson${ColorReset} from submodule (${label})")
  message(STATUS "  Disabled: UTILS, INCR_READER, TESTS, FUZZER, MISC, DOC")
endmacro()

function(configure_yyjson)
  # iOS builds always use submodule source
  if(PLATFORM_IOS)
    message(
      STATUS
        "Configuring ${BoldBlue}yyjson${ColorReset} from submodule (iOS)...")
    set(YYJSON_SOURCE_DIR "${CMAKE_SOURCE_DIR}/deps/ascii-chat-deps/yyjson")
    _yyjson_build_from_submodule(YYJSON_SOURCE_DIR "iOS")
    return()
  endif()

  # Musl builds always use submodule source
  if(USE_MUSL)
    message(
      STATUS
        "Configuring ${BoldBlue}yyjson${ColorReset} from submodule (musl)...")
    set(YYJSON_SOURCE_DIR "${CMAKE_SOURCE_DIR}/deps/ascii-chat-deps/yyjson")
    _yyjson_build_from_submodule(YYJSON_SOURCE_DIR "musl")
    return()
  endif()

  # Release binaries must not depend on the Homebrew yyjson dylib version
  # installed on the build host.
  if(APPLE AND CMAKE_BUILD_TYPE STREQUAL "Release" AND NOT BUILD_SHARED_LIBS)
    message(
      STATUS
        "Configuring ${BoldBlue}yyjson${ColorReset} from submodule (macOS Release)..."
    )
    set(YYJSON_SOURCE_DIR "${CMAKE_SOURCE_DIR}/deps/ascii-chat-deps/yyjson")
    _yyjson_build_from_submodule(YYJSON_SOURCE_DIR "macOS Release")
    return()
  endif()

  # Non-musl: Try system package first, then submodule fallback
  find_package(yyjson QUIET CONFIG)

  if(NOT yyjson_FOUND)
    # Fall back to pkg-config if CMake config not found
    include(FindPkgConfig)
    pkg_check_modules(yyjson QUIET yyjson)

    # Create interface library for compatibility
    if(yyjson_FOUND AND NOT TARGET yyjson::yyjson)
      add_library(yyjson::yyjson INTERFACE IMPORTED)
      target_include_directories(
        yyjson::yyjson
        INTERFACE ${yyjson_INCLUDE_DIRS})
      target_link_libraries(yyjson::yyjson INTERFACE ${yyjson_LIBRARIES})
    endif()
  endif()

  # If still not found, build from submodule source
  if(NOT yyjson_FOUND)
    message(STATUS "System yyjson not found, building from source...")
    set(YYJSON_SOURCE_DIR "${CMAKE_SOURCE_DIR}/deps/ascii-chat-deps/yyjson")
    _yyjson_build_from_submodule(YYJSON_SOURCE_DIR "source")
    return()
  endif()

  # System package found
  if(NOT TARGET asciichat-yyjson)
    add_library(asciichat-yyjson INTERFACE)
    target_link_libraries(asciichat-yyjson INTERFACE yyjson::yyjson)
  endif()

  message(
    STATUS "Configured ${BoldGreen}yyjson${ColorReset} from system package")
  message(STATUS "  Target: asciichat-yyjson")
endfunction()
