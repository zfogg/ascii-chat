# Required zlib dependency. Discovery state stays function-local; consumers
# use only asciichat-zlib and its compatibility aliases.

include(${CMAKE_CURRENT_LIST_DIR}/../utils/SourceDependency.cmake)

function(asciichat_configure_zlib)
  set(_provider "")

  if(PLATFORM_IOS OR USE_MUSL OR ASCIICHAT_BUILD_DEPS_FROM_SOURCE)
    set(ZLIB_BUILD_EXAMPLES OFF)
    dependency_cache_declare(
      zlib
      BINARY_DIR
      "${DEPENDENCY_CACHE_BUILD_DIR}/zlib"
      EXCLUDE_FROM_ALL
      URL
      https://zlib.net/fossils/zlib-1.3.1.tar.gz
      URL_HASH
      SHA256=9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23
      DOWNLOAD_EXTRACT_TIMESTAMP
      TRUE)
    fetchcontent_getproperties(zlib)
    if(NOT zlib_POPULATED)
      dependency_cache_populate(zlib)
    endif()
    include(
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../utils/CachedChildLibrary.cmake")
    set(ZLIB_CACHE_SHARED "${BUILD_SHARED_LIBS}")
    set(ASCIICHAT_CACHED_LIBRARY_SHARED "${BUILD_SHARED_LIBS}")
    if(BUILD_SHARED_LIBS)
      set(_zlib_target zlib)
    else()
      set(_zlib_target zlibstatic)
    endif()
    asciichat_cached_child_library(
      zlib
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/zlib"
      "${zlib_SOURCE_DIR}"
      ZLIB_SOURCE_DIR
      ${_zlib_target}
      ${_zlib_target}
      z
      _zlib_child_binary)
    unset(ASCIICHAT_CACHED_LIBRARY_SHARED)
    # zlib.h includes zconf.h relative to itself. Stage both public headers
    # together so consumers never accidentally pick the bundled host header.
    set(_zlib_public "${_zlib_child_binary}/public-headers")
    file(MAKE_DIRECTORY "${_zlib_public}")
    file(LOCK "${_zlib_child_binary}/.build.lock" GUARD FUNCTION TIMEOUT 1200)
    include(CheckIncludeFile)
    check_include_file(unistd.h ASCIICHAT_ZLIB_HAVE_UNISTD_H)
    set(Z_HAVE_UNISTD_H "${ASCIICHAT_ZLIB_HAVE_UNISTD_H}")
    configure_file(
      "${zlib_SOURCE_DIR}/zconf.h.cmakein" "${_zlib_public}/zconf.h"
      @ONLY)
    configure_file(
      "${zlib_SOURCE_DIR}/zlib.h" "${_zlib_public}/zlib.h"
      COPYONLY)
    if(BUILD_SHARED_LIBS AND WIN32)
      install(FILES "$<TARGET_FILE:zlib>" DESTINATION bin COMPONENT Runtime)
      install(
        FILES "$<TARGET_LINKER_FILE:zlib>"
        DESTINATION lib
        COMPONENT Development)
    elseif(BUILD_SHARED_LIBS)
      # Preserve the versioned library and its SONAME links together.
      if(APPLE)
        set(_zlib_install_pattern "libz*.dylib")
      else()
        set(_zlib_install_pattern "libz.so*")
      endif()
      install(
        DIRECTORY "${_zlib_child_binary}/lib/"
        DESTINATION lib
        COMPONENT Development
        FILES_MATCHING
        PATTERN "${_zlib_install_pattern}")
    else()
      install(
        FILES "$<TARGET_FILE:${_zlib_target}>"
        DESTINATION lib
        COMPONENT Development)
    endif()
    install(
      FILES "${_zlib_public}/zlib.h" "${_zlib_public}/zconf.h"
      DESTINATION include
      COMPONENT Development)
    if(BUILD_SHARED_LIBS)
      set(_provider zlib)
    else()
      set(_provider zlibstatic)
    endif()
    add_library(asciichat-zlib INTERFACE)
    target_link_libraries(asciichat-zlib INTERFACE "${_provider}")
    target_include_directories(asciichat-zlib INTERFACE "${_zlib_public}")
    if(BUILD_SHARED_LIBS)
      if(WIN32)
        get_target_property(_provider_library zlib IMPORTED_IMPLIB)
      else()
        get_target_property(_provider_library zlib IMPORTED_LOCATION)
      endif()
    else()
      get_target_property(_provider_library zlibstatic IMPORTED_LOCATION)
    endif()
    set_property(
      TARGET asciichat-zlib
      PROPERTY ASCIICHAT_PROVIDER_LIBRARY "${_provider_library}")
  else()
    find_package(ZLIB QUIET PATHS "${VCPKG_LIB_PATH}/.." NO_DEFAULT_PATH)
    if(TARGET ZLIB::ZLIB)
      set(_provider ZLIB::ZLIB)
    endif()

    if(NOT _provider)
      find_package(
        ZLIB
        QUIET
        CONFIG
        PATHS "${VCPKG_LIB_PATH}/.." NO_DEFAULT_PATH)
      if(TARGET ZLIB::ZLIB)
        set(_provider ZLIB::ZLIB)
      endif()
    endif()

    if(NOT _provider)
      find_package(PkgConfig QUIET)
      if(PKG_CONFIG_FOUND)
        pkg_check_modules(_asciichat_zlib IMPORTED_TARGET REQUIRED zlib)
        set(_provider PkgConfig::_asciichat_zlib)
      endif()
    endif()

    if(NOT _provider AND DEFINED VCPKG_INSTALLED_DIR AND VCPKG_TARGET_TRIPLET)
      set(_vcpkg_root "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}")
      find_library(
        _zlib_library
        NAMES zlib zlibd
        PATHS "${_vcpkg_root}/lib"
        REQUIRED)
      find_path(
        _zlib_include
        NAMES zlib.h
        PATHS "${_vcpkg_root}/include"
        REQUIRED)
      add_library(asciichat-zlib-provider UNKNOWN IMPORTED)
      set_target_properties(
        asciichat-zlib-provider
        PROPERTIES
          IMPORTED_LOCATION "${_zlib_library}" INTERFACE_INCLUDE_DIRECTORIES
          "${_zlib_include}")
      set(_provider asciichat-zlib-provider)
    endif()

    if(NOT _provider)
      message(FATAL_ERROR "zlib is required but no target provider was found")
    endif()

    add_library(asciichat-zlib INTERFACE)
    target_link_libraries(asciichat-zlib INTERFACE "${_provider}")
  endif()

  if(NOT TARGET ZLIB::ZLIB)
    add_library(ZLIB::ZLIB ALIAS asciichat-zlib)
  endif()
  if(NOT TARGET ZLIB::zlib)
    add_library(ZLIB::zlib ALIAS asciichat-zlib)
  endif()
  message(
    STATUS "${BoldGreen}✓${ColorReset} zlib configured through asciichat-zlib")
endfunction()

asciichat_configure_zlib()
