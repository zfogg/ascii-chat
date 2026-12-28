# ICU common/data supply UTS #46 IDNA. Never use host libraries in cross builds.
include_guard(GLOBAL)
add_library(icu INTERFACE)
if(EMSCRIPTEN)
  # The Emscripten port omits data. Stage just its version-matched IDNA
  # resource.
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  set_property(
    DIRECTORY
    APPEND
    PROPERTY
      CMAKE_CONFIGURE_DEPENDS
      "${CMAKE_CURRENT_LIST_DIR}/../scripts/icu_idna_data.py")
  execute_process(
    COMMAND "${CMAKE_C_COMPILER}" -sUSE_ICU=1 --cflags OUTPUT_QUIET
    COMMAND_ERROR_IS_FATAL ANY)
  get_filename_component(_icu_emscripten_dir "${CMAKE_C_COMPILER}" DIRECTORY)
  execute_process(
    COMMAND
      "${Python3_EXECUTABLE}" -c
      "import sys; sys.path.insert(0, sys.argv[1]); from tools import config; print(config.PORTS)"
      "${_icu_emscripten_dir}"
    OUTPUT_VARIABLE _icu_ports OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY)
  file(GLOB _icu_packages "${_icu_ports}/icu/icu/source/data/in/icudt*l.dat")
  list(LENGTH _icu_packages _icu_package_count)
  if(NOT _icu_package_count EQUAL 1)
    message(
      FATAL_ERROR "Expected one Emscripten ICU data package in ${_icu_ports}")
  endif()
  list(GET _icu_packages 0 _icu_package)
  file(SHA256 "${_icu_package}" _icu_package_hash)
  file(SHA256 "${CMAKE_CURRENT_LIST_DIR}/../scripts/icu_idna_data.py"
       _icu_generator_hash)
  string(
    SHA256 _icu_data_identity "${_icu_package_hash}|${_icu_generator_hash}")
  string(SUBSTRING "${_icu_data_identity}" 0 20 _icu_data_identity)
  set(_icu_data_source "${DEPENDENCY_CACHE_SRC_DIR}/icu/${_icu_data_identity}")
  file(MAKE_DIRECTORY "${_icu_data_source}")
  set(_icu_data_c "${_icu_data_source}/icu_idna_data.c")
  file(LOCK "${_icu_data_source}/.idna.lock" GUARD PROCESS TIMEOUT 300)
  execute_process(
    COMMAND
      "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_LIST_DIR}/../scripts/icu_idna_data.py" --emscripten
      "${_icu_emscripten_dir}" --output "${_icu_data_c}"
    COMMAND_ERROR_IS_FATAL ANY)
  file(LOCK "${_icu_data_source}/.idna.lock" RELEASE)
  include("${CMAKE_CURRENT_LIST_DIR}/../utils/CachedChildLibrary.cmake")
  asciichat_cached_child_library(
    icu
    "${CMAKE_CURRENT_LIST_DIR}/icu-data"
    "${_icu_data_source}"
    ICU_DATA_SOURCE_DIR
    icu-data
    icu-data
    icu-idna-data
    _icu_data_child_binary)
  target_link_libraries(icu INTERFACE icu-data)
  target_compile_options(icu INTERFACE -sUSE_ICU=1)
  target_link_options(icu INTERFACE -sUSE_ICU=1)
elseif(USE_MUSL OR PLATFORM_IOS)
  include(ExternalProject)
  include(${CMAKE_CURRENT_LIST_DIR}/../utils/HostTools.cmake)
  include("${CMAKE_CURRENT_LIST_DIR}/../utils/ExternalDep.cmake")
  find_program(_icu_make NAMES gmake make REQUIRED)
  asciichat_host_toolchain(_icu_host_cc _icu_host_cxx _icu_host_cache)
  set(_icu_cache "${DEPENDENCY_CACHE_BUILD_DIR}/icu")
  set(_icu_source "${DEPENDENCY_CACHE_SRC_DIR}/icu")
  set(_icu_host_build "${_icu_cache}/host-build")
  set(_icu_prefix "${_icu_cache}/installed")
  set(_icu_options
      --enable-static
      --disable-shared
      --disable-tests
      --disable-samples
      --disable-extras
      --disable-icuio
      --with-data-packaging=static)
  externalproject_add(
    icu-host
    URL
      https://github.com/unicode-org/icu/releases/download/release-78.3/icu4c-78.3-sources.tgz
    URL_HASH
      SHA512=04A49455E1489030C520A4BFD2664FA2171E7938D08F2ACDBBCB1FDA976639FD8B1F0704F2EEC89BA59A7B6D118CEAAB6EC5A096E40D9085A0895D91CE225245
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_DIR "${_icu_source}"
    BINARY_DIR "${_icu_host_build}"
    PREFIX "${_icu_cache}/host"
    CONFIGURE_COMMAND
      ${CMAKE_COMMAND}
      -E
      env
      "CC=${_icu_host_cc}"
      "CXX=${_icu_host_cxx}"
      "CFLAGS="
      "CXXFLAGS="
      "LDFLAGS="
      "LIBS="
      <SOURCE_DIR>/source/configure
      ${_icu_options}
    BUILD_COMMAND ${_icu_make} -j8
    INSTALL_COMMAND ""
    LOG_CONFIGURE TRUE
    LOG_BUILD TRUE
    LOG_OUTPUT_ON_FAILURE TRUE)
  set(_icu_extra_env)
  if(USE_MUSL)
    # Cross compilation cannot execute ICU's wchar_t probe on the target;
    # musl defines wchar_t as a four-byte type.
    set(_icu_extra_env EXTRA_ENV ac_cv_sizeof_wchar_t=4 ac_cv_type_wchar_t=yes)
  endif()
  asciichat_external_autotools_project(
    icu
    LANGUAGE
    CXX
    NO_DEFAULT_AUTOTOOLS_ARGS
    SOURCE_DIR
    "${_icu_source}"
    PREFIX
    "${_icu_prefix}"
    CONFIGURE_SCRIPT
    "<SOURCE_DIR>/source/configure"
    MAKE_PROGRAM
    "${_icu_make}"
    ${_icu_extra_env}
    CONFIGURE_ARGS
    ${_icu_options}
    "<HOST>"
    "--with-cross-build=${_icu_host_build}"
    "--prefix=<PREFIX>"
    BUILD_COMMAND
    "${_icu_make}"
    -j8
    INSTALL_COMMAND
    "${_icu_make}"
    install
    DEPENDS
    icu-host
    ARCHIVES
    libicuuc.a
    libicudata.a
    READY_FILES
    include/unicode/utypes.h)
  add_dependencies(icu icu-build)
  target_include_directories(icu INTERFACE "${_icu_prefix}/include")
  target_compile_definitions(icu INTERFACE U_STATIC_IMPLEMENTATION)
  target_link_libraries(
    icu
    INTERFACE "${_icu_prefix}/lib/libicuuc.a" "${_icu_prefix}/lib/libicudata.a")
elseif(UNIX AND NOT APPLE)
  # pkg-config supplies the distro's multiarch library directories even when
  # a newer Clang target is not recognized by CMake's architecture lookup.
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(ASCIICHAT_ICU REQUIRED IMPORTED_TARGET icu-uc>=60)
  set(ICU_VERSION "${ASCIICHAT_ICU_VERSION}")
  target_link_libraries(icu INTERFACE PkgConfig::ASCIICHAT_ICU)
elseif(WIN32)
  # The staged vcpkg ICU config can leave imported locations pointing at a
  # different installation. Publish stable imported targets from this
  # build's include/lib prefix instead.
  find_path(
    _asciichat_icu_include
    NAMES unicode/utypes.h
    PATHS "${VCPKG_INCLUDE_PATH}" NO_DEFAULT_PATH
    REQUIRED)
  set(_asciichat_icu_use_debug OFF)
  if(
    CMAKE_BUILD_TYPE
    MATCHES
    "^(Debug|Dev)$"
    AND
    CMAKE_MSVC_RUNTIME_LIBRARY
    MATCHES
    "Debug"
    AND
    IS_DIRECTORY
    "${VCPKG_DEBUG_LIB_PATH}")
    set(_asciichat_icu_use_debug ON)
  endif()
  if(_asciichat_icu_use_debug)
    find_library(
      _asciichat_icu_uc
      NAMES icuucd icuuc
      PATHS "${VCPKG_DEBUG_LIB_PATH}" "${VCPKG_LIB_PATH}" NO_DEFAULT_PATH
      REQUIRED)
    find_library(
      _asciichat_icu_data
      NAMES icudtd icudt
      PATHS "${VCPKG_DEBUG_LIB_PATH}" "${VCPKG_LIB_PATH}" NO_DEFAULT_PATH
      REQUIRED)
  else()
    find_library(
      _asciichat_icu_uc
      NAMES icuuc
      PATHS "${VCPKG_LIB_PATH}" NO_DEFAULT_PATH
      REQUIRED)
    find_library(
      _asciichat_icu_data
      NAMES icudt
      PATHS "${VCPKG_LIB_PATH}" NO_DEFAULT_PATH
      REQUIRED)
  endif()
  if(NOT TARGET ICU::uc)
    add_library(ICU::uc UNKNOWN IMPORTED GLOBAL)
    set_target_properties(
      ICU::uc
      PROPERTIES
        IMPORTED_LOCATION "${_asciichat_icu_uc}" INTERFACE_INCLUDE_DIRECTORIES
        "${_asciichat_icu_include}")
  endif()
  if(NOT TARGET ICU::data)
    add_library(ICU::data UNKNOWN IMPORTED GLOBAL)
    set_target_properties(
      ICU::data
      PROPERTIES
        IMPORTED_LOCATION "${_asciichat_icu_data}" INTERFACE_INCLUDE_DIRECTORIES
        "${_asciichat_icu_include}")
  endif()
  set(ICU_VERSION "78.1")
  if(
    NOT
    _asciichat_icu_use_debug
    AND
    CMAKE_BUILD_TYPE
    MATCHES
    "^(Debug|Dev)$"
    AND
    NOT
    VCPKG_TARGET_TRIPLET
    MATCHES
    "-static")
    string(REGEX MATCH "^[0-9]+" _icu_major "${ICU_VERSION}")
    get_filename_component(_icu_libdir "${_asciichat_icu_uc}" DIRECTORY)
    get_filename_component(_icu_installed "${_icu_libdir}" DIRECTORY)
    set(_icu_runtime_dlls "")
    foreach(_icu_dll "icuuc${_icu_major}.dll" "icudt${_icu_major}.dll")
      if(EXISTS "${_icu_installed}/bin/${_icu_dll}")
        list(APPEND _icu_runtime_dlls "${_icu_installed}/bin/${_icu_dll}")
      endif()
    endforeach()
    set(ASCIICHAT_ICU_RUNTIME_DLLS "${_icu_runtime_dlls}"
        CACHE INTERNAL "ICU runtime DLLs matching the active Windows CRT" FORCE)
  else()
    set(ASCIICHAT_ICU_RUNTIME_DLLS ""
        CACHE INTERNAL "ICU runtime DLLs matching the active Windows CRT" FORCE)
  endif()
  target_include_directories(icu INTERFACE "${_asciichat_icu_include}")
  target_link_libraries(icu INTERFACE ICU::uc ICU::data)
else()
  if(APPLE AND HOMEBREW_PREFIX)
    list(PREPEND CMAKE_PREFIX_PATH "${HOMEBREW_PREFIX}/opt/icu4c")
  endif()
  if(APPLE AND NOT BUILD_SHARED_LIBS)
    set(_icu_saved_suffixes "${CMAKE_FIND_LIBRARY_SUFFIXES}")
    set(CMAKE_FIND_LIBRARY_SUFFIXES .a)
  endif()
  find_package(ICU 60 REQUIRED COMPONENTS uc data)
  if(DEFINED _icu_saved_suffixes)
    set(CMAKE_FIND_LIBRARY_SUFFIXES "${_icu_saved_suffixes}")
    target_compile_definitions(icu INTERFACE U_STATIC_IMPLEMENTATION)
  endif()
  # Match CompilerDetection.cmake: Windows ASan uses the release DLL CRT.
  # ICU's C API does not exchange C++ objects or CRT-owned allocations here.
  if(
    WIN32
    AND
    CMAKE_BUILD_TYPE
    MATCHES
    "^(Debug|Dev)$"
    AND
    CMAKE_MSVC_RUNTIME_LIBRARY
    STREQUAL
    "MultiThreadedDLL"
    AND
    NOT
    VCPKG_TARGET_TRIPLET
    MATCHES
    "-static")
    set_property(TARGET ICU::uc PROPERTY MAP_IMPORTED_CONFIG_DEBUG Release)
    set_property(TARGET ICU::data PROPERTY MAP_IMPORTED_CONFIG_DEBUG Release)
    set_property(TARGET ICU::uc PROPERTY MAP_IMPORTED_CONFIG_DEV Release)
    set_property(TARGET ICU::data PROPERTY MAP_IMPORTED_CONFIG_DEV Release)
    string(REGEX MATCH "^[0-9]+" _icu_major "${ICU_VERSION}")
    get_filename_component(_icu_libdir "${ICU_UC_LIBRARY_RELEASE}" DIRECTORY)
    get_filename_component(_icu_installed "${_icu_libdir}" DIRECTORY)
    set(ASCIICHAT_ICU_RUNTIME_DLLS
        "${_icu_installed}/bin/icuuc${_icu_major}.dll"
        "${_icu_installed}/bin/icudt${_icu_major}.dll")
  endif()
  target_link_libraries(icu INTERFACE ICU::uc ICU::data)
endif()
