cmake_minimum_required(VERSION 3.30)
project(cached_rnp LANGUAGES C CXX)

if(USE_MUSL OR PLATFORM_IOS)
  # Host pkg-config metadata does not describe the target's OpenSSL.
  set(CMAKE_DISABLE_FIND_PACKAGE_PkgConfig TRUE)
endif()

# Source checkouts and patch markers are shared with the parent. Generated
# dependency graphs stay inside this locked child build.
set(DEPENDENCY_CACHE_BUILD_DIR "${CMAKE_BINARY_DIR}/deps" CACHE PATH "" FORCE)
include("${ASCIICHAT_RNP_REPO_ROOT}/deps/cmake-utils/DependencyCache.cmake")
find_package(OpenSSL REQUIRED)
find_package(ZLIB REQUIRED)
find_package(BZip2 QUIET)
set(ASCIICHAT_RNP_CACHE_CHILD ON)
include("${ASCIICHAT_RNP_REPO_ROOT}/cmake/deps/RNP.cmake")

set(_rnp_output_targets librnp json-c sexpp)
if(BUILD_SHARED_LIBS AND BUILD_STATIC_LIBS)
  list(APPEND _rnp_output_targets librnp-static json-c-static sexpp-static)
endif()
foreach(_target IN LISTS _rnp_output_targets)
  set_target_properties(
    ${_target} PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib" LIBRARY_OUTPUT_DIRECTORY
                          "${CMAKE_BINARY_DIR}/lib" RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
  foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
    set_target_properties(
      ${_target} PROPERTIES "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
                            "LIBRARY_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
                            "RUNTIME_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/bin")
  endforeach()
endforeach()

fetchcontent_getproperties(rnp SOURCE_DIR _rnp_source BINARY_DIR _rnp_binary)
file(GLOB _rnp_public_headers CONFIGURE_DEPENDS "${_rnp_source}/include/rnp/*.h")
set(_rnp_header_stamp "${CMAKE_BINARY_DIR}/interface/.headers.stamp")
set(_rnp_staged_headers "${CMAKE_BINARY_DIR}/interface/rnp/rnp_export.h")
foreach(_header IN LISTS _rnp_public_headers)
  get_filename_component(_header_name "${_header}" NAME)
  list(APPEND _rnp_staged_headers "${CMAKE_BINARY_DIR}/interface/rnp/${_header_name}")
endforeach()
add_custom_command(
  OUTPUT "${_rnp_header_stamp}"
  BYPRODUCTS ${_rnp_staged_headers}
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_BINARY_DIR}/interface/rnp"
  COMMAND "${CMAKE_COMMAND}" -E copy_directory "${_rnp_source}/include/rnp" "${CMAKE_BINARY_DIR}/interface/rnp"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${_rnp_binary}/src/lib/rnp/rnp_export.h"
          "${CMAKE_BINARY_DIR}/interface/rnp/rnp_export.h"
  COMMAND "${CMAKE_COMMAND}" -E touch "${_rnp_header_stamp}"
  DEPENDS librnp ${_rnp_public_headers} "${_rnp_binary}/src/lib/rnp/rnp_export.h"
  VERBATIM)
add_custom_target(rnp-ready DEPENDS "${_rnp_header_stamp}")
if(BUILD_SHARED_LIBS AND BUILD_STATIC_LIBS)
  add_dependencies(rnp-ready librnp-static json-c-static sexpp-static)
endif()
