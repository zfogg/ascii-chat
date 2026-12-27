include_guard(GLOBAL)
# Build a standalone C dependency under a shared, locked child build graph.
function(
  asciichat_cached_child_library
  name
  project
  source
  source_variable
  build_target
  output_target
  library_name
  out_binary)
  file(SHA256 "${project}/CMakeLists.txt" _project_hash)
  if(EMSCRIPTEN)
    # Directory compile options do not cross the child configure boundary.
    # Match the browser modules' shared-memory ABI for feature checks and
    # compiled dependency objects, and include it in the child cache key.
    foreach(_language C CXX)
      if(NOT "${CMAKE_${_language}_FLAGS}" MATCHES "(^|[ \t])-pthread([ \t]|$)")
        string(APPEND CMAKE_${_language}_FLAGS " -pthread")
      endif()
    endforeach()
  endif()
  set(_asciichat_first_party_deps
      libflags gotel sequel libplatform libplatform-musl ascii-chat)
  if(WIN32 AND NOT MINGW AND NOT name IN_LIST _asciichat_first_party_deps)
    foreach(_language C CXX)
      if(NOT "${CMAKE_${_language}_FLAGS}" MATCHES
         "(^|[ \t])[-/]D_CRT_SECURE_NO_WARNINGS([= \t]|$)")
        string(APPEND CMAKE_${_language}_FLAGS " -D_CRT_SECURE_NO_WARNINGS")
      endif()
    endforeach()
  endif()
  # Windows Clang sanitizer builds use the release DLL CRT in ascii-chat.
  # Child projects must make the same choice when the parent did not set an
  # explicit CMake runtime policy value.
  if(
    name
    STREQUAL
    "rnp"
    AND
    WIN32
    AND
    CMAKE_C_COMPILER_ID
    MATCHES
    "Clang"
    AND
    ASCIICHAT_ENABLE_SANITIZERS
    AND
    NOT
    CMAKE_MSVC_RUNTIME_LIBRARY)
    set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
  endif()
  set(_variables
      CMAKE_C_COMPILER
      CMAKE_C_COMPILER_TARGET
      CMAKE_CXX_COMPILER
      CMAKE_CXX_COMPILER_TARGET
      CMAKE_TOOLCHAIN_FILE
      CMAKE_SYSROOT
      CMAKE_OSX_ARCHITECTURES
      CMAKE_OSX_SYSROOT
      CMAKE_OSX_DEPLOYMENT_TARGET
      CMAKE_AR
      CMAKE_RANLIB
      CMAKE_BUILD_TYPE
      CMAKE_C_STANDARD
      CMAKE_C_FLAGS
      CMAKE_C_FLAGS_DEBUG
      CMAKE_C_FLAGS_RELEASE
      CMAKE_C_FLAGS_RELWITHDEBINFO
      CMAKE_C_FLAGS_MINSIZEREL
      CMAKE_CXX_SCAN_FOR_MODULES
      CMAKE_CXX_MODULE_STD
      CMAKE_MSVC_RUNTIME_LIBRARY
      CMAKE_MAKE_PROGRAM
      DEPENDENCY_CACHE_ROOT
      VCPKG_TARGET_TRIPLET
      VCPKG_HOST_TRIPLET)
  # The Windows toolchain otherwise treats every Debug child as an ASan
  # build and switches it to a different, release-only vcpkg installation.
  if(WIN32)
    list(APPEND _variables ASCIICHAT_ENABLE_SANITIZERS)
  endif()
  include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../toolchains/MuslFlags.cmake")
  asciichat_musl_cmake_args(_asciichat_linker_and_musl_vars)
  # Only forward WILD linker settings when the child's compiler pair actually
  # supports them (Clang, or GCC >= 16). Wrapper compilers such as scan-build's
  # c++-analyzer (which may delegate to older g++) must not receive Clang-only
  # --ld-path=wild flags.
  if(CMAKE_LINKER_TYPE STREQUAL "WILD")
    set(_child_wild_ok TRUE)
    if(
      NOT
      CMAKE_C_COMPILER_ID
      MATCHES
      "Clang"
      AND
      NOT
      (CMAKE_C_COMPILER_ID STREQUAL "GNU"
                AND CMAKE_C_COMPILER_VERSION VERSION_GREATER_EQUAL "16"))
      set(_child_wild_ok FALSE)
    endif()
    if(
      CMAKE_CXX_COMPILER_LOADED
      AND
      NOT
      CMAKE_CXX_COMPILER_ID
      MATCHES
      "Clang"
      AND
      NOT
      (CMAKE_CXX_COMPILER_ID STREQUAL "GNU"
                AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL "16"))
      set(_child_wild_ok FALSE)
    endif()
    if(NOT _child_wild_ok)
      list(
        REMOVE_ITEM
        _asciichat_linker_and_musl_vars
        CMAKE_LINKER_TYPE
        CMAKE_C_USING_LINKER_WILD
        CMAKE_CXX_USING_LINKER_WILD
        CMAKE_C_USING_LINKER_MODE
        CMAKE_CXX_USING_LINKER_MODE)
    endif()
  endif()
  list(APPEND _variables ${_asciichat_linker_and_musl_vars})
  if(
    name
    STREQUAL
    "whisper.cpp"
    OR
    name
    STREQUAL
    "libfacedetection"
    OR
    name
    STREQUAL
    "ctoon"
    OR
    name
    STREQUAL
    "zstd"
    OR
    name
    STREQUAL
    "libdatachannel"
    OR
    name
    STREQUAL
    "x265"
    OR
    name
    STREQUAL
    "abseil"
    OR
    name
    STREQUAL
    "catch2"
    OR
    name
    STREQUAL
    "rnp")
    list(
      APPEND
      _variables
      CMAKE_CXX_COMPILER
      CMAKE_CXX_COMPILER_TARGET
      CMAKE_CXX_STANDARD
      CMAKE_CXX_FLAGS
      CMAKE_CXX_FLAGS_DEBUG
      CMAKE_CXX_FLAGS_RELEASE
      CMAKE_CXX_FLAGS_RELWITHDEBINFO
      CMAKE_CXX_FLAGS_MINSIZEREL)
  endif()
  if(name STREQUAL "gotel")
    # The child consumes the parent's installed packages; it has no manifest
    # of its own and must not run a second vcpkg manifest installation.
    set(VCPKG_MANIFEST_MODE OFF)
    list(
      APPEND
      _variables
      CMAKE_CXX_COMPILER
      CMAKE_CXX_COMPILER_TARGET
      CMAKE_CXX_STANDARD
      CMAKE_CXX_FLAGS
      CMAKE_CXX_FLAGS_DEBUG
      CMAKE_CXX_FLAGS_RELEASE
      CMAKE_CXX_FLAGS_RELWITHDEBINFO
      CMAKE_CXX_FLAGS_MINSIZEREL
      USE_MUSL
      ASCIICHAT_CACHED_LIBRARY_SHARED
      DEPENDENCY_CACHE_SRC_DIR
      DEPENDENCY_CACHE_BUILD_DIR
      DEPENDENCY_CACHE_PLATFORM
      VCPKG_INSTALLED_DIR
      VCPKG_BUILD_TYPE
      VCPKG_MANIFEST_MODE
      CMAKE_PREFIX_PATH
      GOTEL_SOURCE_IDENTITY
      GOTEL_INTEGRATION_HASH
      GOTEL_CACHE_TEST_SUPPORT
      GOTEL_NGHTTP2_INCLUDES
      GOTEL_NGHTTP2_LIBRARY
      GOTEL_PCRE2_INCLUDES
      GOTEL_PCRE2_LIBRARY
      GOTEL_SQLITE_INCLUDES
      GOTEL_SQLITE_RUNTIME
      GOTEL_SQLITE_LIBRARY
      GOTEL_UTF8PROC_INCLUDES
      GOTEL_UTF8PROC_LIBRARY
      USE_CACHE_LAUNCHER
      OPENSSL_ROOT_DIR
      OPENSSL_INCLUDE_DIR
      OPENSSL_SSL_LIBRARY
      OPENSSL_CRYPTO_LIBRARY)
  endif()
  if(name STREQUAL "libfacedetection")
    list(APPEND _variables ASCIICHAT_SANITIZER_COMPILE_FLAGS)
  endif()
  if(name STREQUAL "whisper.cpp")
    list(APPEND _variables WHISPER_DISPATCH_ID GGML_BLAS GGML_BLAS_VENDOR
         GGML_ACCELERATE)
    if(WHISPER_DISPATCH_ID)
      list(APPEND _variables CMAKE_POSITION_INDEPENDENT_CODE)
    endif()
  endif()
  if(name STREQUAL "libvterm")
    list(APPEND _variables LIBVTERM_GENERATOR_ID)
  endif()
  if(name STREQUAL "zlib")
    list(APPEND _variables Z_PREFIX ZLIB_CACHE_SHARED
         ASCIICHAT_CACHED_LIBRARY_SHARED)
  endif()
  if(name STREQUAL "opus")
    list(APPEND _variables OPUS_CACHE_SHARED ASCIICHAT_CACHED_LIBRARY_SHARED)
  endif()
  if(name STREQUAL "miniupnpc")
    list(APPEND _variables MINIUPNPC_CACHE_SHARED
         ASCIICHAT_CACHED_LIBRARY_SHARED)
  endif()
  if(name STREQUAL "pcre2")
    list(APPEND _variables PCRE2_CACHE_SHARED ASCIICHAT_CACHED_LIBRARY_SHARED)
  endif()
  if(name STREQUAL "expat")
    list(
      APPEND
      _variables
      EXPAT_CACHE_SHARED
      ASCIICHAT_CACHED_LIBRARY_SHARED
      EXPAT_DTD
      EXPAT_NS
      EXPAT_CHAR_TYPE
      EXPAT_CONTEXT_BYTES
      EXPAT_ATTR_INFO
      EXPAT_LARGE_SIZE)
  endif()
  if(name STREQUAL "expat" OR name STREQUAL "freetype")
    # Their staged pkg-config and CMake packages embed the configure prefix.
    list(APPEND _variables CMAKE_INSTALL_PREFIX)
  endif()
  if(name STREQUAL "freetype")
    list(
      APPEND _variables FREETYPE_CACHE_SHARED ASCIICHAT_CACHED_LIBRARY_SHARED)
  endif()
  if(name STREQUAL "libuv")
    list(APPEND _variables LIBUV_MUSL_INCLUDE_DIR LIBUV_KERNEL_HEADERS_DIR
         LIBUV_CLANG_ISOLATE)
  endif()
  if(name STREQUAL "fontconfig")
    list(
      APPEND
      _variables
      FONTCACHE_PREFIX
      FONTCACHE_EXPAT_PREFIX
      FONTCACHE_FREETYPE_PREFIX
      FONTCACHE_CC
      FONTCACHE_CFLAGS
      FONTCACHE_LDFLAGS
      FONTCACHE_GPERF
      FONTCACHE_HOST
      FONTCACHE_BUILD
      FONTCACHE_CC_FOR_BUILD
      FONTCACHE_MUSL
      FONTCACHE_INTEGRATION_ID)
  endif()
  if(name STREQUAL "alsa-lib")
    list(
      APPEND
      _variables
      ALSACACHE_PREFIX
      ALSACACHE_CC
      ALSACACHE_CFLAGS
      ALSACACHE_LDFLAGS
      ALSACACHE_HOST
      ALSACACHE_INTEGRATION_ID)
  endif()
  if(name STREQUAL "portaudio")
    list(APPEND _variables PA_CACHE_ALSA_INCLUDE PA_CACHE_ALSA_LIBRARY
         PA_CACHE_SHARED ASCIICHAT_CACHED_LIBRARY_SHARED)
  endif()
  if(name STREQUAL "libdatachannel")
    list(
      APPEND
      _variables
      LIBDATACHANNEL_INTEGRATION_ID
      LIBDATACHANNEL_PATCH_ID
      LIBDATACHANNEL_CACHE_CROSS
      LIBDATACHANNEL_CACHE_SHARED
      ASCIICHAT_CACHED_LIBRARY_SHARED
      LIBDATACHANNEL_CACHE_ZLIB_LIBRARY
      LIBDATACHANNEL_CACHE_ZLIB_INCLUDE
      OPENSSL_ROOT_DIR
      OPENSSL_INCLUDE_DIR
      OPENSSL_SSL_LIBRARY
      OPENSSL_CRYPTO_LIBRARY
      OPENSSL_USE_STATIC_LIBS
      CMAKE_PREFIX_PATH
      CMAKE_TRY_COMPILE_TARGET_TYPE)
  endif()
  if(name STREQUAL "mimalloc")
    list(APPEND _variables MIMALLOC_CACHE_MUSL MIMALLOC_CACHE_TRACK_ASAN
         ASCIICHAT_CACHED_LIBRARY_SHARED)
  endif()
  if(name STREQUAL "abseil")
    list(APPEND _variables ABSEIL_INTEGRATION_ID ABSEIL_CACHE_SHARED)
  endif()
  if(name STREQUAL "catch2")
    list(APPEND _variables CATCH2_INTEGRATION_ID CATCH2_CACHE_SHARED)
  endif()
  if(name STREQUAL "x265")
    list(APPEND _variables CMAKE_INSTALL_PREFIX X265_PATCH_ID)
  endif()
  if(name STREQUAL "libwebsockets")
    list(
      APPEND
      _variables
      LWS_CACHE_PATCH_ID
      LWS_CACHE_SHARED
      LWS_CACHE_CROSS
      ASCIICHAT_CACHED_LIBRARY_SHARED
      LWS_CACHE_ZLIB_LIBRARY
      LWS_CACHE_ZLIB_INCLUDE
      OPENSSL_ROOT_DIR
      OPENSSL_INCLUDE_DIR
      OPENSSL_SSL_LIBRARY
      OPENSSL_CRYPTO_LIBRARY
      OPENSSL_USE_STATIC_LIBS
      CMAKE_PREFIX_PATH
      CMAKE_C_STANDARD_LIBRARIES
      CMAKE_TRY_COMPILE_PLATFORM_VARIABLES)
  endif()
  if(
    name
    STREQUAL
    "ctoon"
    OR
    name
    STREQUAL
    "yyjson"
    OR
    name
    STREQUAL
    "libplatform"
    OR
    name
    STREQUAL
    "libvterm"
    OR
    name
    STREQUAL
    "rnp")
    list(APPEND _variables ASCIICHAT_CACHED_LIBRARY_SHARED)
  endif()
  if(name STREQUAL "libflags")
    list(
      APPEND
      _variables
      ASCIICHAT_CACHED_LIBRARY_SHARED
      LIBFLAGS_PLATFORM_LIBRARY
      LIBFLAGS_TOMLC17_LIBRARY
      LIBFLAGS_CYAML_LIBRARY
      LIBFLAGS_UTF8PROC_LIBRARY
      LIBFLAGS_PCRE2_LIBRARY
      LIBFLAGS_YYJSON_LIBRARY
      CMAKE_SHARED_LINKER_FLAGS
      CMAKE_EXE_LINKER_FLAGS
      USE_CACHE_LAUNCHER)
  endif()
  if(name STREQUAL "sqlite3mc")
    list(
      APPEND
      _variables
      ASCIICHAT_CACHED_LIBRARY_SHARED
      SQLITE_PATCHED_SOURCE
      SQLITE_CODEC_SOURCE
      SQLITE_CODEC_HASH
      SQLITE_SODIUM_INCLUDE_DIRS
      SQLITE_SODIUM_LIBRARIES
      SQLITE_CACHE_MUSL)
  endif()
  if(name STREQUAL "zstd")
    list(APPEND _variables ZSTD_CACHE_MUSL ZSTD_CACHE_SHARED
         ASCIICHAT_CACHED_LIBRARY_SHARED)
  endif()
  if(name STREQUAL "yyjson")
    list(APPEND _variables ASCIICHAT_YYJSON_DISABLE_UTILS)
  endif()
  if(name STREQUAL "libplatform")
    list(
      APPEND
      _variables
      LIBPLATFORM_UTF8PROC_ARCHIVE
      LIBPLATFORM_UTF8PROC_SOURCE_DIR
      ASCIICHAT_LIBPLATFORM_DEBUG_MEMORY
      NDEBUG
      LIBPLATFORM_CACHE_MUSL
      LIBPLATFORM_MUSL_FONTCONFIG_INCLUDE
      LIBPLATFORM_MUSL_EXECINFO_INCLUDE
      LIBPLATFORM_INTEGRATION_ID
      PLATFORM_IOS
      CMAKE_OBJC_COMPILER
      CMAKE_OBJC_FLAGS
      CMAKE_OBJC_FLAGS_DEBUG
      CMAKE_OBJC_FLAGS_RELEASE
      CMAKE_OBJC_FLAGS_RELWITHDEBINFO
      CMAKE_OBJC_FLAGS_MINSIZEREL
      KERNEL_HEADERS_DIR)
  endif()
  if(name STREQUAL "rnp")
    list(
      APPEND
      _variables
      DEPENDENCY_CACHE_SRC_DIR
      DEPENDENCY_CACHE_PLATFORM
      VCPKG_INSTALLED_DIR
      VCPKG_MANIFEST_DIR
      VCPKG_BUILD_TYPE
      ASCIICHAT_OPENSSL_SOURCE_VERSION
      BUILD_SHARED_LIBS
      BUILD_STATIC_LIBS
      CMAKE_PREFIX_PATH
      CMAKE_SHARED_LINKER_FLAGS
      CMAKE_EXE_LINKER_FLAGS
      FETCHCONTENT_SOURCE_DIR_RNP
      FETCHCONTENT_SOURCE_DIR_JSON-C
      FETCHCONTENT_SOURCE_DIR_DIRENT)
    if(UNIX OR NOT ASCIICHAT_CACHED_LIBRARY_SHARED)
      list(
        APPEND
        _variables
        OPENSSL_ROOT_DIR
        OPENSSL_INCLUDE_DIR
        OPENSSL_SSL_LIBRARY
        OPENSSL_CRYPTO_LIBRARY
        OPENSSL_USE_STATIC_LIBS
        ZLIB_LIBRARY
        ZLIB_INCLUDE_DIR
        BZIP2_LIBRARY
        BZIP2_LIBRARIES
        BZIP2_LIBRARY_RELEASE
        BZIP2_LIBRARY_DEBUG
        BZIP2_INCLUDE_DIR
        PLATFORM_IOS
        USE_MUSL
        CMAKE_BUILD_WITH_INSTALL_RPATH
        CMAKE_INSTALL_RPATH)
    endif()
  endif()
  if(name STREQUAL "libssh")
    list(
      APPEND
      _variables
      OPENSSL_ROOT_DIR
      OPENSSL_INCLUDE_DIR
      OPENSSL_SSL_LIBRARY
      OPENSSL_CRYPTO_LIBRARY
      OPENSSL_USE_STATIC_LIBS
      PLATFORM_IOS
      USE_MUSL)
  endif()
  if(name STREQUAL "libflags")
    list(
      APPEND
      _variables
      LIBFLAGS_SOURCE_DIR
      LIBFLAGS_LIBPLATFORM_SOURCE_DIR
      LIBFLAGS_PLATFORM_STATIC
      LIBFLAGS_TOMLC17_SOURCE_DIR
      LIBFLAGS_CYAML_SOURCE_DIR
      LIBFLAGS_PCRE2_INCLUDE_DIRS
      LIBFLAGS_YYJSON_INCLUDE_DIRS
      LIBPLATFORM_UTF8PROC_SOURCE_DIR
      NDEBUG)
  endif()
  if(name STREQUAL "libsodium-bcrypt-pbkdf")
    list(APPEND _variables BCRYPT_COMPAT_INCLUDE_DIR BCRYPT_SODIUM_INCLUDE_DIRS
         BCRYPT_SANITIZER_COMPILE_FLAGS)
  endif()
  if(name STREQUAL "tomlc17")
    list(APPEND _variables TOMLC17_SANITIZER_COMPILE_FLAGS)
  endif()
  if(name STREQUAL "libassuan")
    list(APPEND _variables LIBGPG_ERROR_INCLUDE_DIR)
  endif()
  list(REMOVE_DUPLICATES _variables)
  set(_cache_text "")
  foreach(_variable IN LISTS _variables)
    if(DEFINED ${_variable} AND NOT "${${_variable}}" STREQUAL "")
      set(_value "${${_variable}}")
      # Preserve executable names such as llvm-ranlib and clang++ when they
      # are symlinks to a binary whose behavior depends on its invocation name.
      if(_variable MATCHES "^(CMAKE_TOOLCHAIN_FILE|CMAKE_MAKE_PROGRAM)$"
         AND IS_ABSOLUTE "${_value}" AND EXISTS "${_value}")
        file(REAL_PATH "${_value}" _value)
      endif()
      string(APPEND _cache_text
             "set(${_variable} [==[${_value}]==] CACHE STRING \"\" FORCE)\n")
    endif()
  endforeach()
  if(CMAKE_CROSSCOMPILING AND NOT CMAKE_TOOLCHAIN_FILE)
    string(
      APPEND _cache_text
      "set(CMAKE_SYSTEM_NAME [==[${CMAKE_SYSTEM_NAME}]==] CACHE STRING \"\" FORCE)\n"
      "set(CMAKE_SYSTEM_PROCESSOR [==[${CMAKE_SYSTEM_PROCESSOR}]==] CACHE STRING \"\" FORCE)\n"
    )
  endif()
  string(APPEND _cache_text
         "set(${source_variable} [==[${source}]==] CACHE PATH \"\" FORCE)\n")
  # Downloaded checkouts keep the same directory when their revision or patch
  # changes. Their extracted timestamps can be older than existing objects,
  # so the source marker must also select the child build graph.
  string(TOLOWER "${name}" _source_name)
  string(REPLACE "_" "-" _source_name "${_source_name}")
  set(_expected_source "${DEPENDENCY_CACHE_SRC_DIR}/${_source_name}")
  set(_actual_source "${source}")
  cmake_path(NORMAL_PATH _expected_source)
  cmake_path(NORMAL_PATH _actual_source)
  string(TOUPPER "${name}" _source_upper_name)
  set(_source_override "FETCHCONTENT_SOURCE_DIR_${_source_upper_name}")
  set(_source_marker
      "${DEPENDENCY_CACHE_SRC_DIR}/.metadata/${_source_name}.sha256")
  set(_source_identity "")
  if(
    _actual_source
    STREQUAL
    _expected_source
    AND
    EXISTS
    "${_source_marker}"
    AND
    NOT
    (DEFINED ${_source_override} AND NOT "${${_source_override}}" STREQUAL ""))
    file(READ "${_source_marker}" _source_identity)
    string(STRIP "${_source_identity}" _source_identity)
  endif()
  set(_identity_input
      "${_project_hash}|${_cache_text}|${CMAKE_GENERATOR}|${CMAKE_GENERATOR_PLATFORM}|${CMAKE_GENERATOR_TOOLSET}|${CMAKE_C_COMPILER_VERSION}"
  )
  if(_source_identity)
    string(APPEND _identity_input "|source:${_source_identity}")
  endif()
  string(SHA256 _identity "${_identity_input}")
  string(SUBSTRING "${_identity}" 0 16 _identity)
  set(_cache "${DEPENDENCY_CACHE_BUILD_DIR}/${name}/${_identity}")
  set(_binary "${_cache}/build")
  if((name STREQUAL "abseil" OR name STREQUAL "catch2") AND WIN32)
    # MSVC cannot always write very long nested object paths, even on hosts
    # with long-path support enabled. These projects have long source names.
    set(_binary "${_cache}/b")
  endif()
  set(_runtime "")
  set(_archive
      "${_binary}/lib/${CMAKE_STATIC_LIBRARY_PREFIX}${library_name}${CMAKE_STATIC_LIBRARY_SUFFIX}"
  )
  if(name STREQUAL "fontconfig")
    set(_archive "${FONTCACHE_PREFIX}/lib/libfontconfig.a")
  elseif(name STREQUAL "alsa-lib")
    set(_archive "${ALSACACHE_PREFIX}/lib/libasound.a")
  elseif(name STREQUAL "abseil")
    set(_archive "${_binary}/abseil-ready.stamp")
  elseif(name STREQUAL "catch2")
    set(_archive "${_binary}/catch2-ready.stamp")
  endif()
  if(
    (name STREQUAL "ctoon" OR name STREQUAL "yyjson" OR name STREQUAL "libplatform" OR name STREQUAL "libvterm" OR name STREQUAL "rnp" OR name STREQUAL "libflags" OR name STREQUAL "sqlite3mc" OR name STREQUAL "gotel" OR name STREQUAL "mimalloc" OR name STREQUAL "freetype" OR name STREQUAL "zlib" OR name STREQUAL "expat" OR name STREQUAL "opus" OR name STREQUAL "zstd" OR name STREQUAL "miniupnpc" OR name STREQUAL "pcre2" OR name STREQUAL "portaudio" OR name STREQUAL "libwebsockets" OR name STREQUAL "libdatachannel")
    AND ASCIICHAT_CACHED_LIBRARY_SHARED)
    if(WIN32)
      set(_runtime
          "${_binary}/bin/${CMAKE_SHARED_LIBRARY_PREFIX}${library_name}${CMAKE_SHARED_LIBRARY_SUFFIX}"
      )
      set(_archive
          "${_binary}/lib/${CMAKE_IMPORT_LIBRARY_PREFIX}${library_name}${CMAKE_IMPORT_LIBRARY_SUFFIX}"
      )
    else()
      set(_runtime
          "${_binary}/lib/${CMAKE_SHARED_LIBRARY_PREFIX}${library_name}${CMAKE_SHARED_LIBRARY_SUFFIX}"
      )
      set(_archive "${_runtime}")
    endif()
  endif()
  set(_byproducts "${_archive}")
  if(_runtime AND NOT _runtime STREQUAL _archive)
    list(APPEND _byproducts "${_runtime}")
  endif()
  foreach(_extra_library IN LISTS ARGN)
    if(name STREQUAL "rnp" AND ASCIICHAT_CACHED_LIBRARY_SHARED)
      if(UNIX)
        list(
          APPEND _byproducts
          "${_binary}/lib/${CMAKE_SHARED_LIBRARY_PREFIX}${_extra_library}${CMAKE_SHARED_LIBRARY_SUFFIX}"
        )
      endif()
    else()
      list(
        APPEND _byproducts
        "${_binary}/lib/${CMAKE_STATIC_LIBRARY_PREFIX}${_extra_library}${CMAKE_STATIC_LIBRARY_SUFFIX}"
      )
    endif()
  endforeach()
  if(name STREQUAL "rnp" AND BUILD_SHARED_LIBS AND BUILD_STATIC_LIBS)
    foreach(_rnp_static_library IN ITEMS rnp json-c sexpp)
      if(WIN32)
        set(_rnp_static_library "${_rnp_static_library}-static")
      endif()
      list(
        APPEND _byproducts
        "${_binary}/lib/${CMAKE_STATIC_LIBRARY_PREFIX}${_rnp_static_library}${CMAKE_STATIC_LIBRARY_SUFFIX}"
      )
    endforeach()
  endif()
  if(name STREQUAL "rnp")
    list(APPEND _byproducts "${_binary}/interface/rnp/rnp.h"
         "${_binary}/interface/rnp/rnp_export.h")
    file(MAKE_DIRECTORY "${_binary}/interface")
  endif()
  if(name STREQUAL "rnp" AND WIN32 AND ASCIICHAT_CACHED_LIBRARY_SHARED)
    foreach(_rnp_extra json-c sexpp)
      list(
        APPEND _byproducts
        "${_binary}/bin/${_rnp_extra}${CMAKE_SHARED_LIBRARY_SUFFIX}"
        "${_binary}/lib/${CMAKE_IMPORT_LIBRARY_PREFIX}${_rnp_extra}${CMAKE_IMPORT_LIBRARY_SUFFIX}"
      )
    endforeach()
  endif()
  if(name STREQUAL "gotel" AND GOTEL_CACHE_TEST_SUPPORT)
    list(
      APPEND _byproducts
      "${_binary}/lib/${CMAKE_STATIC_LIBRARY_PREFIX}gotel-testing${CMAKE_STATIC_LIBRARY_SUFFIX}"
    )
  endif()
  if(name STREQUAL "gotel" AND WIN32 AND ASCIICHAT_CACHED_LIBRARY_SHARED)
    foreach(_gotel_extra otlp_c sequel gotel_cxx)
      list(
        APPEND _byproducts
        "${_binary}/bin/${_gotel_extra}${CMAKE_SHARED_LIBRARY_SUFFIX}"
        "${_binary}/lib/${CMAKE_IMPORT_LIBRARY_PREFIX}${_gotel_extra}${CMAKE_IMPORT_LIBRARY_SUFFIX}"
      )
    endforeach()
  endif()
  if(name STREQUAL "gotel" AND UNIX AND ASCIICHAT_CACHED_LIBRARY_SHARED)
    foreach(_gotel_extra otlp_c sequel gotel_cxx nghttp2)
      list(
        APPEND _byproducts
        "${_binary}/lib/${CMAKE_SHARED_LIBRARY_PREFIX}${_gotel_extra}${CMAKE_SHARED_LIBRARY_SUFFIX}"
      )
    endforeach()
  endif()
  if(name STREQUAL "gotel" AND UNIX AND NOT ASCIICHAT_CACHED_LIBRARY_SHARED)
    foreach(_gotel_extra otlp_c sequel gotel_cxx nghttp2)
      list(
        APPEND _byproducts
        "${_binary}/lib/${CMAKE_STATIC_LIBRARY_PREFIX}${_gotel_extra}${CMAKE_STATIC_LIBRARY_SUFFIX}"
      )
    endforeach()
  endif()
  if(name STREQUAL "gotel" AND WIN32 AND NOT ASCIICHAT_CACHED_LIBRARY_SHARED)
    foreach(_gotel_extra otlp_c sequel gotel_cxx)
      list(
        APPEND _byproducts
        "${_binary}/lib/${CMAKE_STATIC_LIBRARY_PREFIX}${_gotel_extra}${CMAKE_STATIC_LIBRARY_SUFFIX}"
      )
    endforeach()
  endif()
  set(_init "${_cache}/initial.cmake")
  file(MAKE_DIRECTORY "${_cache}")
  # Multiple parent configurations can select the same child simultaneously.
  # Do not let one read a partially written initial cache from another.
  file(LOCK "${_cache}/.initial.lock" GUARD FUNCTION TIMEOUT 1200)
  if(EXISTS "${_init}")
    file(READ "${_init}" _old_cache_text)
  endif()
  if(NOT _cache_text STREQUAL _old_cache_text)
    file(WRITE "${_init}" "${_cache_text}")
  endif()
  if(ASCIICHAT_CACHED_CHILD_CONFIGURE_EARLY)
    execute_process(
      COMMAND
        "${CMAKE_COMMAND}"
        "-DCACHED_DEPENDENCY_SOURCE=${project}"
        "-DCACHED_DEPENDENCY_BUILD=${_binary}"
        "-DCACHED_DEPENDENCY_GENERATOR=${CMAKE_GENERATOR}"
        "-DCACHED_DEPENDENCY_GENERATOR_PLATFORM=${CMAKE_GENERATOR_PLATFORM}"
        "-DCACHED_DEPENDENCY_GENERATOR_TOOLSET=${CMAKE_GENERATOR_TOOLSET}"
        "-DCACHED_DEPENDENCY_INIT=${_init}"
        "-DCACHED_DEPENDENCY_TARGET=${build_target}"
        -DCACHED_DEPENDENCY_CONFIGURE_ONLY=ON
        -P
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/BuildCachedDependency.cmake"
      RESULT_VARIABLE _configure_result)
    if(NOT _configure_result STREQUAL "0")
      message(
        FATAL_ERROR "Cached ${name} configure failed: ${_configure_result}")
    endif()
  endif()
  if(name STREQUAL "abseil")
    include("${_binary}/abseil-archives.cmake")
    list(APPEND _byproducts ${ASCIICHAT_ABSEIL_ARCHIVES})
  elseif(name STREQUAL "catch2")
    include("${_binary}/catch2-artifacts.cmake")
    list(APPEND _byproducts ${ASCIICHAT_CATCH2_ARTIFACTS})
  endif()
  list(REMOVE_DUPLICATES _byproducts)
  add_custom_target(
    ${name}-build
    COMMAND
      "${CMAKE_COMMAND}"
      "-DCACHED_DEPENDENCY_SOURCE=${project}"
      "-DCACHED_DEPENDENCY_BUILD=${_binary}"
      "-DCACHED_DEPENDENCY_GENERATOR=${CMAKE_GENERATOR}"
      "-DCACHED_DEPENDENCY_GENERATOR_PLATFORM=${CMAKE_GENERATOR_PLATFORM}"
      "-DCACHED_DEPENDENCY_GENERATOR_TOOLSET=${CMAKE_GENERATOR_TOOLSET}"
      "-DCACHED_DEPENDENCY_INIT=${_init}"
      "-DCACHED_DEPENDENCY_TARGET=${build_target}"
      "-DCACHED_DEPENDENCY_CONFIG=${CMAKE_BUILD_TYPE}"
      -P
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/BuildCachedDependency.cmake"
    BYPRODUCTS ${_byproducts}
    COMMENT "Checking cached ${name} build"
    VERBATIM)
  if(name STREQUAL "abseil" OR name STREQUAL "catch2")
    # These children export their actual imported targets separately.
    add_library(${output_target} INTERFACE IMPORTED GLOBAL)
  elseif(_runtime)
    add_library(${output_target} SHARED IMPORTED GLOBAL)
    set_target_properties(
      ${output_target}
      PROPERTIES IMPORTED_LOCATION "${_runtime}")
    if(WIN32)
      set_target_properties(
        ${output_target}
        PROPERTIES IMPORTED_IMPLIB "${_archive}")
    elseif(APPLE)
      # Imported dylibs use @rpath install names. Tell CMake so consumers get
      # a build-tree runtime search path for the cached library directory.
      get_filename_component(_runtime_name "${_runtime}" NAME)
      set_target_properties(
        ${output_target}
        PROPERTIES IMPORTED_SONAME "@rpath/${_runtime_name}")
    endif()
  else()
    add_library(${output_target} STATIC IMPORTED GLOBAL)
    set_target_properties(
      ${output_target}
      PROPERTIES IMPORTED_LOCATION "${_archive}")
  endif()
  add_dependencies(${output_target} ${name}-build)
  set(${out_binary} "${_binary}" PARENT_SCOPE)
endfunction()
