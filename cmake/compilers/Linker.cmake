# =============================================================================
# Unified Linker Selection and Effective Linker Introspection
# =============================================================================
# Thin project adapter over deps/cmake-utils (Multiple.cmake,
# LinkerSummary.cmake,
# AppleObjcLinker.cmake). Safe to include both pre-project() (from Init.cmake
# and toolchains/Musl.cmake) and post-project() (from Flags.cmake and
# StatusMessages.cmake).
#
# Platform defaults come from cmake-utils:
#   - Compilers (llvm -> gnu -> msvc):
#       Linux / macOS: LLVM -> GNU
#       Windows:       LLVM -> GNU -> MSVC
# - Linkers (wild -> mold -> lld -> gold -> ld-prime -> ld64 -> ld -> link.exe):
# Linux: WILD -> MOLD -> LLVM (lld) -> GOLD (non-musl) -> MATCHING -> LD ->
# SYSTEM
#       macOS:   MOLD -> LLVM (ld64.lld) -> LD_PRIME -> LD64 -> LD -> SYSTEM
# Windows: LLVM (lld-link / ld.lld) -> LD (MinGW) -> MSVC (link.exe) -> SYSTEM
#
# Exported canonical variables:
# - ASCIICHAT_LINKER_NAME : wild, mold, lld, gold, ld-prime, ld64, bfd, ld,
# link, system
# - ASCIICHAT_LINKER_TYPE : WILD, MOLD, LLD, GOLD, APPLE_CLASSIC, BFD, SYSTEM,
# MSVC, DEFAULT
#   - ASCIICHAT_LINKER_EXECUTABLE : resolved full path to the linker binary
# - ASCIICHAT_LINKER_FLAG : compiler driver flag (--ld-path=..., -fuse-ld=...,
# or "")
# - ASCIICHAT_LINKER_VERSION : concise version banner (populated post-project)
# - ASCIICHAT_IPO_DISPLAY : Disabled / Enabled (ThinLTO) / Enabled (ThinLTO +
# sccache DTLTO)
# =============================================================================
include_guard(GLOBAL)

set(_asciichat_cmake_utils_dir
    "${CMAKE_CURRENT_LIST_DIR}/../../deps/cmake-utils")
include("${_asciichat_cmake_utils_dir}/build_system/Multiple.cmake")
include("${_asciichat_cmake_utils_dir}/build_system/LinkerSummary.cmake")
include("${_asciichat_cmake_utils_dir}/build_system/AppleObjcLinker.cmake")

function(_asciichat_sync_linker_vars)
  set(ASCIICHAT_LINKER_NAME "${CMAKE_UTILS_EFFECTIVE_LINKER_NAME}"
      CACHE INTERNAL "Canonical linker name" FORCE)
  set(ASCIICHAT_LINKER_TYPE "${CMAKE_UTILS_EFFECTIVE_LINKER_TYPE}"
      CACHE INTERNAL "Canonical CMake linker type" FORCE)
  set(ASCIICHAT_LINKER_EXECUTABLE "${CMAKE_UTILS_EFFECTIVE_LINKER_EXECUTABLE}"
      CACHE INTERNAL "Resolved linker executable" FORCE)
  set(ASCIICHAT_LINKER_FLAG "${CMAKE_UTILS_EFFECTIVE_LINKER_FLAG}"
      CACHE INTERNAL "Driver flag for selected linker" FORCE)
  set(ASCIICHAT_LINKER_VERSION "${CMAKE_UTILS_EFFECTIVE_LINKER_VERSION}"
      CACHE INTERNAL "Resolved linker version string" FORCE)
  set(ASCIICHAT_IPO_DISPLAY "${CMAKE_UTILS_IPO_SUMMARY}"
      CACHE INTERNAL "IPO/LTO status summary" FORCE)

  set(ASCIICHAT_LINKER_NAME "${CMAKE_UTILS_EFFECTIVE_LINKER_NAME}" PARENT_SCOPE)
  set(ASCIICHAT_LINKER_TYPE "${CMAKE_UTILS_EFFECTIVE_LINKER_TYPE}" PARENT_SCOPE)
  set(ASCIICHAT_LINKER_EXECUTABLE "${CMAKE_UTILS_EFFECTIVE_LINKER_EXECUTABLE}"
      PARENT_SCOPE)
  set(ASCIICHAT_LINKER_FLAG "${CMAKE_UTILS_EFFECTIVE_LINKER_FLAG}" PARENT_SCOPE)
  set(ASCIICHAT_LINKER_VERSION "${CMAKE_UTILS_EFFECTIVE_LINKER_VERSION}"
      PARENT_SCOPE)
  set(ASCIICHAT_IPO_DISPLAY "${CMAKE_UTILS_IPO_SUMMARY}" PARENT_SCOPE)
endfunction()

function(asciichat_configure_linker_order)
  if(CMAKE_SYSTEM_NAME STREQUAL "iOS" AND NOT DEFINED CMAKE_UTILS_LINKER_ORDER)
    set(CMAKE_UTILS_LINKER_ORDER "SYSTEM;LD"
        CACHE STRING "iOS linker preference (Apple ld)")
  endif()
  cmake_utils_init_default_orders()
endfunction()

function(asciichat_select_linker)
  asciichat_configure_linker_order()
  if(ASCIICHAT_MSVC_LINK_EXECUTABLE
     AND EXISTS "${ASCIICHAT_MSVC_LINK_EXECUTABLE}")
    set(CMAKE_UTILS_MSVC_LINK_EXECUTABLE "${ASCIICHAT_MSVC_LINK_EXECUTABLE}"
        CACHE FILEPATH "MSVC link.exe path" FORCE)
  endif()
  cmake_utils_select_linker()
  if(CMAKE_LINKER_TYPE)
    set(CMAKE_LINKER_TYPE "${CMAKE_LINKER_TYPE}" PARENT_SCOPE)
  endif()
  foreach(_kind EXE SHARED MODULE)
    if(DEFINED CMAKE_${_kind}_LINKER_FLAGS_INIT)
      set(CMAKE_${_kind}_LINKER_FLAGS_INIT "${CMAKE_${_kind}_LINKER_FLAGS_INIT}"
          PARENT_SCOPE)
    endif()
  endforeach()
  cmake_utils_resolve_effective_linker()
  _asciichat_sync_linker_vars()
  set(ASCIICHAT_LINKER_NAME "${ASCIICHAT_LINKER_NAME}" PARENT_SCOPE)
  set(ASCIICHAT_LINKER_TYPE "${ASCIICHAT_LINKER_TYPE}" PARENT_SCOPE)
  set(ASCIICHAT_LINKER_EXECUTABLE "${ASCIICHAT_LINKER_EXECUTABLE}" PARENT_SCOPE)
  set(ASCIICHAT_LINKER_FLAG "${ASCIICHAT_LINKER_FLAG}" PARENT_SCOPE)
  set(ASCIICHAT_LINKER_VERSION "${ASCIICHAT_LINKER_VERSION}" PARENT_SCOPE)
  set(ASCIICHAT_IPO_DISPLAY "${ASCIICHAT_IPO_DISPLAY}" PARENT_SCOPE)
endfunction()

function(asciichat_resolve_effective_linker)
  if(ASCIICHAT_MSVC_LINK_EXECUTABLE
     AND EXISTS "${ASCIICHAT_MSVC_LINK_EXECUTABLE}")
    set(CMAKE_UTILS_MSVC_LINK_EXECUTABLE "${ASCIICHAT_MSVC_LINK_EXECUTABLE}"
        CACHE FILEPATH "MSVC link.exe path" FORCE)
  endif()
  set(_args EXTRA_LINK_TARGETS project-options)
  if(ASCIICHAT_ENABLE_IPO OR CMAKE_INTERPROCEDURAL_OPTIMIZATION)
    list(APPEND _args IPO_ENABLED)
  endif()
  cmake_utils_resolve_effective_linker(${_args})
  _asciichat_sync_linker_vars()
  set(ASCIICHAT_LINKER_NAME "${ASCIICHAT_LINKER_NAME}" PARENT_SCOPE)
  set(ASCIICHAT_LINKER_TYPE "${ASCIICHAT_LINKER_TYPE}" PARENT_SCOPE)
  set(ASCIICHAT_LINKER_EXECUTABLE "${ASCIICHAT_LINKER_EXECUTABLE}" PARENT_SCOPE)
  set(ASCIICHAT_LINKER_FLAG "${ASCIICHAT_LINKER_FLAG}" PARENT_SCOPE)
  set(ASCIICHAT_LINKER_VERSION "${ASCIICHAT_LINKER_VERSION}" PARENT_SCOPE)
  set(ASCIICHAT_IPO_DISPLAY "${ASCIICHAT_IPO_DISPLAY}" PARENT_SCOPE)
endfunction()

function(asciichat_verify_macos_objc_linker)
  set(_args EXTRA_LINK_TARGETS project-options)
  if(ASCIICHAT_ENABLE_IPO OR CMAKE_INTERPROCEDURAL_OPTIMIZATION)
    list(APPEND _args IPO_ENABLED)
  endif()
  cmake_utils_verify_macos_objc_linker(${_args})
  if(CMAKE_LINKER_TYPE)
    set(CMAKE_LINKER_TYPE "${CMAKE_LINKER_TYPE}" PARENT_SCOPE)
  endif()
  asciichat_resolve_effective_linker()
  set(ASCIICHAT_LINKER_NAME "${ASCIICHAT_LINKER_NAME}" PARENT_SCOPE)
  set(ASCIICHAT_LINKER_TYPE "${ASCIICHAT_LINKER_TYPE}" PARENT_SCOPE)
  set(ASCIICHAT_LINKER_EXECUTABLE "${ASCIICHAT_LINKER_EXECUTABLE}" PARENT_SCOPE)
  set(ASCIICHAT_LINKER_FLAG "${ASCIICHAT_LINKER_FLAG}" PARENT_SCOPE)
  set(ASCIICHAT_LINKER_VERSION "${ASCIICHAT_LINKER_VERSION}" PARENT_SCOPE)
  set(ASCIICHAT_IPO_DISPLAY "${ASCIICHAT_IPO_DISPLAY}" PARENT_SCOPE)
endfunction()
