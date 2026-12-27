# Prefer package targets; source builds use the same upstream target graph.
set(ASCIICHAT_WEBRTC_RUNTIME_DLLS ""
    CACHE INTERNAL "WebRTC sanitizer runtime" FORCE)
# The macOS release SDK carries the complete libdatachannel archive graph.
if(
  NOT
  (USE_MUSL OR PLATFORM_IOS OR ASCIICHAT_BUILD_DEPS_FROM_SOURCE
        OR ASCIICHAT_MACOS_STATIC_SDK))
  find_package(LibDataChannel QUIET CONFIG)
  if(TARGET LibDataChannel::LibDataChannel)
    # ASan uses the release CRT; do not load the debug C++ CRT via WebRTC.
    if(WIN32 AND ASCIICHAT_ASAN_DYNAMIC_IMPORT_LIB)
      set(_webrtc_runtime_dlls "")
      foreach(_target LibDataChannel::LibDataChannel LibJuice::LibJuice)
        if(TARGET ${_target})
          get_target_property(_runtime ${_target} IMPORTED_LOCATION_RELEASE)
          if(_runtime AND EXISTS "${_runtime}")
            set_property(
              TARGET ${_target}
              PROPERTY MAP_IMPORTED_CONFIG_DEBUG Release)
            list(APPEND _webrtc_runtime_dlls "${_runtime}")
          endif()
        endif()
      endforeach()
      set(ASCIICHAT_WEBRTC_RUNTIME_DLLS "${_webrtc_runtime_dlls}"
          CACHE INTERNAL "WebRTC sanitizer runtime" FORCE)
      if(_webrtc_runtime_dlls)
        # vcpkg deploys from debug/bin even when an imported target maps
        # Debug to Release. Let the project's runtime staging own these DLLs.
        set(VCPKG_APPLOCAL_DEPS OFF)
      endif()
    endif()
    if(NOT TARGET libdatachannel)
      add_library(libdatachannel INTERFACE)
      target_link_libraries(
        libdatachannel
        INTERFACE LibDataChannel::LibDataChannel)
    endif()
    set(_libdatachannel_available TRUE)
    return()
  endif()
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(LIBDATACHANNEL_PC QUIET IMPORTED_TARGET libdatachannel)
    if(TARGET PkgConfig::LIBDATACHANNEL_PC)
      if(NOT TARGET libdatachannel)
        add_library(libdatachannel INTERFACE)
        target_link_libraries(
          libdatachannel
          INTERFACE PkgConfig::LIBDATACHANNEL_PC)
      endif()
      set(_libdatachannel_available TRUE)
      return()
    endif()
  endif()
endif()

include(${CMAKE_CURRENT_LIST_DIR}/../utils/SourceDependency.cmake)
function(asciichat_build_libdatachannel)
  asciichat_dependency_defaults()
  set(BUILD_SHARED_DEPS_LIBS ${BUILD_SHARED_LIBS})
  set(NO_TESTS ON)
  set(NO_EXAMPLES ON)
  set(NO_MEDIA ON)
  set(NO_WEBSOCKET ON)
  set(USE_GNUTLS OFF)
  set(USE_MBEDTLS OFF)
  set(PREFER_SYSTEM_LIB OFF)
  set(WARNINGS_AS_ERRORS OFF)
  set(sctp_werror OFF)
  set(_asciichat_libdatachannel_source
      "${DEPENDENCY_CACHE_SRC_DIR}/libdatachannel")
  set(_libdatachannel_patch
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/patches/patch-libdatachannel-cmake.cmake"
  )
  dependency_cache_declare(
    libdatachannel
    BINARY_DIR
    "${DEPENDENCY_CACHE_BUILD_DIR}/libdatachannel"
    GIT_REPOSITORY
    https://github.com/paullouisageneau/libdatachannel.git
    GIT_TAG
    v0.22.5
    GIT_SHALLOW
    TRUE
    GIT_SUBMODULES
    deps/plog
    deps/libjuice
    deps/usrsctp
    GIT_SUBMODULES_RECURSE
    TRUE
    SOURCE_DIR
    "${_asciichat_libdatachannel_source}"
    PATCH_COMMAND
    "${CMAKE_COMMAND}"
    "-DLIBDATACHANNEL_SOURCE_DIR=<SOURCE_DIR>"
    -P
    "${_libdatachannel_patch}")
  fetchcontent_getproperties(libdatachannel)
  if(NOT libdatachannel_POPULATED)
    cmake_policy(PUSH)
    if(POLICY CMP0169)
      cmake_policy(SET CMP0169 OLD)
    endif()
    dependency_cache_populate(libdatachannel)
    cmake_policy(POP)
  endif()
  # FetchContent skips PATCH_COMMAND for an explicit source override. Preserve
  # support for development checkouts by applying the idempotent patch there.
  if(FETCHCONTENT_SOURCE_DIR_LIBDATACHANNEL)
    set(LIBDATACHANNEL_SOURCE_DIR "${libdatachannel_SOURCE_DIR}")
    include("${_libdatachannel_patch}")
  endif()
  if(NOT TARGET OpenSSL::SSL)
    find_package(OpenSSL REQUIRED)
  endif()
  find_package(Threads REQUIRED)
  file(SHA256 "${CMAKE_CURRENT_FUNCTION_LIST_FILE}"
       LIBDATACHANNEL_INTEGRATION_ID)
  file(SHA256 "${_libdatachannel_patch}" LIBDATACHANNEL_PATCH_ID)
  set(LIBDATACHANNEL_CACHE_CROSS "${USE_MUSL}")
  if(PLATFORM_IOS)
    set(LIBDATACHANNEL_CACHE_CROSS TRUE)
    set(OPENSSL_USE_STATIC_LIBS TRUE)
  endif()
  set(LIBDATACHANNEL_CACHE_ZLIB_LIBRARY "")
  set(LIBDATACHANNEL_CACHE_ZLIB_INCLUDE "")
  if(TARGET zlib)
    get_target_property(LIBDATACHANNEL_CACHE_ZLIB_LIBRARY zlib
                        ASCIICHAT_PROVIDER_LIBRARY)
    get_target_property(LIBDATACHANNEL_CACHE_ZLIB_INCLUDE zlib
                        ASCIICHAT_PROVIDER_INCLUDE)
    if(NOT LIBDATACHANNEL_CACHE_ZLIB_INCLUDE)
      get_target_property(LIBDATACHANNEL_CACHE_ZLIB_INCLUDE zlib
                          INTERFACE_INCLUDE_DIRECTORIES)
    endif()
    if(NOT LIBDATACHANNEL_CACHE_ZLIB_LIBRARY
       OR NOT LIBDATACHANNEL_CACHE_ZLIB_INCLUDE)
      if(NOT LIBDATACHANNEL_CACHE_CROSS)
        # System providers without provider metadata fall back to FindZLIB.
        find_package(ZLIB QUIET)
        if(ZLIB_FOUND AND ZLIB_INCLUDE_DIRS)
          set(LIBDATACHANNEL_CACHE_ZLIB_INCLUDE "${ZLIB_INCLUDE_DIRS}")
          if(CMAKE_BUILD_TYPE STREQUAL "Debug" AND ZLIB_LIBRARY_DEBUG)
            set(LIBDATACHANNEL_CACHE_ZLIB_LIBRARY "${ZLIB_LIBRARY_DEBUG}")
          elseif(ZLIB_LIBRARY_RELEASE)
            set(LIBDATACHANNEL_CACHE_ZLIB_LIBRARY "${ZLIB_LIBRARY_RELEASE}")
          else()
            set(LIBDATACHANNEL_CACHE_ZLIB_LIBRARY "${ZLIB_LIBRARIES}")
          endif()
        endif()
      endif()
    endif()
    # Child initial.cmake cannot evaluate generator expressions or pair an
    # explicit library with a missing header directory.
    if(
      NOT
      LIBDATACHANNEL_CACHE_ZLIB_LIBRARY
      OR
      NOT
      LIBDATACHANNEL_CACHE_ZLIB_INCLUDE
      OR
      LIBDATACHANNEL_CACHE_ZLIB_LIBRARY
      MATCHES
      "\\$<[^>]+>"
      OR
      LIBDATACHANNEL_CACHE_ZLIB_INCLUDE
      MATCHES
      "\\$<[^>]+>")
      set(LIBDATACHANNEL_CACHE_ZLIB_LIBRARY "")
      set(LIBDATACHANNEL_CACHE_ZLIB_INCLUDE "")
    endif()
  endif()
  include(
    "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../utils/CachedChildLibrary.cmake")
  set(LIBDATACHANNEL_CACHE_SHARED "${BUILD_SHARED_LIBS}")
  set(ASCIICHAT_CACHED_LIBRARY_SHARED "${BUILD_SHARED_LIBS}")
  asciichat_cached_child_library(
    libdatachannel
    "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/libdatachannel"
    "${libdatachannel_SOURCE_DIR}"
    LIBDATACHANNEL_SOURCE_DIR
    datachannel
    datachannel
    datachannel
    _libdatachannel_child_binary
    juice
    usrsctp)
  unset(ASCIICHAT_CACHED_LIBRARY_SHARED)
  if(TARGET zlib-build)
    add_dependencies(libdatachannel-build zlib-build)
  endif()
  if(TARGET openssl-build)
    add_dependencies(libdatachannel-build openssl-build)
  endif()
  foreach(_library IN ITEMS juice usrsctp)
    add_library(libdatachannel-${_library} STATIC IMPORTED GLOBAL)
    set_target_properties(
      libdatachannel-${_library}
      PROPERTIES
        IMPORTED_LOCATION
        "${_libdatachannel_child_binary}/lib/${CMAKE_STATIC_LIBRARY_PREFIX}${_library}${CMAKE_STATIC_LIBRARY_SUFFIX}"
    )
    add_dependencies(libdatachannel-${_library} libdatachannel-build)
  endforeach()
  set_target_properties(
    datachannel
    PROPERTIES IMPORTED_LINK_INTERFACE_LANGUAGES CXX)
  target_compile_definitions(
    datachannel
    INTERFACE RTC_ENABLE_WEBSOCKET=0 RTC_ENABLE_MEDIA=0)
  if(NOT BUILD_SHARED_LIBS)
    target_compile_definitions(datachannel INTERFACE RTC_STATIC)
  endif()
  target_include_directories(
    datachannel
    INTERFACE "${libdatachannel_SOURCE_DIR}/include")
  if(NOT BUILD_SHARED_LIBS)
    target_link_libraries(
      datachannel
      INTERFACE libdatachannel-usrsctp libdatachannel-juice)
  endif()
  target_link_libraries(
    datachannel
    INTERFACE OpenSSL::SSL Threads::Threads ${CMAKE_DL_LIBS})
  if(WIN32)
    target_link_libraries(datachannel INTERFACE ws2_32 crypt32 iphlpapi bcrypt)
  endif()
  set(_asciichat_libdatachannel_source "${libdatachannel_SOURCE_DIR}"
      PARENT_SCOPE)
endfunction()
asciichat_build_libdatachannel()
if(NOT TARGET libdatachannel)
  add_library(libdatachannel INTERFACE)
  target_link_libraries(libdatachannel INTERFACE datachannel)
  target_include_directories(
    libdatachannel
    INTERFACE "${_asciichat_libdatachannel_source}/include")
endif()
set(_libdatachannel_available TRUE)
