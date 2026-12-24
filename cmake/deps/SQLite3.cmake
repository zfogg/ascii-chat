# The native CLI includes discovery-service even in the iOS build graph.
# Native SQLite consumers and Gotel always share the same provider.

set(ASCIICHAT_SQLITE3MC_VERSION 2.7.1)
set(_sqlite3mc_release
    sqlite3mc-${ASCIICHAT_SQLITE3MC_VERSION}-sqlite-3.54.1-amalgamation)
set(_sqlite3mc_sha256
    d6bc59678e015c5ac6d3ec5d7b657c351230b36c8052b185e446c9d52ba01af0)
set(_sqlite3mc_cache
    "${DEPENDENCY_CACHE_SRC_DIR}/sqlite3mc/${_sqlite3mc_release}")
set(_sqlite3mc_archive "${_sqlite3mc_cache}/source.zip")
set(_sqlite3mc_source "${_sqlite3mc_cache}/source")
file(MAKE_DIRECTORY "${_sqlite3mc_cache}")
function(_asciichat_prepare_sqlite3mc)
  file(LOCK "${_sqlite3mc_cache}/populate.lock" GUARD FUNCTION TIMEOUT 120)
  if(NOT EXISTS "${_sqlite3mc_archive}")
    file(
      DOWNLOAD
      "https://github.com/utelle/SQLite3MultipleCiphers/releases/download/v${ASCIICHAT_SQLITE3MC_VERSION}/${_sqlite3mc_release}.zip"
      "${_sqlite3mc_archive}.tmp"
      EXPECTED_HASH
      "SHA256=${_sqlite3mc_sha256}"
      TLS_VERIFY
      ON)
    file(RENAME "${_sqlite3mc_archive}.tmp" "${_sqlite3mc_archive}")
  endif()
  file(SHA256 "${_sqlite3mc_archive}" _actual_hash)
  if(NOT _actual_hash STREQUAL _sqlite3mc_sha256)
    message(
      FATAL_ERROR "SQLite3MC archive checksum mismatch: ${_sqlite3mc_archive}")
  endif()
  if(NOT EXISTS "${_sqlite3mc_source}/.ready")
    file(ARCHIVE_EXTRACT INPUT "${_sqlite3mc_archive}" DESTINATION
         "${_sqlite3mc_source}")
    file(TOUCH "${_sqlite3mc_source}/.ready")
  endif()
endfunction()
_asciichat_prepare_sqlite3mc()

# SQLite3MC recognizes raw key strings even through sqlite3_key(). For this
# provider, the ChaCha20 API always treats its byte buffer as a passphrase.
# Keep the change anchored to the reviewed upstream code and fail on drift.
file(READ "${_sqlite3mc_source}/sqlite3mc_amalgamation.c" _sqlite3mc_code)
set(_sqlite3mc_raw_key
    [=[  int bypass = sqlite3mcExtractRawKey(userPassword, passwordLength,
                                      keyOnly, KEYLENGTH_CHACHA20, SALTLENGTH_CHACHA20,
                                      chacha20Cipher->m_key, chacha20Cipher->m_salt, &rc);]=]
)
string(FIND "${_sqlite3mc_code}" "${_sqlite3mc_raw_key}"
       _sqlite3mc_raw_key_offset)
if(_sqlite3mc_raw_key_offset LESS 0)
  message(FATAL_ERROR "SQLite3MC ChaCha20 passphrase patch no longer applies")
endif()
string(REPLACE "${_sqlite3mc_raw_key}" "  int bypass = 0;" _sqlite3mc_code
       "${_sqlite3mc_code}")
# clang targeting the MSVC ABI defines both _MSC_VER and __SIZEOF_INT128__.
# The 2.7.1 amalgamation must select the native 128-bit Poly1305 macros in
# that case, just as it does on other compiler targets with HAVE_TI_MODE.
set(_sqlite3mc_poly1305
    [=[#if !defined(_MSC_VER)
#define SODIUM_MUL(out, x, y) out = ((uint128_t) x * y)]=]
)
string(FIND "${_sqlite3mc_code}" "${_sqlite3mc_poly1305}"
       _sqlite3mc_poly1305_offset)
if(_sqlite3mc_poly1305_offset LESS 0)
  message(FATAL_ERROR "SQLite3MC Poly1305 portability patch no longer applies")
endif()
string(
  REPLACE "${_sqlite3mc_poly1305}"
  [=[#if !defined(_MSC_VER) || defined(HAVE_TI_MODE)
#define SODIUM_MUL(out, x, y) out = ((uint128_t) x * y)]=]
  _sqlite3mc_code "${_sqlite3mc_code}")
# Register the application codec inside SQLite's own once-only initialization.
# Keep the default cipher and unkeyed connection behavior unchanged for Gotel
# and other SQLite consumers.
set(_sqlite3mc_init_anchor
    [=[  if (rc != SQLITE_OK)
  {
    /* Initialization failed, clean up cipher tables */]=])
string(FIND "${_sqlite3mc_code}" "${_sqlite3mc_init_anchor}"
       _sqlite3mc_init_offset)
if(_sqlite3mc_init_offset LESS 0)
  message(FATAL_ERROR "SQLite3MC cipher registration patch no longer applies")
endif()
string(
  REPLACE "${_sqlite3mc_init_anchor}"
  [=[  extern const CipherDescriptor asciichat_xchacha20_cipher;
  static const CipherParams asciichat_xchacha20_params[] = {{"", 0, 0, 0, 0}};
  if (rc == SQLITE_OK)
    rc = sqlite3mcRegisterCipher(&asciichat_xchacha20_cipher, asciichat_xchacha20_params, 0);
  if (rc != SQLITE_OK)
  {
    /* Initialization failed, clean up cipher tables */]=]
  _sqlite3mc_code "${_sqlite3mc_code}")
set(_sqlite3mc_use_cached FALSE)
if(TARGET asciichat-libsodium)
  get_target_property(SQLITE_SODIUM_INCLUDE_DIRS asciichat-libsodium
                      INTERFACE_INCLUDE_DIRECTORIES)
  get_target_property(SQLITE_SODIUM_LIBRARIES asciichat-libsodium
                      INTERFACE_LINK_LIBRARIES)
  if(NOT SQLITE_SODIUM_LIBRARIES
     OR SQLITE_SODIUM_LIBRARIES MATCHES "-NOTFOUND$")
    if(WIN32)
      get_target_property(SQLITE_SODIUM_LIBRARIES asciichat-libsodium
                          IMPORTED_IMPLIB)
    endif()
    if(NOT SQLITE_SODIUM_LIBRARIES
       OR SQLITE_SODIUM_LIBRARIES MATCHES "-NOTFOUND$")
      get_target_property(SQLITE_SODIUM_LIBRARIES asciichat-libsodium
                          IMPORTED_LOCATION)
    endif()
  endif()
  # Package discovery may wrap the selected absolute library in an imported
  # interface target. Resolve that one level for the standalone child build.
  if(TARGET "${SQLITE_SODIUM_LIBRARIES}")
    if(WIN32)
      get_target_property(_sqlite_sodium_location "${SQLITE_SODIUM_LIBRARIES}"
                          IMPORTED_IMPLIB)
    endif()
    if(NOT _sqlite_sodium_location
       OR _sqlite_sodium_location MATCHES "-NOTFOUND$")
      get_target_property(_sqlite_sodium_location "${SQLITE_SODIUM_LIBRARIES}"
                          IMPORTED_LOCATION)
    endif()
    if(NOT _sqlite_sodium_location
       OR _sqlite_sodium_location MATCHES "-NOTFOUND$")
      get_target_property(_sqlite_sodium_location "${SQLITE_SODIUM_LIBRARIES}"
                          INTERFACE_LINK_LIBRARIES)
    endif()
    if(_sqlite_sodium_location
       AND NOT _sqlite_sodium_location MATCHES "-NOTFOUND$")
      set(SQLITE_SODIUM_LIBRARIES "${_sqlite_sodium_location}")
    endif()
  endif()
  if(
    SQLITE_SODIUM_INCLUDE_DIRS
    AND
    SQLITE_SODIUM_LIBRARIES
    AND
    IS_ABSOLUTE
    "${SQLITE_SODIUM_INCLUDE_DIRS}"
    AND
    IS_ABSOLUTE
    "${SQLITE_SODIUM_LIBRARIES}")
    set(_sqlite3mc_use_cached TRUE)
  endif()
endif()
string(SHA256 _sqlite3mc_patch_identity "${_sqlite3mc_code}")
string(SUBSTRING "${_sqlite3mc_patch_identity}" 0 20 _sqlite3mc_patch_identity)
set(_sqlite3mc_patched_dir
    "${_sqlite3mc_cache}/patched/${_sqlite3mc_patch_identity}")
file(MAKE_DIRECTORY "${_sqlite3mc_patched_dir}")
set(_sqlite3mc_c "${_sqlite3mc_patched_dir}/sqlite3mc_amalgamation.c")
file(CONFIGURE OUTPUT "${_sqlite3mc_c}" CONTENT "@_sqlite3mc_code@" @ONLY)
unset(_sqlite3mc_code)

if(_sqlite3mc_use_cached)
  message(STATUS "Using cached SQLite3MC build")
  include("${CMAKE_SOURCE_DIR}/cmake/utils/CachedChildLibrary.cmake")
  set(SQLITE_PATCHED_SOURCE "${_sqlite3mc_c}")
  set(SQLITE_CODEC_SOURCE "${CMAKE_SOURCE_DIR}/lib/discovery/database_crypto.c")
  file(SHA256 "${SQLITE_CODEC_SOURCE}" SQLITE_CODEC_HASH)
  set(ASCIICHAT_CACHED_LIBRARY_SHARED "${BUILD_SHARED_LIBS}")
  set(SQLITE_CACHE_MUSL "${USE_MUSL}")
  asciichat_cached_child_library(
    sqlite3mc
    "${CMAKE_SOURCE_DIR}/cmake/deps/sqlite3mc"
    "${_sqlite3mc_source}"
    SQLITE_SOURCE_DIR
    asciichat-sqlite3mc
    asciichat-sqlite3-cached
    asciichat-sqlite3mc
    _sqlite3mc_child_binary)
  unset(ASCIICHAT_CACHED_LIBRARY_SHARED)
  if(LIBSODIUM_BUILD_TARGET AND TARGET "${LIBSODIUM_BUILD_TARGET}")
    add_dependencies(asciichat-sqlite3mc-build "${LIBSODIUM_BUILD_TARGET}")
  endif()
  add_library(asciichat-sqlite3 INTERFACE)
  target_link_libraries(
    asciichat-sqlite3
    INTERFACE asciichat-sqlite3-cached asciichat-libsodium)
  if(UNIX)
    find_package(Threads REQUIRED)
    target_link_libraries(
      asciichat-sqlite3
      INTERFACE Threads::Threads m ${CMAKE_DL_LIBS})
  endif()
  target_include_directories(
    asciichat-sqlite3
    SYSTEM
    INTERFACE "${_sqlite3mc_source}")
  set(_asciichat_sqlite3_found TRUE)
  set(_asciichat_sqlite3_link asciichat-sqlite3)
  set(_asciichat_sqlite3_include "${_sqlite3mc_source}")
  return()
endif()

# Match Gotel's linkage. When Gotel is a DLL/dylib/so the SQLite provider
# must also be shared, otherwise each consumer embeds its own implementation.
set(_sqlite3mc_codec "${CMAKE_CURRENT_BINARY_DIR}/sqlite3mc_codec.c")
file(WRITE "${_sqlite3mc_codec}"
     "#include \"${CMAKE_SOURCE_DIR}/lib/discovery/database_crypto.c\"\n"
)
add_library(asciichat-sqlite3 "${_sqlite3mc_c}" "${_sqlite3mc_codec}")
target_compile_definitions(asciichat-sqlite3 PRIVATE ASCIICHAT_SQLITE3MC_CODEC)
target_link_libraries(asciichat-sqlite3 PRIVATE asciichat-libsodium)
set_target_properties(
  asciichat-sqlite3
  PROPERTIES
    C_STANDARD
    11
    C_EXTENSIONS
    ON
    POSITION_INDEPENDENT_CODE
    ON
    OUTPUT_NAME
    asciichat-sqlite3mc
    WINDOWS_EXPORT_ALL_SYMBOLS
    ON
    C_VISIBILITY_PRESET
    default
    INTERPROCEDURAL_OPTIMIZATION
    OFF)
target_include_directories(
  asciichat-sqlite3
  SYSTEM
  PUBLIC "${_sqlite3mc_source}")
target_compile_definitions(
  asciichat-sqlite3
  PRIVATE
    SQLITE_THREADSAFE=1
    SQLITE_DEFAULT_PAGE_SIZE=4096
    SQLITE_ENABLE_COLUMN_METADATA
    SQLITE_ENABLE_FTS5
    SQLITE_ENABLE_RTREE
    SQLITE_ENABLE_DBSTAT_VTAB
    SQLITE_ENABLE_MATH_FUNCTIONS
    SQLITE_TEMP_STORE=3)
# SQLite3MC embeds sodium primitives, and ascii-chat also links libsodium.
# Reserve a private namespace for SQLite3MC's embedded symbols so a static
# link cannot substitute libsodium's implementation or implementation tables.
set(_sqlite3mc_sodium_symbols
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
foreach(_sqlite3mc_symbol IN LISTS _sqlite3mc_sodium_symbols)
  set_property(
    SOURCE "${_sqlite3mc_c}"
    APPEND
    PROPERTY
      COMPILE_DEFINITIONS
      "${_sqlite3mc_symbol}=asciichat_sqlite3mc_${_sqlite3mc_symbol}")
endforeach()

if(WIN32)
  target_compile_definitions(asciichat-sqlite3 PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
if(USE_MUSL)
  target_compile_definitions(asciichat-sqlite3 PRIVATE fcntl64=fcntl)
endif()
if(UNIX)
  find_package(Threads REQUIRED)
  target_link_libraries(
    asciichat-sqlite3
    PRIVATE Threads::Threads m ${CMAKE_DL_LIBS})
endif()

set(_asciichat_sqlite3_found TRUE)
set(_asciichat_sqlite3_link asciichat-sqlite3)
set(_asciichat_sqlite3_include "${_sqlite3mc_source}")
