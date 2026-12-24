cmake_minimum_required(VERSION 3.30)
project(cached_sqlite3mc LANGUAGES C)

if(ASCIICHAT_CACHED_LIBRARY_SHARED)
  set(_sqlite_library_type SHARED)
else()
  set(_sqlite_library_type STATIC)
endif()
add_library(asciichat-sqlite3mc ${_sqlite_library_type}
            "${SQLITE_PATCHED_SOURCE}" "${SQLITE_CODEC_SOURCE}")
target_include_directories(
  asciichat-sqlite3mc
  PRIVATE "${SQLITE_SOURCE_DIR}" ${SQLITE_SODIUM_INCLUDE_DIRS})
target_link_libraries(asciichat-sqlite3mc PRIVATE ${SQLITE_SODIUM_LIBRARIES})
if(UNIX)
  find_package(Threads REQUIRED)
  target_link_libraries(
    asciichat-sqlite3mc
    PRIVATE Threads::Threads m ${CMAKE_DL_LIBS})
endif()
target_compile_definitions(
  asciichat-sqlite3mc
  PRIVATE
    ASCIICHAT_SQLITE3MC_CODEC
    SQLITE_THREADSAFE=1
    SQLITE_DEFAULT_PAGE_SIZE=4096
    SQLITE_ENABLE_COLUMN_METADATA
    SQLITE_ENABLE_FTS5
    SQLITE_ENABLE_RTREE
    SQLITE_ENABLE_DBSTAT_VTAB
    SQLITE_ENABLE_MATH_FUNCTIONS
    SQLITE_TEMP_STORE=3)
set(_sodium_symbols
    crypto_onetimeauth_poly1305_donna_implementation
    crypto_onetimeauth_poly1305_sse2_implementation
    crypto_stream_chacha20_dolbeau_avx2_implementation
    crypto_stream_chacha20_dolbeau_avx512_implementation
    crypto_stream_chacha20_dolbeau_neon_implementation
    crypto_stream_chacha20_dolbeau_ssse3_implementation
    crypto_stream_chacha20_ietf_ext_xor_ic
    crypto_stream_chacha20_ietf_xor_ic
    crypto_stream_chacha20_pick_best_implementation
    crypto_stream_chacha20_ref_implementation
    crypto_stream_chacha20_xor_ic)
foreach(_symbol IN LISTS _sodium_symbols)
  set_property(
    SOURCE "${SQLITE_PATCHED_SOURCE}"
    APPEND
    PROPERTY COMPILE_DEFINITIONS "${_symbol}=asciichat_sqlite3mc_${_symbol}")
endforeach()
if(WIN32)
  target_compile_definitions(
    asciichat-sqlite3mc
    PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
if(SQLITE_CACHE_MUSL)
  target_compile_definitions(asciichat-sqlite3mc PRIVATE fcntl64=fcntl)
endif()
set_target_properties(
  asciichat-sqlite3mc
  PROPERTIES
    C_STANDARD
    11
    C_EXTENSIONS
    ON
    POSITION_INDEPENDENT_CODE
    ON
    WINDOWS_EXPORT_ALL_SYMBOLS
    ON
    C_VISIBILITY_PRESET
    default
    INTERPROCEDURAL_OPTIMIZATION
    OFF
    ARCHIVE_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/lib"
    RUNTIME_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/bin"
    LIBRARY_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/lib")
foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    asciichat-sqlite3mc
    PROPERTIES
      "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
      "RUNTIME_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/bin"
      "LIBRARY_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib")
endforeach()
