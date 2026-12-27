cmake_minimum_required(VERSION 3.30)
project(cached_libplatform LANGUAGES C)
if(APPLE)
  enable_language(OBJC)
endif()
get_filename_component(_repo "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(LIBPLATFORM_BUILD_SHARED "${ASCIICHAT_CACHED_LIBRARY_SHARED}"
    CACHE BOOL "" FORCE)
if(EMSCRIPTEN)
  set(LIBPLATFORM_WASM_APPLICATION_ADAPTERS ON CACHE BOOL "" FORCE)
endif()
if(NOT LIBPLATFORM_UTF8PROC_SOURCE_DIR)
  set(LIBPLATFORM_UTF8PROC_SOURCE_DIR "${_repo}/deps/ascii-chat-deps/utf8proc")
endif()
if(LIBPLATFORM_UTF8PROC_ARCHIVE)
  add_library(utf8proc STATIC IMPORTED)
  set_target_properties(
    utf8proc
    PROPERTIES
      IMPORTED_LOCATION "${LIBPLATFORM_UTF8PROC_ARCHIVE}"
      INTERFACE_INCLUDE_DIRECTORIES "${LIBPLATFORM_UTF8PROC_SOURCE_DIR}"
      INTERFACE_COMPILE_DEFINITIONS UTF8PROC_STATIC=1)
else()
  add_library(utf8proc INTERFACE)
  target_include_directories(
    utf8proc
    INTERFACE "${LIBPLATFORM_UTF8PROC_SOURCE_DIR}")
endif()
set(LIBPLATFORM_UTF8PROC_TARGET utf8proc CACHE STRING "" FORCE)
if(LIBPLATFORM_EXTRA_INCLUDES)
  add_library(libplatform-extra-includes INTERFACE)
  foreach(_include IN LISTS LIBPLATFORM_EXTRA_INCLUDES)
    if(_include)
      target_include_directories(
        libplatform-extra-includes
        SYSTEM
        INTERFACE "${_include}")
    endif()
  endforeach()
  set(LIBPLATFORM_PRIVATE_LINK_LIBRARIES libplatform-extra-includes)
endif()
add_subdirectory("${LIBPLATFORM_SOURCE_DIR}" upstream EXCLUDE_FROM_ALL)
if(ASCIICHAT_LIBPLATFORM_DEBUG_MEMORY)
  target_compile_definitions(libplatform-objects PRIVATE DEBUG_MEMORY)
endif()
if(NDEBUG)
  target_compile_definitions(libplatform-objects PRIVATE NDEBUG)
endif()
if(EMSCRIPTEN)
  # The application adapters retain the shared keyboard editor while replacing
  # platform-specific keyboard I/O. Cache that common source with libplatform.
  target_sources(
    libplatform-objects
    PRIVATE "${LIBPLATFORM_SOURCE_DIR}/lib/keyboard.c")
  target_compile_options(libplatform-objects PRIVATE -pthread)
endif()
set_target_properties(
  libplatform
  PROPERTIES
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib" LIBRARY_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/lib" RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)
foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    libplatform
    PROPERTIES
      "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
      "LIBRARY_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
      "RUNTIME_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/bin")
endforeach()
