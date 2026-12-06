# The benchmark runners time production objects and launch the CLI. Build
# that dependency graph in Release so correctness targets can stay instrumented.
include(ExternalProject)

set(benchmark_cmake_args
    -DCMAKE_BUILD_TYPE:STRING=Release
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

# Keep dependency and SDK selection from the host build. Release derives its
# own cache directory under the shared root so it can coexist with Debug.
foreach(
  var
  IN
  ITEMS
  CMAKE_C_COMPILER
  CMAKE_CXX_COMPILER
  CMAKE_CXX_STANDARD
  CMAKE_TOOLCHAIN_FILE
  CMAKE_PREFIX_PATH
  CMAKE_OSX_ARCHITECTURES
  CMAKE_OSX_DEPLOYMENT_TARGET
  CMAKE_OSX_SYSROOT
  ASCIICHAT_DEPS_CACHE_ROOT
  ASCIICHAT_BUILD_DEPS_FROM_SOURCE
  USE_VCPKG
  VCPKG_TARGET_TRIPLET
  DEFER_NATIVE_BINARY
  Python3_EXECUTABLE)
  if(DEFINED ${var} AND NOT "${${var}}" STREQUAL "")
    string(REPLACE ";" "|" value "${${var}}")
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
