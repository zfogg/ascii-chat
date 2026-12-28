# Installed packages retain their own static/shared dependency configuration.
option(ASCIICHAT_USE_SYSTEM_LIBWEBSOCKETS
       "Use system libwebsockets when the package is available" ON)
if(
  (WIN32 OR ASCIICHAT_USE_SYSTEM_LIBWEBSOCKETS)
  AND
  NOT
  ASCIICHAT_BUILD_DEPS_FROM_SOURCE
  AND
  NOT
  PLATFORM_IOS
  AND
  NOT
  USE_MUSL)
  if(WIN32)
    # The vcpkg port ships a config file, but its package is not visible
    # through the project's staged prefix during configure. Discover the
    # staged archive directly and retain the required system closure.
    find_path(
      _asciichat_lws_include
      NAMES libwebsockets.h
      PATHS "${VCPKG_INCLUDE_PATH}"
      REQUIRED)
    find_library(
      _asciichat_lws_library
      NAMES websockets
      PATHS "${VCPKG_LIB_PATH}"
      REQUIRED)
    add_library(libwebsockets UNKNOWN IMPORTED GLOBAL)
    set_target_properties(
      libwebsockets
      PROPERTIES
        IMPORTED_LOCATION "${_asciichat_lws_library}"
        INTERFACE_INCLUDE_DIRECTORIES "${_asciichat_lws_include}"
        INTERFACE_LINK_LIBRARIES "OpenSSL::SSL;ZLIB::ZLIB;ws2_32")
    if(TARGET project-options)
      target_compile_definitions(project-options INTERFACE HAVE_LIBWEBSOCKETS=1)
    endif()
    return()
  endif()
  # Homebrew's CMake config adds its include paths to the entire directory.
  # Use the scoped pkg-config target when building the macOS release SDK so
  # installed headers cannot shadow the bundled source headers.
  if(NOT ASCIICHAT_MACOS_STATIC_SDK)
    find_package(libwebsockets QUIET CONFIG)
  endif()
  if(ASCIICHAT_MACOS_STATIC_SDK OR NOT libwebsockets_FOUND)
    include(FindPkgConfig)
    pkg_check_modules(libwebsockets QUIET IMPORTED_TARGET libwebsockets)
    if(libwebsockets_FOUND AND NOT TARGET libwebsockets::libwebsockets)
      add_library(libwebsockets::libwebsockets ALIAS PkgConfig::libwebsockets)
    endif()
  endif()
  if(libwebsockets_FOUND)
    message(
      STATUS
        "${BoldGreen}✓${ColorReset} libwebsockets found (installed package)")
    if(TARGET project-options)
      target_compile_definitions(project-options INTERFACE HAVE_LIBWEBSOCKETS=1)
    endif()

    if(ASCIICHAT_MACOS_STATIC_SDK)
      find_library(
        _asciichat_lws_static_archive
        NAMES libwebsockets.a
        PATHS ${libwebsockets_STATIC_LIBRARY_DIRS} NO_DEFAULT_PATH
        REQUIRED)
      add_library(libwebsockets INTERFACE)
      target_include_directories(
        libwebsockets
        INTERFACE ${libwebsockets_INCLUDE_DIRS})
      target_link_libraries(
        libwebsockets
        INTERFACE
          "${_asciichat_lws_static_archive}" OpenSSL::SSL ZLIB::ZLIB
          "-framework CoreFoundation" "-framework SystemConfiguration")
      return()
    endif()

    # Prefer the shared target when the package exports both static and shared
    # variants. Linking the static target into libasciichat can fail when the
    # package was not compiled as position-independent code.
    if(TARGET websockets_shared)
      set(_asciichat_lws_provider websockets_shared)
    elseif(TARGET websockets)
      set(_asciichat_lws_provider websockets)
    elseif(TARGET libwebsockets::libwebsockets)
      set(_asciichat_lws_provider libwebsockets::libwebsockets)
    elseif(libwebsockets_LINK_LIBRARIES)
      add_library(libwebsockets-provider INTERFACE)
      target_link_libraries(
        libwebsockets-provider
        INTERFACE ${libwebsockets_LINK_LIBRARIES})
      set(_asciichat_lws_provider libwebsockets-provider)
    else()
      message(
        FATAL_ERROR
          "libwebsockets was found, but it did not provide a link target or library"
      )
    endif()
    add_library(libwebsockets INTERFACE)
    target_link_libraries(libwebsockets INTERFACE ${_asciichat_lws_provider})
    if(APPLE)
      target_link_libraries(
        libwebsockets
        INTERFACE "-framework CoreFoundation" "-framework SystemConfiguration")
    endif()
    return()
  endif()
endif()

include(${CMAKE_CURRENT_LIST_DIR}/../utils/SourceDependency.cmake)
function(asciichat_build_libwebsockets)
  asciichat_dependency_defaults()
  # Function probes must link to distinguish platform APIs from missing symbols.
  set(CMAKE_TRY_COMPILE_TARGET_TYPE EXECUTABLE)
  if(USE_MUSL)
    # Use the target CRT rather than the host's implicit runtime.
    include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../toolchains/MuslFlags.cmake")
    asciichat_musl_link_flags(_lws_exe _lws_shared CMAKE_C_STANDARD_LIBRARIES
                              _lws_cxx_libs)
    list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES CMAKE_C_STANDARD_LIBRARIES)
  endif()
  set(LWS_WITH_SHARED ${BUILD_SHARED_LIBS})
  set(LWS_WITH_STATIC ON)
  if(BUILD_SHARED_LIBS)
    set(LWS_WITH_STATIC OFF)
  endif()
  set(LWS_WITHOUT_TESTAPPS ON)
  set(DISABLE_WERROR ON)
  set(LWS_WITH_SSL ON)
  set(LWS_WITH_SCHANNEL OFF)
  set(LWS_WITH_MBEDTLS OFF)
  set(LWS_WITH_GNUTLS OFF)
  set(LWS_WITH_LIBEV OFF)
  set(LWS_WITH_LIBUV OFF)
  set(LWS_WITH_LIBEVENT OFF)
  set(LWS_WITH_GLIB OFF)
  set(LWS_WITH_SYSTEMD OFF)
  set(LWS_WITH_LIBCAP OFF)
  set(LWS_WITH_JOSE OFF)
  set(LWS_WITH_GENCRYPTO OFF)
  set(LWS_WITH_HTTP3 OFF)
  set(LWS_ROLE_QUIC OFF)
  set(LWS_WITHOUT_EXTENSIONS OFF)
  set(LWS_WITH_ZLIB ON)
  set(LWS_WITH_BUNDLED_ZLIB OFF)
  # libwebsockets' CMake uses the legacy singular variable when it links
  # its target.  pkg-config may populate only ZLIB_LIBRARIES, while a prior
  # FindZLIB probe can leave ZLIB_LIBRARY cached as NOTFOUND.
  if(DEFINED ZLIB_LIBRARIES AND NOT ZLIB_LIBRARIES STREQUAL "")
    if(NOT DEFINED ZLIB_LIBRARY OR ZLIB_LIBRARY MATCHES "-NOTFOUND$")
      set(ZLIB_LIBRARY "${ZLIB_LIBRARIES}" CACHE STRING "zlib libraries" FORCE)
    endif()
  endif()
  set(LWS_WITH_SOCKS5 OFF)
  set(LWS_WITHOUT_DAEMONIZE ON)
  set(LWS_WITH_SPAWN OFF)
  set(LWS_IPV6 ON)
  set(_lws_patch
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/patches/patch-libwebsockets-cmake.cmake"
  )
  file(SHA256 "${_lws_patch}" LWS_CACHE_PATCH_ID)
  dependency_cache_declare(
    libwebsockets
    BINARY_DIR
    "${DEPENDENCY_CACHE_BUILD_DIR}/libwebsockets"
    URL
    https://github.com/warmcat/libwebsockets/archive/4cb71af648294663ebd38550ccf47b29adec7974.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP
    TRUE
    PATCH_COMMAND
    "${CMAKE_COMMAND}"
    "-DLWS_SOURCE_DIR=<SOURCE_DIR>"
    -P
    "${_lws_patch}")
  fetchcontent_getproperties(libwebsockets)
  if(NOT libwebsockets_POPULATED)
    cmake_policy(PUSH)
    if(POLICY CMP0169)
      cmake_policy(SET CMP0169 OLD)
    endif()
    dependency_cache_populate(libwebsockets)
    cmake_policy(POP)
  endif()
  if(FETCHCONTENT_SOURCE_DIR_LIBWEBSOCKETS)
    set(LWS_SOURCE_DIR "${libwebsockets_SOURCE_DIR}")
    include("${_lws_patch}")
  endif()
  set(_lws_cached FALSE)
  if(TARGET zlib)
    get_target_property(LWS_CACHE_ZLIB_LIBRARY zlib ASCIICHAT_PROVIDER_LIBRARY)
    get_target_property(LWS_CACHE_ZLIB_INCLUDE zlib
                        INTERFACE_INCLUDE_DIRECTORIES)
    if(NOT LWS_CACHE_ZLIB_LIBRARY OR NOT LWS_CACHE_ZLIB_INCLUDE)
      # System providers do not publish the source-built provider metadata.
      # Resolve their concrete library and headers for the independent child.
      find_package(ZLIB QUIET)
      if(ZLIB_FOUND)
        set(LWS_CACHE_ZLIB_INCLUDE "${ZLIB_INCLUDE_DIRS}")
        if(CMAKE_BUILD_TYPE STREQUAL "Debug" AND ZLIB_LIBRARY_DEBUG)
          set(LWS_CACHE_ZLIB_LIBRARY "${ZLIB_LIBRARY_DEBUG}")
        elseif(ZLIB_LIBRARY_RELEASE)
          set(LWS_CACHE_ZLIB_LIBRARY "${ZLIB_LIBRARY_RELEASE}")
        else()
          set(LWS_CACHE_ZLIB_LIBRARY "${ZLIB_LIBRARIES}")
        endif()
      endif()
    endif()
    if(LWS_CACHE_ZLIB_LIBRARY AND LWS_CACHE_ZLIB_INCLUDE)
      include(
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../utils/CachedChildLibrary.cmake")
      set(LWS_CACHE_SHARED "${BUILD_SHARED_LIBS}")
      set(LWS_CACHE_CROSS "${USE_MUSL}")
      if(PLATFORM_IOS)
        set(LWS_CACHE_CROSS TRUE)
      endif()
      set(ASCIICHAT_CACHED_LIBRARY_SHARED "${BUILD_SHARED_LIBS}")
      if(BUILD_SHARED_LIBS)
        set(_lws_target websockets_shared)
      else()
        set(_lws_target websockets)
      endif()
      asciichat_cached_child_library(
        libwebsockets
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/libwebsockets"
        "${libwebsockets_SOURCE_DIR}"
        LIBWEBSOCKETS_SOURCE_DIR
        ${_lws_target}
        ${_lws_target}
        websockets
        _lws_child_binary)
      unset(ASCIICHAT_CACHED_LIBRARY_SHARED)
      set(libwebsockets_BINARY_DIR "${_lws_child_binary}/upstream")
      file(MAKE_DIRECTORY "${libwebsockets_BINARY_DIR}")
      find_package(Threads REQUIRED)
      target_link_libraries(
        ${_lws_target}
        INTERFACE
          zlib OpenSSL::SSL OpenSSL::Crypto Threads::Threads ${CMAKE_DL_LIBS})
      if(UNIX AND NOT APPLE)
        target_link_libraries(${_lws_target} INTERFACE m)
      elseif(APPLE)
        target_link_libraries(
          ${_lws_target}
          INTERFACE "-framework CoreFoundation" "-framework SystemConfiguration"
        )
      elseif(WIN32)
        target_link_libraries(
          ${_lws_target}
          INTERFACE ws2_32 userenv psapi iphlpapi crypt32)
      endif()
      add_dependencies(libwebsockets-build zlib)
      if(TARGET openssl-build)
        add_dependencies(libwebsockets-build openssl-build)
      endif()
      set(_lws_cached TRUE)
    endif()
  endif()
  if(NOT _lws_cached)
    add_subdirectory(
      "${libwebsockets_SOURCE_DIR}" "${libwebsockets_BINARY_DIR}"
      EXCLUDE_FROM_ALL)
  endif()
  # An OpenSSL package prefix can also contain installed copies of libraries
  # being built here. Keep those external headers after the selected sources.
  foreach(_target websockets websockets_shared)
    if(TARGET ${_target})
      if(TARGET openssl-build AND NOT _lws_cached)
        # The upstream build uses OpenSSL paths directly. Its compile steps
        # must wait for the external project to install the staged headers.
        add_dependencies(${_target} openssl-build)
      endif()
      foreach(_include IN LISTS OPENSSL_INCLUDE_DIR OPENSSL_INCLUDE_DIRS)
        if(NOT _lws_cached)
          target_include_directories(
            ${_target}
            SYSTEM
            PUBLIC "$<BUILD_INTERFACE:${_include}>")
          target_compile_definitions(
            ${_target}
            PRIVATE
              LWS_HAVE_HMAC_CTX_new=1 LWS_HAVE_EVP_MD_CTX_free=1
              LWS_HAVE_ECDSA_SIG_set0=1 LWS_HAVE_BN_bn2binpad=1
              LWS_HAVE_RSA_SET0_KEY=1 LWS_HAVE_EVP_PKEY_GET_BN_PARAM=1)
        endif()
      endforeach()
    endif()
  endforeach()
  if(NOT TARGET libwebsockets)
    add_library(libwebsockets INTERFACE)
    if(BUILD_SHARED_LIBS)
      target_link_libraries(libwebsockets INTERFACE websockets_shared)
    else()
      target_link_libraries(libwebsockets INTERFACE websockets)
    endif()
    target_include_directories(
      libwebsockets
      INTERFACE
        "${libwebsockets_SOURCE_DIR}/include" "${libwebsockets_BINARY_DIR}")
  endif()
  if(TARGET project-options)
    target_include_directories(
      project-options
      INTERFACE "${libwebsockets_BINARY_DIR}")
  endif()
endfunction()
asciichat_build_libwebsockets()
if(TARGET project-options)
  target_compile_definitions(project-options INTERFACE HAVE_LIBWEBSOCKETS=1)
endif()
