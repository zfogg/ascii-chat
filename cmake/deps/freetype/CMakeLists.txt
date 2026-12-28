cmake_minimum_required(VERSION 3.30)
project(cached_freetype LANGUAGES C)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(BUILD_SHARED_LIBS "${FREETYPE_CACHE_SHARED}")
set(FT_DISABLE_PNG ON)
set(FT_DISABLE_ZLIB ON)
set(FT_DISABLE_BZIP2 ON)
set(FT_DISABLE_HARFBUZZ ON)
set(FT_DISABLE_BROTLI ON)
add_subdirectory("${FREETYPE_SOURCE_DIR}" upstream EXCLUDE_FROM_ALL)
get_target_property(_freetype_links freetype LINK_LIBRARIES)
if(NOT _freetype_links)
  set(_freetype_links "")
endif()
file(WRITE "${CMAKE_BINARY_DIR}/freetype-link-libraries.cmake"
     "set(ASCIICHAT_FREETYPE_LINK_LIBRARIES [==[${_freetype_links}]==])\n")
set_target_properties(
  freetype PROPERTIES OUTPUT_NAME freetype DEBUG_POSTFIX "" ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
                      LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib" RUNTIME_OUTPUT_DIRECTORY
                      "${CMAKE_BINARY_DIR}/bin")
foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    freetype PROPERTIES "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
                        "LIBRARY_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
                        "RUNTIME_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/bin")
endforeach()
