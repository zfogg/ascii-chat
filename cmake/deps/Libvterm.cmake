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
    if(EMSCRIPTEN OR WIN32 OR USE_MUSL)
      include(
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../utils/CachedChildLibrary.cmake")
      if(EMSCRIPTEN)
        set(ASCIICHAT_CACHED_LIBRARY_SHARED OFF)
      else()
        set(ASCIICHAT_CACHED_LIBRARY_SHARED "${BUILD_SHARED_LIBS}")
      endif()
      if(USE_MUSL)
        file(SHA256 "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../scripts/GenerateVtermEncoding.cmake"
             LIBVTERM_GENERATOR_ID)
      endif()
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
      elseif(USE_MUSL)
        if(ASCIICHAT_CACHED_LIBRARY_SHARED)
          install(FILES "$<TARGET_FILE:asciichat-vterm>"
                  DESTINATION lib COMPONENT Runtime)
          install(FILES "$<TARGET_FILE:asciichat-vterm>"
                  DESTINATION lib COMPONENT Development)
        else()
          install(FILES "$<TARGET_FILE:asciichat-vterm>"
                  DESTINATION lib COMPONENT Development)
        endif()
      endif()
      return()
    endif()
    set(_vterm_binary "${DEPENDENCY_CACHE_BUILD_DIR}/libvterm")
    file(MAKE_DIRECTORY "${_vterm_binary}/encoding")
    file(GLOB _tables CONFIGURE_DEPENDS "${_vterm_source}/src/encoding/*.tbl")
    set(_generated)
    foreach(_table IN LISTS _tables)
      get_filename_component(_name "${_table}" NAME_WE)
      set(_output "${_vterm_binary}/encoding/${_name}.inc")
      add_custom_command(
        OUTPUT "${_output}"
        COMMAND
          "${CMAKE_COMMAND}"
          "-DPERL=${PERL_EXECUTABLE}"
          "-DGENERATOR=${_vterm_source}/tbl2inc_c.pl"
          "-DINPUT=${_table}"
          "-DOUTPUT=${_output}"
          -P
          "${CMAKE_CURRENT_LIST_DIR}/../scripts/GenerateVtermEncoding.cmake"
        DEPENDS
          "${_table}" "${_vterm_source}/tbl2inc_c.pl"
          "${CMAKE_CURRENT_LIST_DIR}/../scripts/GenerateVtermEncoding.cmake"
        VERBATIM)
      list(APPEND _generated "${_output}")
    endforeach()
    file(GLOB _sources CONFIGURE_DEPENDS "${_vterm_source}/src/*.c")
    # Compile encoding.c beside the generated tables, even with an old source
    # cache.
    list(REMOVE_ITEM _sources "${_vterm_source}/src/encoding.c")
    configure_file(
      "${_vterm_source}/src/encoding.c" "${_vterm_binary}/encoding.c"
      COPYONLY)
    add_library(asciichat-vterm ${_sources} "${_vterm_binary}/encoding.c"
                ${_generated})
    target_include_directories(
      asciichat-vterm
      PUBLIC "${_vterm_source}/include"
      PRIVATE "${_vterm_source}/src" "${_vterm_binary}")
    if(WIN32)
      # Upstream uses the portable C string APIs, not Microsoft's secure CRT
      # variants.
      target_compile_definitions(
        asciichat-vterm
        PRIVATE _CRT_SECURE_NO_WARNINGS)
    endif()
    if(EMSCRIPTEN)
      target_compile_options(asciichat-vterm PRIVATE -msimd128)
    endif()
    if(USE_MUSL)
      # Clang needs an explicit target and its libc header-isolation flag;
      # musl-gcc already selects the target and uses GCC's -nostdinc.
      if(CMAKE_C_COMPILER_ID STREQUAL "Clang"
         OR CMAKE_C_COMPILER MATCHES "(^|[/\\\\])clang(\\.exe)?$")
        target_compile_options(
          asciichat-vterm
          PRIVATE -nostdlibinc "${ASCIICHAT_MUSL_TARGET_FLAG}")
      endif()
      target_include_directories(
        asciichat-vterm
        SYSTEM
        PRIVATE "${MUSL_INCLUDE_DIR}" "${KERNEL_HEADERS_DIR}")
    endif()
    set_target_properties(
      asciichat-vterm
      PROPERTIES C_STANDARD 99 POSITION_INDEPENDENT_CODE ON)

  endfunction()
  asciichat_build_vterm()
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(_asciichat_vterm REQUIRED IMPORTED_TARGET vterm)
  add_library(asciichat-vterm INTERFACE)
  target_link_libraries(asciichat-vterm INTERFACE PkgConfig::_asciichat_vterm)
endif()
