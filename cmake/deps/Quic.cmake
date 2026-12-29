# ngtcp2's OpenSSL QUIC TLS backend requires the mainline QUIC TLS API. Probe
# the selected headers and linked SSL library, not the version of an openssl
# executable that might come from a different installation.
include(CheckCSourceCompiles)
include(CMakePushCheckState)

set(_ASCIICHAT_QUIC_CMAKE_DIR "${CMAKE_CURRENT_LIST_DIR}")

function(asciichat_check_quic_tls)
  if(NOT TARGET OpenSSL::SSL)
    message(FATAL_ERROR "QUIC requires the selected OpenSSL::SSL target")
  endif()

  cmake_push_check_state(RESET)
  # OpenSSL::SSL may not propagate its crypto dependency while CMake is
  # probing a static QUIC link. Require both selected targets explicitly so
  # the probe validates the same libraries used by the final executable.
  set(CMAKE_REQUIRED_LIBRARIES OpenSSL::SSL OpenSSL::Crypto ${CMAKE_DL_LIBS})
  if(TARGET Threads::Threads)
    list(APPEND CMAKE_REQUIRED_LIBRARIES Threads::Threads)
  endif()
  set(CMAKE_REQUIRED_INCLUDES "${OPENSSL_INCLUDE_DIR}")
  unset(ASCIICHAT_OPENSSL_QUIC_TLS_LINKS CACHE)
  check_c_source_compiles(
    [=[
#include <stddef.h>
#include <openssl/ssl.h>
#if !defined(OPENSSL_VERSION_NUMBER) || OPENSSL_VERSION_NUMBER < 0x30600000L
#error QUIC requires OpenSSL 3.6.0 or newer
#endif
int main(void) {
  return SSL_set_quic_tls_cbs(NULL, NULL, NULL);
}
]=]
    ASCIICHAT_OPENSSL_QUIC_TLS_LINKS)
  cmake_pop_check_state()

  if(NOT ASCIICHAT_OPENSSL_QUIC_TLS_LINKS)
    message(
      FATAL_ERROR "QUIC requires OpenSSL 3.6.0 or newer with the linked SSL_set_quic_tls_cbs API. "
                  "Check the selected OpenSSL headers, libraries, and CMake toolchain.")
  endif()
endfunction()

# CI restores the parent build and dependency trees independently. A parent
# configure stamp is only valid while the corresponding child cache exists.
function(asciichat_check_quic_configure_stamp target)
  externalproject_get_property(${target} BINARY_DIR STAMP_DIR)
  if(NOT EXISTS "${BINARY_DIR}/CMakeCache.txt")
    file(REMOVE "${STAMP_DIR}/${target}-configure")
    foreach(config IN LISTS CMAKE_CONFIGURATION_TYPES)
      file(REMOVE "${STAMP_DIR}/${config}/${target}-configure")
    endforeach()
  endif()
endfunction()

function(asciichat_configure_quic)
  # The two upstream projects both define a global `check` target. Configure
  # them in separate CMake builds so their target names and options cannot
  # collide
  # with each other or with the parent project.
  include(ExternalProject)

  if(USE_MUSL OR ASCIICHAT_STATIC_DEPS)
    set(_quic_shared OFF)
  else()
    set(_quic_shared ${BUILD_SHARED_LIBS})
  endif()
  if(_quic_shared)
    set(_quic_shared_type SHARED)
    set(_quic_library_prefix "${CMAKE_SHARED_LIBRARY_PREFIX}")
    set(_quic_library_suffix "${CMAKE_SHARED_LIBRARY_SUFFIX}")
    set(_quic_ngtcp2_target ngtcp2)
    set(_quic_ngtcp2_crypto_target ngtcp2_crypto_ossl)
    set(_quic_nghttp3_target nghttp3)
    set(_quic_enable_shared ON)
    set(_quic_enable_static OFF)
  else()
    set(_quic_shared_type STATIC)
    set(_quic_library_prefix "${CMAKE_STATIC_LIBRARY_PREFIX}")
    set(_quic_library_suffix "${CMAKE_STATIC_LIBRARY_SUFFIX}")
    set(_quic_ngtcp2_target ngtcp2_static)
    set(_quic_ngtcp2_crypto_target ngtcp2_crypto_ossl_static)
    set(_quic_nghttp3_target nghttp3_static)
    set(_quic_enable_shared OFF)
    set(_quic_enable_static ON)
  endif()
  message(STATUS "QUIC dependency libraries: ${_quic_shared}")

  set(_quic_common_args
      "-DCMAKE_BUILD_TYPE:STRING=${CMAKE_BUILD_TYPE}"
      "-DCMAKE_PROJECT_INCLUDE:FILEPATH=${CMAKE_SOURCE_DIR}/cmake/deps/QuicExternalSetup.cmake"
      "-DCMAKE_C_COMPILER:FILEPATH=${CMAKE_C_COMPILER}" "-DCMAKE_CXX_COMPILER:FILEPATH=${CMAKE_CXX_COMPILER}"
      "-DCMAKE_MAKE_PROGRAM:FILEPATH=${CMAKE_MAKE_PROGRAM}" "-DCMAKE_POSITION_INDEPENDENT_CODE:BOOL=ON"
      "-DCMAKE_REQUIRED_INCLUDES:STRING=${OPENSSL_INCLUDE_DIR}" "-DHAVE_SSL_PROVIDE_QUIC_DATA:BOOL=OFF"
      "-DHAVE_SSL_SET_QUIC_TLS_CBS:BOOL=ON" "-DENABLE_LIB_ONLY:BOOL=ON"
      "-DENABLE_STATIC_LIB:BOOL=${_quic_enable_static}" "-DENABLE_SHARED_LIB:BOOL=${_quic_enable_shared}"
      "-DBUILD_TESTING:BOOL=OFF")
  # Keep the isolated ngtcp2 configure aligned with the parent dependency
  # configuration.  In particular, debug/shared builds must not reuse a
  # stale static OpenSSL selection from an earlier configure.
  if(_quic_shared)
    list(APPEND _quic_common_args "-DOPENSSL_USE_STATIC_LIBS:BOOL=OFF")
  else()
    list(APPEND _quic_common_args "-DOPENSSL_USE_STATIC_LIBS:BOOL=ON")
  endif()
  if(WIN32)
    # The isolated ngtcp2 project links its OpenSSL-backed DLL directly;
    # unlike the parent target it does not inherit the Windows system
    # libraries from quic's interface link requirements.  Keep
    # the linker syntax native to the selected compiler: GNU linkers
    # consume MinGW import libraries as -l names, while MSVC linkers need
    # /DEFAULTLIB directives.
    if(
      CMAKE_C_COMPILER_ID STREQUAL "MSVC" OR CMAKE_C_SIMULATE_ID STREQUAL "MSVC" OR CMAKE_C_COMPILER_FRONTEND_VARIANT
      STREQUAL "MSVC")
      set(_quic_windows_system_link_flags "-Xlinker /DEFAULTLIB:ws2_32.lib -Xlinker /DEFAULTLIB:crypt32.lib")
    else()
      set(_quic_windows_system_link_flags "-lws2_32 -lcrypt32")
    endif()
  endif()
  # The parent vcpkg toolchain must not be inherited by these isolated
  # projects: it can redirect them to VCPKG_ROOT/installed and ignore the
  # restored cache paths. Their required OpenSSL paths are passed explicitly
  # below, so they remain independent of package-manager mutation.
  foreach(
    _variable CMAKE_SYSROOT CMAKE_OSX_SYSROOT CMAKE_OSX_ARCHITECTURES CMAKE_OSX_DEPLOYMENT_TARGET
    CMAKE_C_COMPILER_TARGET CMAKE_MSVC_RUNTIME_LIBRARY CMAKE_C_FLAGS CMAKE_C_FLAGS_DEBUG CMAKE_C_FLAGS_RELEASE
    CMAKE_C_FLAGS_RELWITHDEBINFO CMAKE_C_FLAGS_MINSIZEREL CMAKE_EXE_LINKER_FLAGS CMAKE_SHARED_LINKER_FLAGS
    CMAKE_MODULE_LINKER_FLAGS VCPKG_INSTALLED_DIR VCPKG_TARGET_TRIPLET)
    if(DEFINED ${_variable} AND NOT "${${_variable}}" STREQUAL "")
      set(_quic_var_value "${${_variable}}")
      if(
        WIN32 AND NOT MINGW AND _variable STREQUAL "CMAKE_C_FLAGS" AND NOT "${_quic_var_value}" MATCHES
        "(^|[ \t])[-/]D_CRT_SECURE_NO_WARNINGS([= \t]|$)")
        string(APPEND _quic_var_value " -D_CRT_SECURE_NO_WARNINGS")
      endif()
      list(APPEND _quic_common_args "-D${_variable}:STRING=${_quic_var_value}")
    endif()
  endforeach()
  if(WIN32 AND NOT MINGW AND (NOT DEFINED CMAKE_C_FLAGS OR "${CMAKE_C_FLAGS}" STREQUAL ""))
    list(APPEND _quic_common_args "-DCMAKE_C_FLAGS:STRING=-D_CRT_SECURE_NO_WARNINGS")
  endif()
  # Explicitly clear a previously cached parent toolchain in a reused
  # generator-specific directory; ngtcp2/nghttp3 receive their dependency
  # locations through the arguments below and do not need vcpkg's toolchain.
  list(APPEND _quic_common_args "-DCMAKE_TOOLCHAIN_FILE:FILEPATH=")
  # Forward selected linker (wild/mold/lld/bfd) and musl toolchain variables.
  include("${_ASCIICHAT_QUIC_CMAKE_DIR}/../toolchains/MuslFlags.cmake")
  asciichat_musl_cmake_args(_quic_linker_and_musl_args AS_DEFINE_ARGS)
  list(APPEND _quic_common_args ${_quic_linker_and_musl_args})
  if(USE_MUSL)
    list(
      APPEND _quic_common_args "-DCMAKE_TRY_COMPILE_TARGET_TYPE:STRING=STATIC_LIBRARY"
      "-DCMAKE_C_FLAGS:STRING=${CMAKE_C_FLAGS} -pthread" "-DCMAKE_CXX_FLAGS:STRING=${CMAKE_CXX_FLAGS} -pthread"
      "-DCMAKE_EXE_LINKER_FLAGS:STRING=${CMAKE_EXE_LINKER_FLAGS} -pthread"
      "-DCMAKE_SHARED_LINKER_FLAGS:STRING=${CMAKE_SHARED_LINKER_FLAGS} -pthread" "-DCMAKE_HAVE_LIBC_PTHREAD:INTERNAL=1"
      "-DCMAKE_USE_PTHREADS_INIT:INTERNAL=1" "-DCMAKE_THREAD_LIBS_INIT:STRING=-pthread"
      "-DDEPENDENCY_CACHE_DIR:STRING=${DEPENDENCY_CACHE_DIR}")
  endif()
  if(CMAKE_CROSSCOMPILING)
    list(APPEND _quic_common_args "-DCMAKE_SYSTEM_NAME:STRING=${CMAKE_SYSTEM_NAME}"
         "-DCMAKE_SYSTEM_PROCESSOR:STRING=${CMAKE_SYSTEM_PROCESSOR}")
  endif()

  # The ngtcp2 configure is a separate CMake process. Generator expressions
  # such as $<TARGET_FILE:OpenSSL::SSL> are only valid in the parent build's
  # generated buildsystem and are rejected by CMake 4.5 while ngtcp2 runs
  # try_compile checks. Pass the already-resolved FindOpenSSL paths instead.
  # Prefer the selected parent targets over the legacy FindOpenSSL cache
  # variables.  vcpkg can leave x64-windows-static paths in those variables
  # after a previous configure even though the parent selected shared
  # x64-windows libraries.
  if(WIN32)
    # vcpkg's debug import libraries are the authoritative shared Windows
    # paths; imported-target properties can retain a stale path.  For the
    # static triplet, pass the release import libraries explicitly too;
    # OPENSSL_SSL_LIBRARY may otherwise be a CMake optimized/debug list,
    # which cannot be represented by a child FILEPATH cache entry.
    set(_quic_vcpkg_root "${VCPKG_INSTALLED_DIR}")
    if(NOT _quic_vcpkg_root)
      set(_quic_vcpkg_root "${DEPENDENCY_CACHE_ROOT}/vcpkg")
    endif()
    set(_quic_vcpkg_debug_libdir "${_quic_vcpkg_root}/${VCPKG_TARGET_TRIPLET}/debug/lib")
    if(_quic_shared AND NOT VCPKG_BUILD_TYPE STREQUAL "release")
      set(_quic_ssl_file "${_quic_vcpkg_debug_libdir}/libssl.lib")
      set(_quic_crypto_file "${_quic_vcpkg_debug_libdir}/libcrypto.lib")
    else()
      set(_quic_vcpkg_libdir "${_quic_vcpkg_root}/${VCPKG_TARGET_TRIPLET}/lib")
      set(_quic_ssl_file "${_quic_vcpkg_libdir}/libssl.lib")
      set(_quic_crypto_file "${_quic_vcpkg_libdir}/libcrypto.lib")
    endif()
  else()
    set(_quic_ssl_file "${OPENSSL_SSL_LIBRARY}")
    set(_quic_crypto_file "${OPENSSL_CRYPTO_LIBRARY}")
  endif()
  if(WIN32 AND _quic_shared)
    # FindOpenSSL also caches legacy release/debug variables. Override
    # both configurations so a prior static configure cannot leak into
    # this shared external project.
    set(_quic_openssl_cache_args
        "-DSSL_EAY_RELEASE:FILEPATH=${_quic_ssl_file}" "-DLIB_EAY_RELEASE:FILEPATH=${_quic_crypto_file}"
        "-DSSL_EAY_DEBUG:FILEPATH=${_quic_ssl_file}" "-DLIB_EAY_DEBUG:FILEPATH=${_quic_crypto_file}")
  else()
    set(_quic_openssl_cache_args)
  endif()
  if(WIN32)
    # FindOpenSSL in the isolated child does not inherit the parent's
    # vcpkg prefix. Pass the resolved triplet paths explicitly for both
    # shared and static configurations.
    set(_quic_openssl_root "${_quic_vcpkg_root}/${VCPKG_TARGET_TRIPLET}")
    list(
      APPEND _quic_common_args "-DOPENSSL_ROOT_DIR:PATH=${_quic_openssl_root}"
      "-DOPENSSL_SSL_LIBRARY:FILEPATH=${_quic_ssl_file}" "-DOPENSSL_CRYPTO_LIBRARY:FILEPATH=${_quic_crypto_file}"
      "-DOPENSSL_USE_STATIC_LIBS:BOOL=${OPENSSL_USE_STATIC_LIBS}" ${_quic_openssl_cache_args})
  endif()
  if(WIN32)
    # Keep the Windows system libraries in the child linker flags.  The
    # OpenSSL::SSL -> OpenSSL::Crypto relationship is established by
    # QuicExternalSetup.cmake so CMake places crypto after the objects.
    list(
      APPEND _quic_common_args "-DCMAKE_SHARED_LINKER_FLAGS_RELEASE:STRING=${_quic_windows_system_link_flags}"
      "-DCMAKE_SHARED_LINKER_FLAGS_DEBUG:STRING=${_quic_windows_system_link_flags}"
      "-DCMAKE_SHARED_LINKER_FLAGS_RELWITHDEBINFO:STRING=${_quic_windows_system_link_flags}"
      "-DCMAKE_SHARED_LINKER_FLAGS_MINSIZEREL:STRING=${_quic_windows_system_link_flags}")
  endif()

  include("${CMAKE_SOURCE_DIR}/cmake/utils/CachedSource.cmake")
  asciichat_cached_source_copy(_ngtcp2_source "${CMAKE_SOURCE_DIR}/deps/ascii-chat-deps/ngtcp2" ngtcp2)
  asciichat_cached_source_copy(_nghttp3_source "${CMAKE_SOURCE_DIR}/deps/ascii-chat-deps/nghttp3" nghttp3)
  # A cached CMake build is bound to its source directory. Give each source
  # revision its own build tree, shared by checkouts with identical sources.
  string(SHA256 _ngtcp2_source_key "${_ngtcp2_source}")
  string(SUBSTRING "${_ngtcp2_source_key}" 0 12 _ngtcp2_source_key)
  string(SHA256 _nghttp3_source_key "${_nghttp3_source}")
  string(SUBSTRING "${_nghttp3_source_key}" 0 12 _nghttp3_source_key)
  # External CMake projects cannot share a binary directory across
  # generators. Keep each generator/toolset's build tree in the dependency
  # cache so Ninja, Visual Studio, and other valid host setups coexist.
  string(REGEX REPLACE "[^A-Za-z0-9_.-]" "-" _quic_generator_cache "${CMAKE_GENERATOR}")
  if(CMAKE_GENERATOR_PLATFORM)
    string(REGEX REPLACE "[^A-Za-z0-9_.-]" "-" _quic_platform_cache "${CMAKE_GENERATOR_PLATFORM}")
    string(APPEND _quic_generator_cache "-" "${_quic_platform_cache}")
  endif()
  if(CMAKE_GENERATOR_TOOLSET)
    string(REGEX REPLACE "[^A-Za-z0-9_.-]" "-" _quic_toolset_cache "${CMAKE_GENERATOR_TOOLSET}")
    string(APPEND _quic_generator_cache "-" "${_quic_toolset_cache}")
  endif()
  set(_ngtcp2_build "${DEPENDENCY_CACHE_BUILD_DIR}/ngtcp2/${_quic_generator_cache}")
  if(WIN32)
    # Import library names stay the same across OpenSSL versions. Separate the
    # child build trees so another configure cannot replace the linked DLL.
    string(SHA256 _quic_openssl_key "${OPENSSL_VERSION}|${OPENSSL_INCLUDE_DIR}|${_quic_ssl_file}|${_quic_crypto_file}")
    string(SUBSTRING "${_quic_openssl_key}" 0 12 _quic_openssl_key)
    string(APPEND _ngtcp2_build "/${_quic_openssl_key}")
  endif()
  string(APPEND _ngtcp2_build "/${_ngtcp2_source_key}")
  set(_nghttp3_build "${DEPENDENCY_CACHE_BUILD_DIR}/nghttp3/${_quic_generator_cache}/${_nghttp3_source_key}")
  set(ASCIICHAT_NGTCP2_BUILD_DIR "${_ngtcp2_build}" PARENT_SCOPE)
  set(ASCIICHAT_NGHTTP3_BUILD_DIR "${_nghttp3_build}" PARENT_SCOPE)
  # Multi-config generators place each library and import library beneath
  # its configuration directory.  This includes Ninja Multi-Config, which
  # is the native MSVC preset; treating only Visual Studio as multi-config
  # makes the imported target point at the wrong (configuration-less) path.
  if(CMAKE_CONFIGURATION_TYPES)
    if(CMAKE_BUILD_TYPE STREQUAL "Release")
      set(_quic_config_name Release)
    else()
      set(_quic_config_name Debug)
    endif()
    set(_quic_config_suffix "/${_quic_config_name}")
    set(_quic_config_args --config "${_quic_config_name}")
  else()
    set(_quic_config_suffix)
    set(_quic_config_args)
  endif()
  set(_ngtcp2_library "${_ngtcp2_build}/lib${_quic_config_suffix}/${_quic_library_prefix}ngtcp2${_quic_library_suffix}")
  set(_ngtcp2_crypto_library
      "${_ngtcp2_build}/crypto/ossl${_quic_config_suffix}/${_quic_library_prefix}ngtcp2_crypto_ossl${_quic_library_suffix}"
  )
  set(_nghttp3_library
      "${_nghttp3_build}/lib${_quic_config_suffix}/${_quic_library_prefix}nghttp3${_quic_library_suffix}")
  set(ASCIICHAT_NGTCP2_LIBRARY "${_ngtcp2_library}" CACHE FILEPATH "Selected ngtcp2 library" FORCE)
  set(ASCIICHAT_NGTCP2_INCLUDE_DIR "${_ngtcp2_source}/lib/includes;${_ngtcp2_build}/lib/includes"
      CACHE STRING "Selected ngtcp2 headers" FORCE)
  set(ASCIICHAT_NGTCP2_BUILD_INCLUDE_DIR "${_ngtcp2_build}/lib/includes" CACHE PATH "Generated ngtcp2 headers" FORCE)
  set(ASCIICHAT_NGHTTP3_LIBRARY "${_nghttp3_library}" CACHE FILEPATH "Selected nghttp3 library" FORCE)
  set(ASCIICHAT_NGHTTP3_INCLUDE_DIR "${_nghttp3_source}/lib/includes;${_nghttp3_build}/lib/includes"
      CACHE STRING "Selected nghttp3 headers" FORCE)
  set(ASCIICHAT_NGHTTP3_BUILD_INCLUDE_DIR "${_nghttp3_build}/lib/includes" CACHE PATH "Generated nghttp3 headers" FORCE)
  if(WIN32 AND _quic_shared)
    if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
      set(_quic_import_suffix ".dll.a")
      set(_quic_import_prefix "lib")
    else()
      set(_quic_import_suffix ".lib")
      set(_quic_import_prefix)
    endif()
    set(_ngtcp2_import_library
        "${_ngtcp2_build}/lib${_quic_config_suffix}/${_quic_import_prefix}ngtcp2${_quic_import_suffix}")
    set(_ngtcp2_crypto_import_library
        "${_ngtcp2_build}/crypto/ossl${_quic_config_suffix}/${_quic_import_prefix}ngtcp2_crypto_ossl${_quic_import_suffix}"
    )
    set(_nghttp3_import_library
        "${_nghttp3_build}/lib${_quic_config_suffix}/${_quic_import_prefix}nghttp3${_quic_import_suffix}")
  endif()
  set(_ngtcp2_byproducts "${_ngtcp2_library}" "${_ngtcp2_crypto_library}")
  set(_nghttp3_byproducts "${_nghttp3_library}")
  if(WIN32 AND _quic_shared)
    list(APPEND _ngtcp2_byproducts "${_ngtcp2_import_library}" "${_ngtcp2_crypto_import_library}")
    list(APPEND _nghttp3_byproducts "${_nghttp3_import_library}")
  endif()
  file(MAKE_DIRECTORY "${_ngtcp2_build}/lib/includes" "${_nghttp3_build}/lib/includes")

  # `--quiet` is not a Ninja option; keep the nested CMake build portable
  # across Ninja and Visual Studio generators.
  set(_quic_build_tail)

  if(USE_MUSL AND ASCIICHAT_OPENSSL_BUILD_REQUIRED)
    # OpenSSL is an ExternalProject on a cold musl cache.  Run the real
    # header-and-link probe in a child configure after that target installs,
    # but before ngtcp2 configures against the staged prefix.
    set(_quic_probe_source "${DEPENDENCY_CACHE_DIR}/quic-tls-probe")
    set(_quic_probe_build "${_quic_probe_source}-build")
    file(MAKE_DIRECTORY "${_quic_probe_source}")
    file(
      WRITE "${_quic_probe_source}/CMakeLists.txt"
      [=[
cmake_minimum_required(VERSION 3.25)
project(asciichat_quic_tls_probe LANGUAGES C)
include(CheckCSourceCompiles)
set(CMAKE_REQUIRED_INCLUDES "${OPENSSL_INCLUDE_DIR}")
separate_arguments(
  _quic_probe_link_list
  UNIX_COMMAND "${ASCIICHAT_QUIC_PROBE_LINK_FLAGS}")
set(CMAKE_REQUIRED_LIBRARIES
    "${OPENSSL_SSL_LIBRARY};${OPENSSL_CRYPTO_LIBRARY};${CMAKE_DL_LIBS};-Wl,--start-group;${_quic_probe_link_list};-Wl,--end-group"
)
check_c_source_compiles("#include <openssl/ssl.h>
int main(void) { SSL_set_quic_tls_cbs(NULL, NULL, NULL); return 0; }
" ASCIICHAT_OPENSSL_QUIC_TLS_LINKS)
if(NOT ASCIICHAT_OPENSSL_QUIC_TLS_LINKS)
  if(EXISTS "${CMAKE_BINARY_DIR}/CMakeFiles/CMakeConfigureLog.yaml")
    file(READ "${CMAKE_BINARY_DIR}/CMakeFiles/CMakeConfigureLog.yaml" _probe_log)
    message(STATUS "quic-tls-probe CMakeConfigureLog.yaml:\n${_probe_log}")
  endif()
  message(FATAL_ERROR "QUIC requires a linkable SSL_set_quic_tls_cbs in staged musl OpenSSL")
endif()
]=])
    set(_quic_probe_link_flags "${CMAKE_EXE_LINKER_FLAGS} ${CMAKE_C_STANDARD_LIBRARIES}")
    string(REPLACE ";" " " _quic_probe_link_flags "${_quic_probe_link_flags}")
    set(_quic_probe_cache "${_quic_probe_source}/probe-cache.cmake")
    file(WRITE "${_quic_probe_cache}"
         "set(ASCIICHAT_QUIC_PROBE_LINK_FLAGS [==[${_quic_probe_link_flags}]==] CACHE STRING \"\")\n")
    externalproject_add(
      quic-tls-check
      SOURCE_DIR "${_quic_probe_source}"
      BINARY_DIR "${_quic_probe_build}"
      DOWNLOAD_COMMAND ""
      UPDATE_COMMAND ""
      BUILD_COMMAND ""
      INSTALL_COMMAND ""
      CMAKE_ARGS "-C" "${_quic_probe_cache}" ${_quic_linker_and_musl_args}
                 "-DCMAKE_C_COMPILER:FILEPATH=${CMAKE_C_COMPILER}"
                 "-DCMAKE_C_COMPILER_TARGET:STRING=${CMAKE_C_COMPILER_TARGET}" "-DCMAKE_C_COMPILER_WORKS:BOOL=ON"
                 "-DCMAKE_C_FLAGS:STRING=${CMAKE_C_FLAGS}" "-DCMAKE_EXE_LINKER_FLAGS:STRING="
                 "-DOPENSSL_INCLUDE_DIR:PATH=${OPENSSL_INCLUDE_DIR}"
                 "-DOPENSSL_SSL_LIBRARY:FILEPATH=${OPENSSL_SSL_LIBRARY}"
                 "-DOPENSSL_CRYPTO_LIBRARY:FILEPATH=${OPENSSL_CRYPTO_LIBRARY}")
    add_dependencies(quic-tls-check openssl-build)
  else()
    # Cached OpenSSL is already installed, so retain the immediate probe.
    asciichat_check_quic_tls()
  endif()

  # The executable's RUNPATH is not inherited by a shared ngtcp2 backend.
  # Give the isolated backend its own search path for staged OpenSSL.
  set(_quic_openssl_runtime_args)
  if(UNIX AND _quic_shared AND ASCIICHAT_OPENSSL_RUNTIME_DIR)
    list(APPEND _quic_openssl_runtime_args "-DCMAKE_BUILD_RPATH:STRING=${ASCIICHAT_OPENSSL_RUNTIME_DIR}")
  endif()
  set(_quic_openssl_root_args)
  if(WIN32 AND _quic_vcpkg_root)
    list(APPEND _quic_openssl_root_args "-DOPENSSL_ROOT_DIR:PATH=${_quic_vcpkg_root}/${VCPKG_TARGET_TRIPLET}")
  endif()
  set(_ngtcp2_cached TRUE)
  foreach(_artifact IN LISTS _ngtcp2_byproducts)
    if(NOT EXISTS "${_artifact}")
      set(_ngtcp2_cached FALSE)
      break()
    endif()
  endforeach()
  if(_ngtcp2_cached AND NOT EXISTS "${_ngtcp2_build}/lib/includes/ngtcp2/version.h")
    set(_ngtcp2_cached FALSE)
  endif()
  if(_ngtcp2_cached)
    add_custom_target(ngtcp2-build)
    message(STATUS "  ngtcp2 found in artifact cache: ${_ngtcp2_build}")
  else()
    externalproject_add(
      ngtcp2-build
      SOURCE_DIR "${_ngtcp2_source}"
      BINARY_DIR "${_ngtcp2_build}"
      DOWNLOAD_COMMAND ""
      UPDATE_COMMAND ""
      INSTALL_COMMAND ""
      CMAKE_ARGS ${_quic_common_args} "-DENABLE_OPENSSL:BOOL=ON" "-DOPENSSL_INCLUDE_DIR:PATH=${OPENSSL_INCLUDE_DIR}"
                 "-DOPENSSL_INCLUDE_DIRS:PATH=${OPENSSL_INCLUDE_DIR}" ${_quic_openssl_root_args}
                 "-D_OPENSSL_INCLUDE_DIRS:INTERNAL=${OPENSSL_INCLUDE_DIR}"
                 "-D_OPENSSL_INCLUDEDIR:INTERNAL=${OPENSSL_INCLUDE_DIR}"
                 "-DOPENSSL_SSL_LIBRARY:FILEPATH=${_quic_ssl_file}"
                 "-DOPENSSL_CRYPTO_LIBRARY:FILEPATH=${_quic_crypto_file}"
                 "-DOPENSSL_USE_STATIC_LIBS:BOOL=${OPENSSL_USE_STATIC_LIBS}" ${_quic_openssl_cache_args}
                 ${_quic_openssl_runtime_args} "-DVCPKG_MANIFEST_INSTALL:BOOL=OFF"
      BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> ${_quic_config_args} --target ${_quic_ngtcp2_crypto_target}
                    ${_quic_build_tail}
      BUILD_BYPRODUCTS ${_ngtcp2_byproducts}
      EXCLUDE_FROM_ALL TRUE)
    asciichat_check_quic_configure_stamp(ngtcp2-build)
    if(TARGET quic-tls-check)
      add_dependencies(ngtcp2-build quic-tls-check)
    endif()
    if(TARGET openssl-build)
      add_dependencies(ngtcp2-build openssl-build)
    endif()
  endif()

  set(_nghttp3_cached TRUE)
  foreach(_artifact IN LISTS _nghttp3_byproducts)
    if(NOT EXISTS "${_artifact}")
      set(_nghttp3_cached FALSE)
      break()
    endif()
  endforeach()
  if(_nghttp3_cached AND NOT EXISTS "${_nghttp3_build}/lib/includes/nghttp3/version.h")
    set(_nghttp3_cached FALSE)
  endif()
  if(_nghttp3_cached)
    add_custom_target(nghttp3-build)
    message(STATUS "  nghttp3 found in artifact cache: ${_nghttp3_build}")
  else()
    externalproject_add(
      nghttp3-build
      SOURCE_DIR "${_nghttp3_source}"
      BINARY_DIR "${_nghttp3_build}"
      DOWNLOAD_COMMAND ""
      UPDATE_COMMAND ""
      INSTALL_COMMAND ""
      CMAKE_ARGS ${_quic_common_args} "-DVCPKG_MANIFEST_INSTALL:BOOL=OFF"
      BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> ${_quic_config_args} --target ${_quic_nghttp3_target}
                    ${_quic_build_tail}
      BUILD_BYPRODUCTS ${_nghttp3_byproducts}
      EXCLUDE_FROM_ALL TRUE)
    asciichat_check_quic_configure_stamp(nghttp3-build)
  endif()

  add_library(ngtcp2 ${_quic_shared_type} IMPORTED GLOBAL)
  set_target_properties(ngtcp2 PROPERTIES IMPORTED_LOCATION "${_ngtcp2_library}")
  if(WIN32 AND _quic_shared)
    set_target_properties(ngtcp2 PROPERTIES IMPORTED_IMPLIB "${_ngtcp2_import_library}")
  endif()
  add_library(ngtcp2-crypto ${_quic_shared_type} IMPORTED GLOBAL)
  set_target_properties(ngtcp2-crypto PROPERTIES IMPORTED_LOCATION "${_ngtcp2_crypto_library}")
  if(WIN32 AND _quic_shared)
    set_target_properties(ngtcp2-crypto PROPERTIES IMPORTED_IMPLIB "${_ngtcp2_crypto_import_library}")
  endif()
  add_library(nghttp3 ${_quic_shared_type} IMPORTED GLOBAL)
  set_target_properties(nghttp3 PROPERTIES IMPORTED_LOCATION "${_nghttp3_library}")
  if(WIN32 AND _quic_shared)
    set_target_properties(nghttp3 PROPERTIES IMPORTED_IMPLIB "${_nghttp3_import_library}")
  endif()

  add_library(quic INTERFACE)
  add_dependencies(quic ngtcp2-build nghttp3-build)
  target_include_directories(
    quic INTERFACE "${_ngtcp2_source}/lib/includes" "${_ngtcp2_build}/lib/includes" "${_ngtcp2_source}/crypto/includes"
                   "${_nghttp3_source}/lib/includes" "${_nghttp3_build}/lib/includes")
  if(NOT _quic_shared)
    target_compile_definitions(quic INTERFACE NGTCP2_STATICLIB NGHTTP3_STATICLIB)
  endif()
  target_link_libraries(quic INTERFACE ngtcp2-crypto ngtcp2 nghttp3 OpenSSL::SSL)
  if(WIN32)
    target_link_libraries(quic INTERFACE ws2_32 bcrypt crypt32)
  endif()

endfunction()
