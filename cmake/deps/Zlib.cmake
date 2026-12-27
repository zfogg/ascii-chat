# Required zlib dependency. Discovery state stays function-local; consumers
# use only zlib and its compatibility aliases.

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
      https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz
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
    if(NOT TARGET zlib)
      add_library(zlib INTERFACE)
      target_link_libraries(zlib INTERFACE "${_zlib_target}")
    endif()
    target_include_directories(zlib INTERFACE "${_zlib_public}")
    if(BUILD_SHARED_LIBS AND WIN32)
      get_target_property(_provider_library "${_zlib_target}" IMPORTED_IMPLIB)
    else()
      get_target_property(_provider_library "${_zlib_target}" IMPORTED_LOCATION)
    endif()
    set_property(
      TARGET zlib
      PROPERTY ASCIICHAT_PROVIDER_LIBRARY "${_provider_library}")
    set_property(
      TARGET zlib
      PROPERTY ASCIICHAT_PROVIDER_INCLUDE "${_zlib_public}")
  else()
    set(_provider_library "")
    set(_provider_include "")
    find_package(ZLIB QUIET PATHS "${VCPKG_LIB_PATH}/.." NO_DEFAULT_PATH)
    if(TARGET ZLIB::ZLIB)
      set(_provider ZLIB::ZLIB)
      set(_provider_include "${ZLIB_INCLUDE_DIRS}")
      if(CMAKE_BUILD_TYPE STREQUAL "Debug" AND ZLIB_LIBRARY_DEBUG)
        set(_provider_library "${ZLIB_LIBRARY_DEBUG}")
      elseif(ZLIB_LIBRARY_RELEASE)
        set(_provider_library "${ZLIB_LIBRARY_RELEASE}")
      elseif(ZLIB_LIBRARIES)
        set(_provider_library "${ZLIB_LIBRARIES}")
      endif()
    endif()

    if(NOT _provider)
      find_package(
        ZLIB
        QUIET
        CONFIG
        PATHS "${VCPKG_LIB_PATH}/.." NO_DEFAULT_PATH)
      if(TARGET ZLIB::ZLIB)
        set(_provider ZLIB::ZLIB)
        get_target_property(_provider_include ZLIB::ZLIB
                            INTERFACE_INCLUDE_DIRECTORIES)
        if(NOT _provider_include)
          set(_provider_include "")
        endif()
        get_target_property(_provider_library ZLIB::ZLIB IMPORTED_LOCATION)
        if(NOT _provider_library)
          get_target_property(_provider_library ZLIB::ZLIB
                              IMPORTED_LOCATION_RELEASE)
        endif()
        if(NOT _provider_library)
          set(_provider_library "")
        endif()
      endif()
    endif()

    if(NOT _provider)
      find_package(PkgConfig QUIET)
      if(PKG_CONFIG_FOUND)
        pkg_check_modules(_asciichat_zlib IMPORTED_TARGET REQUIRED zlib)
        set(_provider PkgConfig::_asciichat_zlib)
        if(_asciichat_zlib_LINK_LIBRARIES)
          list(GET _asciichat_zlib_LINK_LIBRARIES 0 _provider_library)
        endif()
        if(_asciichat_zlib_INCLUDE_DIRS)
          set(_provider_include "${_asciichat_zlib_INCLUDE_DIRS}")
        elseif(_asciichat_zlib_INCLUDEDIR
               AND EXISTS "${_asciichat_zlib_INCLUDEDIR}/zlib.h")
          set(_provider_include "${_asciichat_zlib_INCLUDEDIR}")
        endif()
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
      add_library(zlib-provider UNKNOWN IMPORTED)
      set_target_properties(
        zlib-provider
        PROPERTIES
          IMPORTED_LOCATION "${_zlib_library}" INTERFACE_INCLUDE_DIRECTORIES
          "${_zlib_include}")
      set(_provider zlib-provider)
      set(_provider_library "${_zlib_library}")
      set(_provider_include "${_zlib_include}")
    endif()

    if(NOT _provider)
      message(FATAL_ERROR "zlib is required but no target provider was found")
    endif()

    add_library(zlib INTERFACE)
    target_link_libraries(zlib INTERFACE "${_provider}")
    if(_provider_library)
      set_property(
        TARGET zlib
        PROPERTY ASCIICHAT_PROVIDER_LIBRARY "${_provider_library}")
    endif()
    if(_provider_include)
      set_property(
        TARGET zlib
        PROPERTY ASCIICHAT_PROVIDER_INCLUDE "${_provider_include}")
    endif()
  endif()

  if(NOT TARGET ZLIB::ZLIB)
    add_library(ZLIB::ZLIB ALIAS zlib)
  endif()
  if(NOT TARGET ZLIB::zlib)
    add_library(ZLIB::zlib ALIAS zlib)
  endif()
  message(STATUS "${BoldGreen}✓${ColorReset} zlib configured through zlib")
endfunction()

asciichat_configure_zlib()
