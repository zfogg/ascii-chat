cmake_minimum_required(VERSION 3.30)
project(cached_libplatform_musl LANGUAGES C)
set(USE_MUSL ON)
add_library(libplatform-musl-includes INTERFACE)
foreach(_include IN ITEMS "${LIBPLATFORM_MUSL_FONTCONFIG_INCLUDE}"
        "${LIBPLATFORM_MUSL_EXECINFO_INCLUDE}")
  if(_include)
    target_include_directories(
      libplatform-musl-includes
      SYSTEM
      INTERFACE "${_include}")
  endif()
endforeach()
set(LIBPLATFORM_PRIVATE_LINK_LIBRARIES libplatform-musl-includes)
include("${CMAKE_CURRENT_LIST_DIR}/../libplatform/CMakeLists.txt")
