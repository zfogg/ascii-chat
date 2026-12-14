# Upstream libvterm is Make-based; use a small target wrapper and tracked
# generators.
if(PLATFORM_IOS AND NOT BUILD_EXECUTABLES)
  return()
endif()
include(${CMAKE_CURRENT_LIST_DIR}/../utils/SourceDependency.cmake)
if(
  EMSCRIPTEN
  OR
  WIN32
  OR
  USE_MUSL
  OR
  PLATFORM_IOS
  OR
  ASCIICHAT_BUILD_DEPS_FROM_SOURCE
  OR
  (APPLE AND CMAKE_BUILD_TYPE STREQUAL "Release" AND NOT BUILD_SHARED_LIBS))
  function(asciichat_build_vterm)
    asciichat_dependency_defaults()
    dependency_cache_declare(
      libvterm
      GIT_REPOSITORY
      https://github.com/neovim/libvterm.git
      GIT_TAG
      v0.3.3
      GIT_SHALLOW
      TRUE)
    find_package(Perl REQUIRED)
    set(_asciichat_parent_fetchcontent_updates_disconnected
        ${FETCHCONTENT_UPDATES_DISCONNECTED})
    set(FETCHCONTENT_UPDATES_DISCONNECTED ON)
    dependency_cache_makeavailable(libvterm)
    set(FETCHCONTENT_UPDATES_DISCONNECTED
        ${_asciichat_parent_fetchcontent_updates_disconnected})
    unset(_asciichat_parent_fetchcontent_updates_disconnected)
    set(_vterm_source "${libvterm_SOURCE_DIR}")
    include(
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../utils/CachedChildLibrary.cmake")
    if(EMSCRIPTEN)
      set(ASCIICHAT_CACHED_LIBRARY_SHARED OFF)
    else()
      set(ASCIICHAT_CACHED_LIBRARY_SHARED "${BUILD_SHARED_LIBS}")
    endif()
    file(
      SHA256
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../scripts/GenerateVtermEncoding.cmake"
      LIBVTERM_GENERATOR_ID)
    asciichat_cached_child_library(
      libvterm
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/libvterm"
      "${_vterm_source}"
      LIBVTERM_SOURCE_DIR
      vterm
      asciichat-vterm
      vterm
      _vterm_child_binary)
    target_include_directories(
      asciichat-vterm
      INTERFACE "${_vterm_source}/include")
    if(WIN32 AND NOT EMSCRIPTEN AND ASCIICHAT_CACHED_LIBRARY_SHARED)
      install(
        FILES "$<TARGET_FILE:asciichat-vterm>"
        DESTINATION bin
        COMPONENT Runtime)
    elseif(NOT EMSCRIPTEN)
      if(ASCIICHAT_CACHED_LIBRARY_SHARED)
        install(
          FILES "$<TARGET_FILE:asciichat-vterm>"
          DESTINATION lib
          COMPONENT Runtime)
        install(
          FILES "$<TARGET_FILE:asciichat-vterm>"
          DESTINATION lib
          COMPONENT Development)
      else()
        install(
          FILES "$<TARGET_FILE:asciichat-vterm>"
          DESTINATION lib
          COMPONENT Development)
      endif()
    endif()

  endfunction()
  asciichat_build_vterm()
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(_asciichat_vterm REQUIRED IMPORTED_TARGET vterm)
  add_library(asciichat-vterm INTERFACE)
  target_link_libraries(asciichat-vterm INTERFACE PkgConfig::_asciichat_vterm)
endif()
