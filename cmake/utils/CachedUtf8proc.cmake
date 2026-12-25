include_guard(GLOBAL)
get_filename_component(
  _ascii_chat_repo_root "${CMAKE_CURRENT_LIST_DIR}/../.."
  ABSOLUTE)
if(NOT TARGET utf8proc)
  include("${_ascii_chat_repo_root}/cmake/utils/CachedSource.cmake")
  asciichat_cached_source_copy(
    _utf8proc_source "${_ascii_chat_repo_root}/deps/ascii-chat-deps/utf8proc"
    utf8proc)
  set(_utf8proc_project "${_ascii_chat_repo_root}/cmake/deps/utf8proc")
  file(SHA256 "${_utf8proc_project}/CMakeLists.txt" _utf8proc_project_hash)
  set(_utf8proc_variables
      CMAKE_C_COMPILER
      CMAKE_C_COMPILER_TARGET
      CMAKE_TOOLCHAIN_FILE
      CMAKE_SYSROOT
      CMAKE_OSX_ARCHITECTURES
      CMAKE_OSX_SYSROOT
      CMAKE_OSX_DEPLOYMENT_TARGET
      CMAKE_AR
      CMAKE_RANLIB
      CMAKE_BUILD_TYPE
      CMAKE_C_STANDARD
      CMAKE_C_FLAGS
      CMAKE_C_FLAGS_DEBUG
      CMAKE_C_FLAGS_RELEASE
      CMAKE_C_FLAGS_RELWITHDEBINFO
      CMAKE_C_FLAGS_MINSIZEREL
      CMAKE_MSVC_RUNTIME_LIBRARY
      CMAKE_MAKE_PROGRAM
      DEPENDENCY_CACHE_ROOT
      DEPENDENCY_CACHE_SRC_DIR
      DEPENDENCY_CACHE_BUILD_DIR
      VCPKG_TARGET_TRIPLET
      VCPKG_HOST_TRIPLET)
  set(_utf8proc_parent_c_flags "${CMAKE_C_FLAGS}")
  if(
    WIN32
    AND
    NOT
    MINGW
    AND
    NOT
    "${CMAKE_C_FLAGS}"
    MATCHES
    "(^|[ \t])[-/]D_CRT_SECURE_NO_WARNINGS([= \t]|$)")
    string(APPEND CMAKE_C_FLAGS " -D_CRT_SECURE_NO_WARNINGS")
  endif()
  set(_utf8proc_init_text "")
  foreach(_variable IN LISTS _utf8proc_variables)
    if(DEFINED ${_variable} AND NOT "${${_variable}}" STREQUAL "")
      set(_utf8proc_value "${${_variable}}")
      # llvm-ranlib can be a symlink to llvm-ar and needs its original name.
      if(_variable MATCHES "^(CMAKE_TOOLCHAIN_FILE|CMAKE_MAKE_PROGRAM)$"
         AND IS_ABSOLUTE "${_utf8proc_value}" AND EXISTS "${_utf8proc_value}")
        file(REAL_PATH "${_utf8proc_value}" _utf8proc_value)
      endif()
      string(
        APPEND _utf8proc_init_text
        "set(${_variable} [==[${_utf8proc_value}]==] CACHE STRING \"\" FORCE)\n"
      )
    endif()
  endforeach()
  set(CMAKE_C_FLAGS "${_utf8proc_parent_c_flags}")
  if(CMAKE_CROSSCOMPILING AND NOT CMAKE_TOOLCHAIN_FILE)
    string(
      APPEND _utf8proc_init_text
      "set(CMAKE_SYSTEM_NAME [==[${CMAKE_SYSTEM_NAME}]==] CACHE STRING \"\" FORCE)\n"
      "set(CMAKE_SYSTEM_PROCESSOR [==[${CMAKE_SYSTEM_PROCESSOR}]==] CACHE STRING \"\" FORCE)\n"
    )
  endif()
  string(
    APPEND _utf8proc_init_text
    "set(UTF8PROC_SOURCE_DIR [==[${_utf8proc_source}]==] CACHE PATH \"\" FORCE)\n"
  )
  string(
    SHA256 _utf8proc_identity
    "ranlib-path-v2|${_utf8proc_project_hash}|${_utf8proc_init_text}|${CMAKE_GENERATOR}|${CMAKE_GENERATOR_PLATFORM}|${CMAKE_GENERATOR_TOOLSET}|${CMAKE_C_COMPILER_VERSION}"
  )
  string(SUBSTRING "${_utf8proc_identity}" 0 16 _utf8proc_identity)
  set(_utf8proc_cache
      "${DEPENDENCY_CACHE_BUILD_DIR}/utf8proc/${_utf8proc_identity}")
  set(_utf8proc_binary "${_utf8proc_cache}/build")
  set(_utf8proc_archive
      "${_utf8proc_binary}/lib/${CMAKE_STATIC_LIBRARY_PREFIX}utf8proc${CMAKE_STATIC_LIBRARY_SUFFIX}"
  )
  set(_utf8proc_init "${_utf8proc_cache}/initial.cmake")
  file(MAKE_DIRECTORY "${_utf8proc_cache}")
  if(EXISTS "${_utf8proc_init}")
    file(READ "${_utf8proc_init}" _utf8proc_old_init)
  endif()
  if(NOT _utf8proc_init_text STREQUAL _utf8proc_old_init)
    file(WRITE "${_utf8proc_init}" "${_utf8proc_init_text}")
  endif()
  add_custom_target(
    utf8proc-build
    COMMAND
      "${CMAKE_COMMAND}"
      "-DCACHED_DEPENDENCY_SOURCE=${_utf8proc_project}"
      "-DCACHED_DEPENDENCY_BUILD=${_utf8proc_binary}"
      "-DCACHED_DEPENDENCY_GENERATOR=${CMAKE_GENERATOR}"
      "-DCACHED_DEPENDENCY_GENERATOR_PLATFORM=${CMAKE_GENERATOR_PLATFORM}"
      "-DCACHED_DEPENDENCY_GENERATOR_TOOLSET=${CMAKE_GENERATOR_TOOLSET}"
      "-DCACHED_DEPENDENCY_INIT=${_utf8proc_init}"
      "-DCACHED_DEPENDENCY_TARGET=utf8proc"
      "-DCACHED_DEPENDENCY_CONFIG=${CMAKE_BUILD_TYPE}"
      -P
      "${_ascii_chat_repo_root}/cmake/utils/BuildCachedDependency.cmake"
    BYPRODUCTS "${_utf8proc_archive}"
    COMMENT "Checking cached utf8proc build"
    VERBATIM)
  add_library(utf8proc STATIC IMPORTED GLOBAL)
  set_target_properties(
    utf8proc
    PROPERTIES
      IMPORTED_LOCATION "${_utf8proc_archive}" INTERFACE_INCLUDE_DIRECTORIES
      "${_utf8proc_source}" INTERFACE_COMPILE_DEFINITIONS UTF8PROC_STATIC=1)
  add_dependencies(utf8proc utf8proc-build)
endif()
