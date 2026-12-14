if(TARGET asciichat-expat)
  return()
endif()
include(${CMAKE_CURRENT_LIST_DIR}/../utils/SourceDependency.cmake)
function(asciichat_build_expat)
  asciichat_dependency_defaults()
  if(BUILD_SHARED_LIBS)
    set(_expat_linkage shared)
  else()
    set(_expat_linkage static)
  endif()
  set(_prefix "${DEPENDENCY_CACHE_BUILD_DIR}/expat/install/${_expat_linkage}")
  set(ASCIICHAT_EXPAT_PREFIX "${_prefix}" PARENT_SCOPE)
  set(CMAKE_INSTALL_PREFIX "${_prefix}")
  set(EXPAT_SHARED_LIBS ${BUILD_SHARED_LIBS})
  set(EXPAT_BUILD_DOCS OFF)
  set(EXPAT_BUILD_EXAMPLES OFF)
  set(EXPAT_BUILD_TESTS OFF)
  set(EXPAT_BUILD_TOOLS OFF)
  # Pass the upstream defaults explicitly so an existing parent CMake cache
  # and a fresh parent select the same child cache identity.
  foreach(_setting IN ITEMS DTD NS)
    if(NOT DEFINED EXPAT_${_setting})
      set(EXPAT_${_setting} ON)
    endif()
  endforeach()
  foreach(_setting IN ITEMS ATTR_INFO LARGE_SIZE)
    if(NOT DEFINED EXPAT_${_setting})
      set(EXPAT_${_setting} OFF)
    endif()
  endforeach()
  if(NOT DEFINED EXPAT_CHAR_TYPE)
    set(EXPAT_CHAR_TYPE char)
  endif()
  if(NOT DEFINED EXPAT_CONTEXT_BYTES)
    set(EXPAT_CONTEXT_BYTES 1024)
  endif()
  dependency_cache_declare(
    expat
    BINARY_DIR
    "${DEPENDENCY_CACHE_BUILD_DIR}/expat"
    URL
    https://github.com/libexpat/libexpat/releases/download/R_2_5_0/expat-2.5.0.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP
    TRUE
    EXCLUDE_FROM_ALL)
  fetchcontent_getproperties(expat)
  if(NOT expat_POPULATED)
    dependency_cache_populate(expat)
  endif()
  include(
    "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../utils/CachedChildLibrary.cmake")
  set(EXPAT_CACHE_SHARED "${BUILD_SHARED_LIBS}")
  set(ASCIICHAT_CACHED_LIBRARY_SHARED "${BUILD_SHARED_LIBS}")
  asciichat_cached_child_library(
    expat
    "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/expat"
    "${expat_SOURCE_DIR}"
    EXPAT_SOURCE_DIR
    expat
    expat
    expat
    _expat_child_binary)
  unset(ASCIICHAT_CACHED_LIBRARY_SHARED)
  set(expat_BINARY_DIR "${_expat_child_binary}/upstream")
  file(MAKE_DIRECTORY "${expat_BINARY_DIR}")
  if(NOT BUILD_SHARED_LIBS)
    target_compile_definitions(expat INTERFACE XML_STATIC)
  endif()
  set(_expat_install_binary "${expat_BINARY_DIR}")
  set(_asciichat_expat_source "${expat_SOURCE_DIR}" PARENT_SCOPE)
  set(_asciichat_expat_binary "${expat_BINARY_DIR}" PARENT_SCOPE)
  if(NOT TARGET asciichat-expat-stage)
    if(BUILD_SHARED_LIBS)
      add_custom_target(
        asciichat-expat-stage
        COMMAND
          "${CMAKE_COMMAND}" --install "${_expat_install_binary}" --prefix
          "${_prefix}"
        DEPENDS expat
        VERBATIM)
    else()
      add_custom_target(
        asciichat-expat-stage
        COMMAND
          "${CMAKE_COMMAND}"
          "-DINSTALL_BUILD=${_expat_install_binary}"
          "-DINSTALL_PREFIX=${_prefix}"
          "-DINPUT_ARCHIVE=$<TARGET_FILE:expat>"
          "-DSTAGED_ARCHIVE=${_prefix}/lib/${CMAKE_STATIC_LIBRARY_PREFIX}expat${CMAKE_STATIC_LIBRARY_SUFFIX}"
          "-DSTAGED_HEADER=${_prefix}/include/expat.h"
          -P
          "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../utils/StageCachedInstall.cmake"
        DEPENDS expat
        VERBATIM)
    endif()
  endif()
endfunction()
asciichat_build_expat()
if(NOT TARGET asciichat-expat)
  add_library(asciichat-expat INTERFACE)
  if(TARGET expat)
    target_link_libraries(asciichat-expat INTERFACE expat)
  elseif(TARGET expat::expat)
    target_link_libraries(asciichat-expat INTERFACE expat::expat)
  else()
    message(FATAL_ERROR "Expat target is required")
  endif()
  target_include_directories(
    asciichat-expat
    INTERFACE "${_asciichat_expat_source}/lib" "${_asciichat_expat_binary}")
endif()
