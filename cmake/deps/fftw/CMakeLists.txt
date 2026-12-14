cmake_minimum_required(VERSION 3.30)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
project(cached_fftw LANGUAGES C)
# CMake can resolve Homebrew's llvm-ranlib symlink to llvm-ar when it creates
# the archive finish rule.  Keep the ranlib operation explicit for FFTW's
# static archive, since llvm-ar requires an operation when invoked by path.
if(CMAKE_RANLIB)
  set(CMAKE_C_ARCHIVE_FINISH "${CMAKE_RANLIB} <TARGET>" CACHE STRING "" FORCE)
endif()
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(BUILD_TESTS OFF)
set(ENABLE_THREADS OFF)
set(ENABLE_OPENMP OFF)
set(ENABLE_FLOAT ON)
set(ENABLE_LONG_DOUBLE OFF)
set(DISABLE_FORTRAN ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
add_subdirectory("${FFTW_SOURCE_DIR}" upstream EXCLUDE_FROM_ALL)
if(CMAKE_RANLIB)
  set(CMAKE_C_ARCHIVE_FINISH "${CMAKE_RANLIB} <TARGET>" CACHE STRING "" FORCE)
endif()
set_target_properties(
  fftw3f
  PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
foreach(_config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    fftw3f
    PROPERTIES "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib")
endforeach()
