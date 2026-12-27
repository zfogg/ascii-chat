cmake_minimum_required(VERSION 3.30)
project(cached_libuv LANGUAGES C)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(BUILD_SHARED_LIBS OFF)
set(LIBUV_BUILD_SHARED OFF)
set(LIBUV_BUILD_TESTS OFF)
set(LIBUV_BUILD_BENCH OFF)
add_subdirectory("${LIBUV_SOURCE_DIR}" upstream EXCLUDE_FROM_ALL)
if(LIBUV_CLANG_ISOLATE)
  target_compile_options(uv_a PRIVATE -nostdlibinc)
endif()
foreach(_include IN ITEMS "${LIBUV_SYSROOT_INCLUDE_DIR}"
        "${LIBUV_KERNEL_HEADERS_DIR}")
  if(_include)
    target_include_directories(uv_a SYSTEM PRIVATE "${_include}")
  endif()
endforeach()
set_target_properties(
  uv_a
  PROPERTIES OUTPUT_NAME uv ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    uv_a
    PROPERTIES "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib")
endforeach()
