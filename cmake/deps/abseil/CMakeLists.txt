cmake_minimum_required(VERSION 3.30)
if(NOT CMAKE_OBJECT_PATH_MAX)
  # Abseil has deeply nested, long filenames; leave room under Windows
  # toolchains' path limits even when the shared cache is in a deep directory.
  set(CMAKE_OBJECT_PATH_MAX 200)
endif()
project(cached_abseil C CXX)
if(NOT CMAKE_CXX_STANDARD)
  set(CMAKE_CXX_STANDARD 17)
endif()
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(BUILD_SHARED_LIBS "${ABSEIL_CACHE_SHARED}")
if(WIN32 AND BUILD_SHARED_LIBS)
  set(ABSL_BUILD_MONOLITHIC_SHARED_LIBS ON)
endif()
set(ABSL_ENABLE_INSTALL ON)
set(ABSL_BUILD_TESTING OFF)
set(ABSL_PROPAGATE_CXX_STD ON)
add_subdirectory("${ABSEIL_SOURCE_DIR}" a EXCLUDE_FROM_ALL)
export(
  EXPORT abslTargets
  NAMESPACE absl::
  FILE "${CMAKE_BINARY_DIR}/abseil-targets.cmake")
function(collect_archives directory)
  get_property(_targets DIRECTORY "${directory}" PROPERTY BUILDSYSTEM_TARGETS)
  foreach(_target IN LISTS _targets)
    get_target_property(_type "${_target}" TYPE)
    if(_type STREQUAL "STATIC_LIBRARY" OR _type STREQUAL "SHARED_LIBRARY")
      set_property(
        GLOBAL
        APPEND
        PROPERTY
          ASCIICHAT_ABSEIL_ARCHIVE_EXPRESSIONS "$<TARGET_FILE:${_target}>")
      set_property(
        GLOBAL
        APPEND
        PROPERTY ASCIICHAT_ABSEIL_TARGET_NAMES "absl::${_target}")
      set_property(
        GLOBAL
        APPEND
        PROPERTY ASCIICHAT_ABSEIL_BUILD_TARGETS "${_target}")
      if(WIN32 AND _type STREQUAL "SHARED_LIBRARY")
        set_property(
          GLOBAL
          APPEND
          PROPERTY
            ASCIICHAT_ABSEIL_ARCHIVE_EXPRESSIONS
            "$<TARGET_LINKER_FILE:${_target}>")
      endif()
    endif()
  endforeach()
  get_property(_subdirs DIRECTORY "${directory}" PROPERTY SUBDIRECTORIES)
  foreach(_subdir IN LISTS _subdirs)
    collect_archives("${_subdir}")
  endforeach()
endfunction()
collect_archives("${ABSEIL_SOURCE_DIR}")
get_property(_archives GLOBAL PROPERTY ASCIICHAT_ABSEIL_ARCHIVE_EXPRESSIONS)
get_property(_names GLOBAL PROPERTY ASCIICHAT_ABSEIL_TARGET_NAMES)
get_property(_build_targets GLOBAL PROPERTY ASCIICHAT_ABSEIL_BUILD_TARGETS)
set(_manifest "set(ASCIICHAT_ABSEIL_ARCHIVES\n")
foreach(_archive IN LISTS _archives)
  string(APPEND _manifest "  [==[${_archive}]==]\n")
endforeach()
string(APPEND _manifest ")\n")
string(APPEND _manifest "set(ASCIICHAT_ABSEIL_TARGETS\n")
foreach(_name IN LISTS _names)
  string(APPEND _manifest "  [==[${_name}]==]\n")
endforeach()
string(APPEND _manifest ")\n")
file(
  GENERATE
  OUTPUT "${CMAKE_BINARY_DIR}/abseil-archives.cmake"
  CONTENT "${_manifest}")
add_custom_command(
  OUTPUT "${CMAKE_BINARY_DIR}/abseil-ready.stamp"
  COMMAND "${CMAKE_COMMAND}" -E touch "${CMAKE_BINARY_DIR}/abseil-ready.stamp"
  DEPENDS ${_build_targets}
  VERBATIM)
add_custom_target(abseil-cache DEPENDS "${CMAKE_BINARY_DIR}/abseil-ready.stamp")
