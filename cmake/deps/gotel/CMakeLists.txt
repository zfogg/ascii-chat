cmake_minimum_required(VERSION 3.30)
project(cached_gotel LANGUAGES C CXX)
if(USE_MUSL OR CMAKE_SYSTEM_NAME STREQUAL "iOS")
  # The host pkg-config database can describe incompatible OpenSSL dependencies.
  # This child is supplied with explicit target-library locations instead.
  set(CMAKE_DISABLE_FIND_PACKAGE_PkgConfig TRUE)
endif()
include("${ASCIICHAT_GOTEL_REPO_ROOT}/deps/cmake-utils/DependencyCache.cmake")
# Nested FetchContent build trees belong to this keyed child graph.
set(DEPENDENCY_CACHE_BUILD_DIR "${CMAKE_BINARY_DIR}/dependencies")
file(MAKE_DIRECTORY "${DEPENDENCY_CACHE_BUILD_DIR}")
set(ASCIICHAT_GOTEL_CACHE_CHILD ON)
set(BUILD_TESTS "${GOTEL_CACHE_TEST_SUPPORT}")
set(BUILD_SHARED_LIBS "${ASCIICHAT_CACHED_LIBRARY_SHARED}")
if(BUILD_SHARED_LIBS)
  set(BUILD_STATIC_LIBS OFF)
else()
  set(BUILD_STATIC_LIBS ON)
endif()
add_library(asciichat-pcre2 INTERFACE)
target_include_directories(asciichat-pcre2 INTERFACE ${GOTEL_PCRE2_INCLUDES})
target_link_libraries(asciichat-pcre2 INTERFACE ${GOTEL_PCRE2_LIBRARY})
if(BUILD_SHARED_LIBS)
  add_library(asciichat-sqlite3 SHARED IMPORTED GLOBAL)
else()
  add_library(asciichat-sqlite3 STATIC IMPORTED GLOBAL)
endif()
set_target_properties(
  asciichat-sqlite3
  PROPERTIES
    IMPORTED_LOCATION "${GOTEL_SQLITE_RUNTIME}" IMPORTED_IMPLIB
    "${GOTEL_SQLITE_LIBRARY}" INTERFACE_INCLUDE_DIRECTORIES
    "${GOTEL_SQLITE_INCLUDES}")
add_library(asciichat-utf8proc STATIC IMPORTED GLOBAL)
set_target_properties(
  asciichat-utf8proc
  PROPERTIES
    IMPORTED_LOCATION "${GOTEL_UTF8PROC_LIBRARY}" INTERFACE_INCLUDE_DIRECTORIES
    "${GOTEL_UTF8PROC_INCLUDES}" INTERFACE_COMPILE_DEFINITIONS UTF8PROC_STATIC=1
)
find_package(OpenSSL REQUIRED)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
include("${ASCIICHAT_GOTEL_REPO_ROOT}/cmake/deps/Gotel.cmake")
add_custom_target(gotel-cached-ready DEPENDS gotel gotel_cxx otlp_c sequel)
if(GOTEL_CACHE_TEST_SUPPORT)
  add_dependencies(gotel-cached-ready gotel-testing)
endif()
