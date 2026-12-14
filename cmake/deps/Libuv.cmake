# Native network I/O uses epoll, kqueue or IOCP through libuv. Browser
# transports
# own their event loops and do not link this native dependency.
function(configure_libuv)
  # The selected provider is a target property, not a sticky cache result.
  # Clear stale pkg-config selections so Homebrew's libuv cannot survive a
  # reconfigure after the distro library becomes available.
  unset(ASCIICHAT_LIBUV_TARGET)
  unset(ASCIICHAT_LIBUV_TARGET CACHE)
  if(EMSCRIPTEN)
    return()
  endif()

  if(WIN32)
    if(NOT USE_VCPKG)
      message(
        FATAL_ERROR
          "Windows builds require the restored vcpkg libuv package; "
          "enable USE_VCPKG and restore the selected triplet in the dependency cache"
      )
    endif()
    find_package(libuv CONFIG REQUIRED)
    if(BUILD_SHARED_LIBS AND TARGET libuv::uv)
      set(ASCIICHAT_LIBUV_TARGET libuv::uv)
    elseif(TARGET libuv::uv_a)
      set(ASCIICHAT_LIBUV_TARGET libuv::uv_a)
    else()
      # Older/restored vcpkg packages may not export CMake targets.
      # Preserve the direct-import fallback used by master.
      find_path(
        ASCIICHAT_LIBUV_INCLUDE_DIR
        NAMES uv.h
        PATHS "${VCPKG_INCLUDE_PATH}" PATH_SUFFIXES uv
        REQUIRED)
      if(BUILD_SHARED_LIBS)
        find_library(
          ASCIICHAT_LIBUV_LIBRARY
          NAMES uv
          PATHS "${VCPKG_LIB_PATH}"
          REQUIRED)
      else()
        find_library(
          ASCIICHAT_LIBUV_LIBRARY
          NAMES uv_a uv
          PATHS "${VCPKG_LIB_PATH}"
          REQUIRED)
      endif()
      add_library(asciichat-libuv UNKNOWN IMPORTED GLOBAL)
      set_target_properties(
        asciichat-libuv
        PROPERTIES
          IMPORTED_LOCATION "${ASCIICHAT_LIBUV_LIBRARY}"
          INTERFACE_INCLUDE_DIRECTORIES "${ASCIICHAT_LIBUV_INCLUDE_DIR}"
          INTERFACE_LINK_LIBRARIES userenv)
      set(ASCIICHAT_LIBUV_TARGET asciichat-libuv)
    endif()
  elseif(PLATFORM_IOS)
    include(FetchContent)
    set(LIBUV_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(LIBUV_BUILD_BENCH OFF CACHE BOOL "" FORCE)
    set(LIBUV_BUILD_SHARED OFF CACHE BOOL "" FORCE)
    dependency_cache_declare(
      asciichat_libuv
      BINARY_DIR
      "${DEPENDENCY_CACHE_BUILD_DIR}/libuv-ios"
      EXCLUDE_FROM_ALL
      GIT_REPOSITORY
      https://github.com/libuv/libuv.git
      GIT_TAG
      v1.53.0
      GIT_SHALLOW
      TRUE)
    fetchcontent_makeavailable(asciichat_libuv)
    if(NOT TARGET uv_a)
      message(FATAL_ERROR "iOS libuv source build did not provide uv_a")
    endif()
    set(ASCIICHAT_LIBUV_TARGET uv_a)
  elseif(USE_MUSL)
    include(FetchContent)
    set(LIBUV_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(LIBUV_BUILD_BENCH OFF CACHE BOOL "" FORCE)
    # libuv selects its shared/static target from this option, not from
    # BUILD_SHARED_LIBS.  Force the musl provider to expose uv_a even when
    # a prior native configure left LIBUV_BUILD_SHARED cached as ON.
    set(LIBUV_BUILD_SHARED OFF CACHE BOOL "" FORCE)
    set(_libuv_patch "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/patches/patch-libuv-musl.cmake")
    dependency_cache_declare(
      libuv
      BINARY_DIR
      "${DEPENDENCY_CACHE_BUILD_DIR}/libuv"
      EXCLUDE_FROM_ALL
      GIT_REPOSITORY
      https://github.com/libuv/libuv.git
      GIT_TAG
      v1.51.0
      GIT_SHALLOW
      TRUE
      PATCH_COMMAND "${CMAKE_COMMAND}" "-DLIBUV_SOURCE_DIR=<SOURCE_DIR>"
      -P "${_libuv_patch}")
    dependency_cache_populate(libuv)
    if(FETCHCONTENT_SOURCE_DIR_LIBUV)
      set(LIBUV_SOURCE_DIR "${libuv_SOURCE_DIR}")
      include("${_libuv_patch}")
    endif()
    include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../utils/CachedChildLibrary.cmake")
    set(LIBUV_MUSL_INCLUDE_DIR "${MUSL_INCLUDE_DIR}")
    set(LIBUV_KERNEL_HEADERS_DIR "${KERNEL_HEADERS_DIR}")
    set(LIBUV_CLANG_ISOLATE OFF)
    if(CMAKE_C_COMPILER_ID MATCHES "Clang"
       OR CMAKE_C_COMPILER MATCHES "(^|[/\\\\])clang(\\.exe)?$")
      set(LIBUV_CLANG_ISOLATE ON)
    endif()
    asciichat_cached_child_library(
      libuv "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/libuv" "${libuv_SOURCE_DIR}"
      LIBUV_SOURCE_DIR uv_a uv_a uv _libuv_child_binary)
    target_include_directories(uv_a INTERFACE "${libuv_SOURCE_DIR}/include")
    foreach(_libuv_include IN ITEMS "${MUSL_INCLUDE_DIR}" "${KERNEL_HEADERS_DIR}")
      if(_libuv_include)
        target_include_directories(uv_a SYSTEM INTERFACE "${_libuv_include}")
      endif()
    endforeach()
    find_package(Threads REQUIRED)
    target_link_libraries(uv_a INTERFACE Threads::Threads ${CMAKE_DL_LIBS} rt m)
    set(ASCIICHAT_LIBUV_TARGET uv_a)
  else()
    # Prefer the distro libuv on Linux.  Homebrew can be earlier in
    # PKG_CONFIG_PATH and may provide a shared object built against a
    # newer glibc than the host; that is not a valid system dependency.
    if(UNIX AND NOT APPLE)
      unset(_asciichat_libuv_include CACHE)
      unset(_asciichat_libuv_library CACHE)
      find_path(
        _asciichat_libuv_include
        NAMES uv.h
        PATHS /usr/include /usr/local/include NO_DEFAULT_PATH)
      if(BUILD_SHARED_LIBS)
        find_library(
          _asciichat_libuv_library
          NAMES uv
          PATHS
            /usr/lib/${CMAKE_LIBRARY_ARCHITECTURE} /usr/lib/x86_64-linux-gnu
            /usr/lib /usr/local/lib NO_DEFAULT_PATH)
      else()
        find_library(
          _asciichat_libuv_library
          NAMES uv_a uv
          PATHS
            /usr/lib/${CMAKE_LIBRARY_ARCHITECTURE} /usr/lib/x86_64-linux-gnu
            /usr/lib /usr/local/lib NO_DEFAULT_PATH)
      endif()
      if(_asciichat_libuv_include AND _asciichat_libuv_library)
        add_library(asciichat-libuv UNKNOWN IMPORTED GLOBAL)
        set_target_properties(
          asciichat-libuv
          PROPERTIES
            IMPORTED_LOCATION "${_asciichat_libuv_library}"
            INTERFACE_INCLUDE_DIRECTORIES "${_asciichat_libuv_include}"
            INTERFACE_LINK_LIBRARIES "dl;pthread")
        set(ASCIICHAT_LIBUV_TARGET asciichat-libuv)
      endif()
    endif()
    if(NOT ASCIICHAT_LIBUV_TARGET)
      find_package(PkgConfig REQUIRED)
      pkg_check_modules(ASCIICHAT_LIBUV REQUIRED IMPORTED_TARGET libuv)
      # glibc development builds also produce a shared library; distro libuv
      # archives are not necessarily PIC. Linux static releases use musl above.
      if(NOT APPLE OR BUILD_SHARED_LIBS)
        set(ASCIICHAT_LIBUV_TARGET PkgConfig::ASCIICHAT_LIBUV)
      else()
        find_library(
          ASCIICHAT_LIBUV_STATIC_ARCHIVE
          NAMES libuv.a
          HINTS ${ASCIICHAT_LIBUV_LIBRARY_DIRS}
          REQUIRED)
        set(_libuv_system_libraries ${ASCIICHAT_LIBUV_STATIC_LIBRARIES})
        list(REMOVE_ITEM _libuv_system_libraries uv)
        add_library(asciichat-libuv-static STATIC IMPORTED)
        set_target_properties(
          asciichat-libuv-static
          PROPERTIES
            IMPORTED_LOCATION
            "${ASCIICHAT_LIBUV_STATIC_ARCHIVE}"
            INTERFACE_INCLUDE_DIRECTORIES
            "${ASCIICHAT_LIBUV_INCLUDE_DIRS}"
            INTERFACE_COMPILE_OPTIONS
            "${ASCIICHAT_LIBUV_STATIC_CFLAGS_OTHER}"
            INTERFACE_LINK_LIBRARIES
            "${_libuv_system_libraries}")
        set(ASCIICHAT_LIBUV_TARGET asciichat-libuv-static)
      endif()
    endif()
  endif()

  if(NOT ASCIICHAT_LIBUV_TARGET)
    message(FATAL_ERROR "libuv configuration did not produce a link target")
  endif()

  # Export one stable target.  Provider-specific targets and discovery
  # variables stay private to this module.
  if(NOT TARGET asciichat-libuv)
    add_library(asciichat-libuv INTERFACE)
    target_link_libraries(asciichat-libuv INTERFACE "${ASCIICHAT_LIBUV_TARGET}")
  endif()
  if(NOT TARGET asciichat::libuv)
    add_library(asciichat::libuv ALIAS asciichat-libuv)
  endif()
endfunction()

configure_libuv()
