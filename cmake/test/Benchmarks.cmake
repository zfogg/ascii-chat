# The benchmark runners time production objects and launch the CLI. Build
# that dependency graph in Release so correctness targets can stay instrumented.
include(ExternalProject)

set(benchmark_cmake_args
    -DCMAKE_BUILD_TYPE:STRING=Release
    -DBUILD_SHARED_LIBS:BOOL=OFF
    -DCMAKE_EXPORT_COMPILE_COMMANDS:BOOL=ON
    -DBUILD_TESTS:BOOL=ON
    -DASCIICHAT_BENCHMARK_SUBBUILD:INTERNAL=ON
    -DASCIICHAT_ENABLE_SANITIZERS:BOOL=OFF
    -DASCIICHAT_ENABLE_COVERAGE:BOOL=OFF
    -DASCIICHAT_ENABLE_ANALYZERS:BOOL=OFF
    -DASCIICHAT_BUILD_WITH_PANIC:BOOL=OFF
    -DASCIICHAT_ENFORCE_STATIC_RELEASE:BOOL=OFF
    -DUSE_CPACK:BOOL=OFF
    -DUSE_MUSL:BOOL=OFF
    -DCMAKE_C_FLAGS:STRING=
    -DCMAKE_CXX_FLAGS:STRING=
    -DCMAKE_EXE_LINKER_FLAGS:STRING=
    -DCMAKE_SHARED_LINKER_FLAGS:STRING=)

# Forward CMAKE_LINKER_TYPE (and custom WILD vars) only when the user
# explicitly selected a linker. An auto-selected Debug linker such as WILD must
# not lock the Release (ThinLTO) benchmark sub-build away from choosing an
# LTO-compatible linker via cmake-utils + LtoLinker.cmake.
set(_benchmark_forward_linker_vars CMAKE_UTILS_LINKER CMAKE_UTILS_LINKER_ORDER)
if(
  CMAKE_LINKER_TYPE AND NOT
  (DEFINED CMAKE_UTILS_INTERNAL_LINKER_TYPE
            AND CMAKE_LINKER_TYPE STREQUAL CMAKE_UTILS_INTERNAL_LINKER_TYPE))
  list(
    APPEND
    _benchmark_forward_linker_vars
    CMAKE_LINKER_TYPE
    CMAKE_C_USING_LINKER_WILD
    CMAKE_CXX_USING_LINKER_WILD
    CMAKE_C_USING_LINKER_MODE
    CMAKE_CXX_USING_LINKER_MODE)
endif()

# Keep dependency and SDK selection from the host build. Release derives its
# own cache directory under the shared root so it can coexist with Debug.
foreach(
  var
  IN
  ITEMS
  CMAKE_C_COMPILER
  CMAKE_CXX_COMPILER
  CMAKE_CXX_STANDARD
  ${_benchmark_forward_linker_vars}
  CMAKE_TOOLCHAIN_FILE
  CMAKE_PREFIX_PATH
  CMAKE_OSX_ARCHITECTURES
  CMAKE_OSX_DEPLOYMENT_TARGET
  CMAKE_OSX_SYSROOT
  DEPENDENCY_CACHE_ROOT
  ASCIICHAT_BUILD_DEPS_FROM_SOURCE
  USE_VCPKG
  VCPKG_TARGET_TRIPLET
  DEFER_NATIVE_BINARY
  Python3_EXECUTABLE)
  if(DEFINED ${var} AND NOT "${${var}}" STREQUAL "")
    set(value "${${var}}")
    # A Debug parent can use DLLs, including the release-only ASan triplet.
    # Let the child's toolchain populate its own static package search paths.
    if(WIN32 AND VCPKG_TARGET_TRIPLET MATCHES "^([^-]+)-windows(-release)?$")
      set(_static_triplet "${CMAKE_MATCH_1}-windows-static")
      if(var STREQUAL "VCPKG_TARGET_TRIPLET")
        set(value "${_static_triplet}")
      elseif(var STREQUAL "CMAKE_PREFIX_PATH")
        list(FILTER value EXCLUDE REGEX "/${VCPKG_TARGET_TRIPLET}(/|$)")
      endif()
    endif()
    string(REPLACE ";" "|" value "${value}")
    list(APPEND benchmark_cmake_args "-D${var}:STRING=${value}")
  endif()
endforeach()

externalproject_add(
  benchmark-tests
  SOURCE_DIR "${CMAKE_SOURCE_DIR}"
  BINARY_DIR "${CMAKE_BINARY_DIR}/benchmarks"
  PREFIX "${CMAKE_BINARY_DIR}/benchmark-build"
  CMAKE_GENERATOR Ninja
  CMAKE_ARGS ${benchmark_cmake_args}
  LIST_SEPARATOR "|"
  BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --target benchmark-tests
  BUILD_ALWAYS TRUE
  INSTALL_COMMAND ""
  EXCLUDE_FROM_ALL TRUE)
