# Compatibility finder for vendored projects that call find_package(ZLIB).
# The application itself consumes zlib; these values are only the
# standard FindZLIB result expected by third-party CMake code.
if(TARGET zlib)
  get_target_property(_asciichat_zlib_provider zlib INTERFACE_LINK_LIBRARIES)
  if(
    _asciichat_zlib_provider AND NOT _asciichat_zlib_provider STREQUAL
    "_asciichat_zlib_provider-NOTFOUND")
    list(GET _asciichat_zlib_provider 0 _asciichat_zlib_provider)
    if(TARGET "${_asciichat_zlib_provider}")
      get_target_property(_asciichat_zlib_type "${_asciichat_zlib_provider}"
                          TYPE)
      if(_asciichat_zlib_type STREQUAL "INTERFACE_LIBRARY")
        get_target_property(_asciichat_zlib_links "${_asciichat_zlib_provider}"
                            INTERFACE_LINK_LIBRARIES)
        set(ZLIB_LIBRARY "${_asciichat_zlib_links}")
        set(ZLIB_LIBRARIES "${_asciichat_zlib_links}")
      else()
        # Avoid exporting a dependency on the parent project's target.
        set(ZLIB_LIBRARY "$<TARGET_FILE:${_asciichat_zlib_provider}>")
        set(ZLIB_LIBRARIES "$<TARGET_FILE:${_asciichat_zlib_provider}>")
      endif()
    else()
      set(ZLIB_LIBRARY "${_asciichat_zlib_provider}")
      set(ZLIB_LIBRARIES "${_asciichat_zlib_provider}")
    endif()
  else()
    set(ZLIB_LIBRARY zlib)
    set(ZLIB_LIBRARIES zlib)
  endif()
  get_target_property(_asciichat_zlib_includes zlib
                      INTERFACE_INCLUDE_DIRECTORIES)
  if(NOT _asciichat_zlib_includes)
    get_target_property(
      _asciichat_zlib_includes zlib ASCIICHAT_PROVIDER_INCLUDE)
  endif()
  if(NOT _asciichat_zlib_includes
     AND _asciichat_zlib_provider AND TARGET "${_asciichat_zlib_provider}")
    get_target_property(_asciichat_zlib_includes "${_asciichat_zlib_provider}"
                        INTERFACE_INCLUDE_DIRECTORIES)
  endif()
  if(NOT _asciichat_zlib_includes
     AND NOT CMAKE_CROSSCOMPILING AND NOT USE_MUSL AND NOT PLATFORM_IOS)
    find_path(_asciichat_zlib_fallback_include NAMES zlib.h)
    if(_asciichat_zlib_fallback_include)
      set(_asciichat_zlib_includes "${_asciichat_zlib_fallback_include}")
    endif()
  endif()
  if(NOT _asciichat_zlib_includes)
    set(_asciichat_zlib_includes "")
  endif()
  set(ZLIB_INCLUDE_DIRS "${_asciichat_zlib_includes}")
  set(ZLIB_INCLUDE_DIR "${_asciichat_zlib_includes}")
  if(ZLIB_LIBRARY AND ZLIB_INCLUDE_DIR)
    set(ZLIB_FOUND TRUE)
    set(ZLIB_VERSION_STRING 1.3.1)
    set(ZLIB_VERSION 1.3.1)
  else()
    set(ZLIB_FOUND FALSE)
  endif()
else()
  include("${CMAKE_ROOT}/Modules/FindZLIB.cmake")
endif()
