include_guard(GLOBAL)

function(configure_worktree_sccache)
  if(
    USE_MUSL
    OR
    ASCIICHAT_ENABLE_COVERAGE
    OR
    NOT
    CMAKE_C_COMPILER_ID
    MATCHES
    "^(AppleClang|Clang|GNU)$"
    OR
    CMAKE_C_COMPILER_FRONTEND_VARIANT
    STREQUAL
    "MSVC"
    OR
    NOT
    CMAKE_GENERATOR
    MATCHES
    "Ninja|Makefiles")
    return()
  endif()

  # Set these for each compile, even on an already running server. Direct
  # mode can reuse a dependency manifest from another checkout.
  set(_env
      "${CMAKE_COMMAND}" -E env --unset=SCCACHE_BASEDIRS
      --unset=CARGO_INCREMENTAL SCCACHE_DIRECT=false)
  set(_roots "${CMAKE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}"
      "${ASCIICHAT_DEPS_CACHE_ROOT}" "${ASCIICHAT_DEPS_CACHE_DIR}")
  list(FILTER _roots EXCLUDE REGEX "^$")
  foreach(_root IN LISTS _roots)
    file(REAL_PATH "${_root}" _real_root)
    list(APPEND _roots "${_real_root}")
  endforeach()
  list(REMOVE_DUPLICATES _roots)
  foreach(_root IN LISTS _roots)
    list(APPEND _env --modify "SCCACHE_BASEDIRS=path_list_append:${_root}")
  endforeach()

  foreach(_language C CXX OBJC OBJCXX)
    if(NOT CMAKE_${_language}_COMPILER_LOADED)
      continue()
    endif()
    set(_launcher "${CMAKE_${_language}_COMPILER_LAUNCHER}")
    if(NOT _launcher MATCHES "(^|[/;\\\\])sccache(\\.exe)?$"
       OR _launcher MATCHES "SCCACHE_BASEDIRS=")
      continue()
    endif()

    # CMake launchers may use plain sccache or prefix it with cmake -E env.
    list(GET _launcher -1 _sccache)
    execute_process(
      COMMAND "${_sccache}" --version
      OUTPUT_VARIABLE _version ERROR_QUIET
      RESULT_VARIABLE _version_status)
    if(
      NOT
      _version_status
      EQUAL
      0
      OR
      NOT
      _version
      MATCHES
      "sccache ([0-9]+\\.[0-9]+\\.[0-9]+)"
      OR
      CMAKE_MATCH_1
      VERSION_LESS
      0.21)
      continue()
    endif()

    # Keep the environment in generated commands, not in the user's cache.
    set(CMAKE_${_language}_COMPILER_LAUNCHER "${_env};--;${_launcher}"
        PARENT_SCOPE)
    set(ASCIICHAT_WORKTREE_SCCACHE TRUE PARENT_SCOPE)
  endforeach()
endfunction()
