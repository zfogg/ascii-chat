# ICU common/data supply UTS #46 IDNA. Never use host libraries in cross builds.
include_guard(GLOBAL)
add_library(asciichat-icu INTERFACE)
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
    asciichat-icu-data
    icu-idna-data
    _icu_data_child_binary)
  target_link_libraries(asciichat-icu INTERFACE asciichat-icu-data)
  target_compile_options(asciichat-icu INTERFACE -sUSE_ICU=1)
  target_link_options(asciichat-icu INTERFACE -sUSE_ICU=1)
elseif(USE_MUSL OR PLATFORM_IOS)
  include(ExternalProject)
  include(${CMAKE_CURRENT_LIST_DIR}/../toolchains/MuslFlags.cmake)
  include(${CMAKE_CURRENT_LIST_DIR}/../utils/HostTools.cmake)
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
    asciichat-icu-host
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
  if(USE_MUSL)
    asciichat_musl_compile_flags(_icu_cflags _icu_cxxflags)
    set(_icu_cc "${CMAKE_C_COMPILER}")
    set(_icu_cxx "${CMAKE_CXX_COMPILER}")
    if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
      string(APPEND _icu_cc " ${ASCIICHAT_MUSL_TARGET_FLAG}")
      string(APPEND _icu_cxx " ${ASCIICHAT_MUSL_TARGET_FLAG}")
    else()
      # Keep ICU on GCC's native C++ ABI. The GCC driver supplies its
      # matching libstdc++ headers; the musl C include path is already
      # isolated by the shared musl flags.
      set(_icu_cxx "${CMAKE_CXX_COMPILER}")
    endif()
    set(_icu_host "${MUSL_TARGET}")
    set(_icu_ldflags
        "-fuse-ld=lld -static-pie -nostdlib -L${MUSL_LIBDIR} ${MUSL_LIBDIR}/rcrt1.o ${MUSL_LIBDIR}/crti.o"
    )
    if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
      string(APPEND _icu_ldflags " -nostdlib++")
    endif()
    if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
      set(_icu_libs
          "${MUSL_LIBSTDCPP_PATH} ${MUSL_LIBSUPCXX_PATH} ${ALPINE_LIBUNWIND_STATIC} ${MUSL_LIBGCC_PATH} -lc -lm ${MUSL_LIBDIR}/crtn.o"
      )
    else()
      set(_icu_libs
          "${ALPINE_LIBCXX_STATIC} ${ALPINE_LIBCXXABI_STATIC} ${ALPINE_LIBUNWIND_STATIC} ${MUSL_COMPILER_RT_PATH} -lc -lm ${MUSL_LIBDIR}/crtn.o"
      )
    endif()
    # Cross compilation cannot execute ICU's wchar_t probe on the target;
    # musl defines wchar_t as a four-byte type.
    set(_icu_cache_variables ac_cv_sizeof_wchar_t=4 ac_cv_type_wchar_t=yes)
    get_filename_component(
      _icu_libcxx_libdir "${ALPINE_LIBCXX_STATIC}"
      DIRECTORY)
    set(_icu_libcxx_include "${_icu_libcxx_libdir}/../include/c++/v1")
    if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
      string(
        APPEND _icu_cxxflags
        " -nostdinc++ -isystem ${_icu_libcxx_include} -isystem ${MUSL_INCLUDE_DIR}"
      )
    endif()
  else()
    set(_icu_cc "${CMAKE_C_COMPILER}")
    set(_icu_cxx "${CMAKE_CXX_COMPILER}")
    set(_icu_host "${CMAKE_OSX_ARCHITECTURES}-apple-darwin")
    set(_icu_cflags
        "${CMAKE_C_FLAGS} -isysroot ${CMAKE_OSX_SYSROOT} -arch ${CMAKE_OSX_ARCHITECTURES}"
    )
    set(_icu_cxxflags
        "${CMAKE_CXX_FLAGS} -isysroot ${CMAKE_OSX_SYSROOT} -arch ${CMAKE_OSX_ARCHITECTURES}"
    )
    set(_icu_cxx_wrapper "${CMAKE_BINARY_DIR}/icu-ios-host-aware-cxx.sh")
set(_icu_cc_wrapper "${CMAKE_BINARY_DIR}/icu-ios-host-aware-cc.sh")
    configure_file(
      "${CMAKE_CURRENT_LIST_DIR}/../scripts/icu-ios-host-aware-cxx.sh"
      "${_icu_cxx_wrapper}" COPYONLY)
configure_file(
"${CMAKE_CURRENT_LIST_DIR}/../scripts/icu-ios-host-aware-cc.sh"
"${_icu_cc_wrapper}" COPYONLY)
    file(CHMOD "${_icu_cxx_wrapper}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
file(CHMOD "${_icu_cc_wrapper}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
  endif()
  file(MAKE_DIRECTORY "${_icu_prefix}/include")
  externalproject_add(
    asciichat-icu-cross
    SOURCE_DIR "${_icu_source}"
    DOWNLOAD_COMMAND ""
    BINARY_DIR "${_icu_cache}/build"
    PREFIX "${_icu_cache}/cross"
    CONFIGURE_COMMAND
      ${CMAKE_COMMAND}
      -E
      env
      "CC=${_icu_cc}"
      "CXX=${_icu_cxx}"
      "ASCIICHAT_ICU_TARGET_CXX=${CMAKE_CXX_COMPILER}"
      "ASCIICHAT_ICU_HOST_CXX=${_icu_host_cxx}"
      "CFLAGS=${_icu_cflags}"
      "CXXFLAGS=${_icu_cxxflags}"
      "LDFLAGS=${_icu_ldflags}"
      "LIBS=${_icu_libs}"
      ${_icu_cache_variables}
      <SOURCE_DIR>/source/configure
      ${_icu_options}
      --host=${_icu_host}
      --with-cross-build=${_icu_host_build}
      --prefix=${_icu_prefix}
    BUILD_COMMAND
      ${CMAKE_COMMAND} -E env
      "ASCIICHAT_ICU_TARGET_CXX=${CMAKE_CXX_COMPILER}"
      "ASCIICHAT_ICU_HOST_CXX=${_icu_host_cxx}"
"ASCIICHAT_ICU_TARGET_CC=${CMAKE_C_COMPILER}"
"ASCIICHAT_ICU_HOST_CC=${_icu_host_cc}"
"ASCIICHAT_ICU_HOST_LIBDIR=${_icu_host_build}/lib"
"ASCIICHAT_ICU_HOST_STUBDIR=${_icu_host_build}/stubdata"
${_icu_make} CC=${_icu_cc_wrapper} CXX=${_icu_cxx_wrapper} -j8
    INSTALL_COMMAND ${_icu_make} install
    INSTALL_BYPRODUCTS
      "${_icu_prefix}/lib/libicuuc.a" "${_icu_prefix}/lib/libicudata.a"
    DEPENDS asciichat-icu-host
    LOG_CONFIGURE TRUE
    LOG_BUILD TRUE
    LOG_INSTALL TRUE
    LOG_OUTPUT_ON_FAILURE TRUE)
  add_dependencies(asciichat-icu asciichat-icu-cross)
  target_include_directories(asciichat-icu INTERFACE "${_icu_prefix}/include")
  target_compile_definitions(asciichat-icu INTERFACE U_STATIC_IMPLEMENTATION)
  target_link_libraries(
    asciichat-icu
    INTERFACE "${_icu_prefix}/lib/libicuuc.a" "${_icu_prefix}/lib/libicudata.a")
elseif(UNIX AND NOT APPLE)
  # pkg-config supplies the distro's multiarch library directories even when
  # a newer Clang target is not recognized by CMake's architecture lookup.
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(ASCIICHAT_ICU REQUIRED IMPORTED_TARGET icu-uc>=60)
  set(ICU_VERSION "${ASCIICHAT_ICU_VERSION}")
  target_link_libraries(asciichat-icu INTERFACE PkgConfig::ASCIICHAT_ICU)
elseif(WIN32)
  # The staged vcpkg ICU config can leave imported locations pointing at a
  # different installation. Publish stable imported targets from this
  # build's include/lib prefix instead.
  find_path(
    _asciichat_icu_include
    NAMES unicode/utypes.h
    PATHS "${VCPKG_INCLUDE_PATH}"
    REQUIRED)
  find_library(_asciichat_icu_uc NAMES icuuc PATHS "${VCPKG_LIB_PATH}" REQUIRED)
  find_library(
    _asciichat_icu_data
    NAMES icudt
    PATHS "${VCPKG_LIB_PATH}"
    REQUIRED)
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
  target_include_directories(
    asciichat-icu
    INTERFACE "${_asciichat_icu_include}")
  target_link_libraries(asciichat-icu INTERFACE ICU::uc ICU::data)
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
    target_compile_definitions(asciichat-icu INTERFACE U_STATIC_IMPLEMENTATION)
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
  target_link_libraries(asciichat-icu INTERFACE ICU::uc ICU::data)
endif()
