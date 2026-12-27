cmake_minimum_required(VERSION 3.30)

foreach(
  _required CACHED_DEPENDENCY_SOURCE CACHED_DEPENDENCY_BUILD
  CACHED_DEPENDENCY_GENERATOR CACHED_DEPENDENCY_INIT CACHED_DEPENDENCY_TARGET)
  if(NOT DEFINED ${_required} OR "${${_required}}" STREQUAL "")
    message(FATAL_ERROR "${_required} is required")
  endif()
endforeach()

file(MAKE_DIRECTORY "${CACHED_DEPENDENCY_BUILD}")
file(LOCK "${CACHED_DEPENDENCY_BUILD}/.build.lock" GUARD PROCESS TIMEOUT 1200)
set(_needs_configure FALSE)
if(NOT EXISTS "${CACHED_DEPENDENCY_BUILD}/CMakeCache.txt")
  set(_needs_configure TRUE)
else()
  # Reconfigure if the cached build references a removed worktree source path.
  file(
    STRINGS "${CACHED_DEPENDENCY_BUILD}/CMakeCache.txt" _cached_home_lines
    REGEX "^CMAKE_HOME_DIRECTORY:INTERNAL=")
  if(_cached_home_lines)
    list(GET _cached_home_lines 0 _cached_home_line)
    string(REGEX REPLACE "^CMAKE_HOME_DIRECTORY:INTERNAL=" "" _cached_home
           "${_cached_home_line}")
    if(NOT EXISTS "${_cached_home}/CMakeLists.txt")
      file(
        REMOVE "${CACHED_DEPENDENCY_BUILD}/CMakeCache.txt"
        "${CACHED_DEPENDENCY_BUILD}/build.ninja"
        "${CACHED_DEPENDENCY_BUILD}/Makefile")
      set(_needs_configure TRUE)
    endif()
  endif()
  if(NOT _needs_configure)
    if(CACHED_DEPENDENCY_GENERATOR MATCHES "^Ninja"
       AND NOT EXISTS "${CACHED_DEPENDENCY_BUILD}/build.ninja")
      # A failed configure can leave CMakeCache.txt without a usable build
      # graph.
      set(_needs_configure TRUE)
    elseif(CACHED_DEPENDENCY_GENERATOR MATCHES "Makefiles"
           AND NOT EXISTS "${CACHED_DEPENDENCY_BUILD}/Makefile")
      set(_needs_configure TRUE)
    endif()
  endif()
endif()
if(_needs_configure)
  set(_configure_command
      "${CMAKE_COMMAND}"
      -S
      "${CACHED_DEPENDENCY_SOURCE}"
      -B
      "${CACHED_DEPENDENCY_BUILD}"
      -G
      "${CACHED_DEPENDENCY_GENERATOR}"
      -C
      "${CACHED_DEPENDENCY_INIT}")
  if(CACHED_DEPENDENCY_GENERATOR_PLATFORM)
    list(APPEND _configure_command -A "${CACHED_DEPENDENCY_GENERATOR_PLATFORM}")
  endif()
  if(CACHED_DEPENDENCY_GENERATOR_TOOLSET)
    list(APPEND _configure_command -T "${CACHED_DEPENDENCY_GENERATOR_TOOLSET}")
  endif()
  execute_process(COMMAND ${_configure_command} RESULT_VARIABLE _result)
  if(NOT _result STREQUAL "0")
    message(FATAL_ERROR "Cached dependency configure failed: ${_result}")
  endif()
endif()
if(CACHED_DEPENDENCY_CONFIGURE_ONLY)
  return()
endif()
set(_build_command "${CMAKE_COMMAND}" --build "${CACHED_DEPENDENCY_BUILD}"
    --target "${CACHED_DEPENDENCY_TARGET}")
if(CACHED_DEPENDENCY_CONFIG)
  list(APPEND _build_command --config "${CACHED_DEPENDENCY_CONFIG}")
endif()
execute_process(COMMAND ${_build_command} RESULT_VARIABLE _result)
if(NOT _result STREQUAL "0")
  message(FATAL_ERROR "Cached dependency build failed: ${_result}")
endif()
