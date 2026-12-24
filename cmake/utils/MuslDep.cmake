# =============================================================================
# MuslDep.cmake - Common setup and utilities for musl dependency builds
# =============================================================================
# This file provides shared setup for musl builds. Individual dependency files
# (Zstd.cmake, Yyjson.cmake, etc.) handle their own musl-specific build logic
# using the variables and functions defined here.
#
# When USE_MUSL=ON, dependencies are built from source instead of using system
# packages. This file validates required tools and sets up common variables.
# =============================================================================

if(NOT USE_MUSL)
  return()
endif()

# =============================================================================
# Validate required programs for musl builds
# =============================================================================
# Set variables for use in ExternalProject commands
message(STATUS "Building dependencies from source for musl libc...")
message(
  STATUS
    "  dependency compiler: ${ASCIICHAT_CLANG_EXECUTABLE} ${ASCIICHAT_MUSL_TARGET_FLAG}"
)

include(FetchContent)

# ExternalProject embeds logged commands in a quoted CMake string. Autoconf
# then expands $CFLAGS and $LDFLAGS without interpreting embedded quotes.
# Parse the toolchain's shell syntax once, before either expansion.
function(_musl_dependency_flags output)
  string(JOIN " " flags ${ARGN})
  separate_arguments(words UNIX_COMMAND "${flags}")
  foreach(word IN LISTS words)
    if(word MATCHES "[ \t\n]")
      message(
        FATAL_ERROR "Autoconf requires whitespace-free musl flag paths: ${word}"
      )
    endif()
  endforeach()
  list(JOIN words " " flags)
  set(${output} "${flags}" PARENT_SCOPE)
endfunction()

_musl_dependency_flags(MUSL_DEP_LDFLAGS "${CMAKE_EXE_LINKER_FLAGS}"
                       "${CMAKE_C_STANDARD_LIBRARIES}")

# Validate that MUSL_DEPS_DIR_STATIC is properly set
if(NOT MUSL_DEPS_DIR_STATIC
   OR MUSL_DEPS_DIR_STATIC STREQUAL "" OR MUSL_DEPS_DIR_STATIC STREQUAL "/")
  message(
    FATAL_ERROR
      "MUSL_DEPS_DIR_STATIC is not properly set (value: '${MUSL_DEPS_DIR_STATIC}'). "
      "This usually means CMAKE_BUILD_TYPE was empty when the dependency cache was configured. "
      "Please specify -DCMAKE_BUILD_TYPE=Release (or Debug) on the command line."
  )
endif()

# =============================================================================
# Kernel headers for musl (needed for ALSA, V4L2, etc.)
# =============================================================================
set(KERNEL_HEADERS_DIR "${DEPENDENCY_CACHE_SRC_DIR}/linux-headers")
# The toolchain is loaded before this module, so dependency subprojects that
# consume the global C/C++ flags would otherwise miss the staged kernel
# headers.  Keep the explicit path in both language flag sets after the cache
# location is known.
string(APPEND CMAKE_C_FLAGS " -isystem \"${KERNEL_HEADERS_DIR}\"")
string(APPEND CMAKE_CXX_FLAGS " -isystem \"${KERNEL_HEADERS_DIR}\"")

# Find and copy kernel headers if needed
set(_asciichat_kernel_header_found FALSE)
set(KERNEL_HEADER_SEARCH_PATHS
    "/usr/include/linux" "/usr/include/x86_64-linux-gnu/asm" "/usr/include/asm"
    "/usr/include/asm-generic")

foreach(HEADER_PATH ${KERNEL_HEADER_SEARCH_PATHS})
  if(EXISTS "${HEADER_PATH}")
    set(_asciichat_kernel_header_found TRUE)
    break()
  endif()
endforeach()

if(_asciichat_kernel_header_found)
  file(MAKE_DIRECTORY "${KERNEL_HEADERS_DIR}")
  file(LOCK "${KERNEL_HEADERS_DIR}/.populate.lock" GUARD FILE TIMEOUT 1200)
  if(NOT EXISTS "${KERNEL_HEADERS_DIR}/.complete")
    message(STATUS "Copying kernel headers to ${KERNEL_HEADERS_DIR}...")

    if(EXISTS "/usr/include/linux")
      file(COPY "/usr/include/linux" DESTINATION "${KERNEL_HEADERS_DIR}")
    endif()

    # Detect architecture-specific header path
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64|ARM64")
      set(_ASM_ARCH_PATH "/usr/include/aarch64-linux-gnu/asm")
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|amd64|AMD64")
      set(_ASM_ARCH_PATH "/usr/include/x86_64-linux-gnu/asm")
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "i686|i386")
      set(_ASM_ARCH_PATH "/usr/include/i386-linux-gnu/asm")
    else()
      set(_ASM_ARCH_PATH "")
    endif()

    if(_ASM_ARCH_PATH AND EXISTS "${_ASM_ARCH_PATH}")
      file(COPY "${_ASM_ARCH_PATH}" DESTINATION "${KERNEL_HEADERS_DIR}")
    elseif(EXISTS "/usr/include/asm")
      file(COPY "/usr/include/asm" DESTINATION "${KERNEL_HEADERS_DIR}")
    else()
      message(
        STATUS
          "No arch-specific asm headers found, creating symlink to asm-generic")
      file(CREATE_LINK "${KERNEL_HEADERS_DIR}/asm-generic"
           "${KERNEL_HEADERS_DIR}/asm" SYMBOLIC)
    endif()

    if(EXISTS "/usr/include/asm-generic")
      file(COPY "/usr/include/asm-generic" DESTINATION "${KERNEL_HEADERS_DIR}")
    endif()

    file(WRITE "${KERNEL_HEADERS_DIR}/.complete" "kernel headers staged\n")
    message(STATUS "Kernel headers copied successfully")
  else()
    message(
      STATUS
        "Using cached ${BoldBlue}kernel headers${ColorReset} from ${BoldMagenta}${KERNEL_HEADERS_DIR}${ColorReset}"
    )
  endif()

  # Keep configure-time dependency builds on the same target headers as the
  # CMake toolchain.  Without this, Autoconf projects silently search the
  # host /usr/include and can emit glibc-only symbols into musl archives.
  execute_process(
    COMMAND "${CMAKE_C_COMPILER}" -print-resource-dir
    OUTPUT_VARIABLE
      ASCIICHAT_CLANG_RESOURCE_DIR OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY)
  _musl_dependency_flags(
    MUSL_KERNEL_CFLAGS
    "--target=${MUSL_TARGET} -nostdinc -isystem \"${ASCIICHAT_CLANG_RESOURCE_DIR}/include\" -isystem \"${MUSL_INCLUDE_DIR}\" -isystem \"${KERNEL_HEADERS_DIR}\" -fPIC"
  )
  if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64|ARM64")
    # Debian's AArch64 libgcc outlines atomics through lse-init.o, which
    # calls glibc-only __getauxval. Musl exports getauxval instead. Keep
    # dependency builds on baseline inline atomics so no glibc-only helper
    # is pulled into the static musl artifacts.
    string(APPEND MUSL_KERNEL_CFLAGS " -mno-outline-atomics")
  endif()
else()
  message(
    WARNING
      "Kernel headers not found in common locations. Install linux-libc-dev or kernel-headers package."
  )
endif()

# Save current output directories (restored by individual dependency files)
set(_SAVED_ARCHIVE_OUTPUT_DIR ${CMAKE_ARCHIVE_OUTPUT_DIRECTORY})
set(_SAVED_LIBRARY_OUTPUT_DIR ${CMAKE_LIBRARY_OUTPUT_DIRECTORY})
