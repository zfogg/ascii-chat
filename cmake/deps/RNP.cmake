include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/../utils/SourceDependency.cmake")

function(asciichat_configure_rnp)
  asciichat_dependency_defaults()
  if(NOT DEFINED BUILD_STATIC_LIBS)
    if(BUILD_SHARED_LIBS)
      set(BUILD_STATIC_LIBS OFF)
    else()
      set(BUILD_STATIC_LIBS ON)
    endif()
  endif()
  if(NOT BUILD_SHARED_LIBS AND NOT BUILD_STATIC_LIBS)
    message(
      FATAL_ERROR "OpenPGP requires BUILD_SHARED_LIBS or BUILD_STATIC_LIBS")
  endif()
  set(BUILD_APPS OFF)
  set(SYSTEM_LIBSEXPP OFF)

  set(_export_patch
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../patches/EmbeddedDependencyExport.cmake"
  )
  file(SHA256 "${_export_patch}" _export_patch_hash)
  asciichat_fetchcontent_declare(
    asciichat_json_c
    URL
    https://s3.amazonaws.com/json-c_releases/releases/json-c-0.18.tar.gz
    URL_HASH
    SHA256=876ab046479166b869afc6896d288183bbc0e5843f141200c677b3e8dfb11724
    PATCH_COMMAND
    ${CMAKE_COMMAND}
    "-DEMBEDDED_CMAKE_FILE=<SOURCE_DIR>/CMakeLists.txt"
    "-DEXPORT_PATCH_HASH=${_export_patch_hash}"
    -P
    "${_export_patch}"
    EXCLUDE_FROM_ALL)
  # Retain json-c diagnostics without letting newer compiler warnings fail
  # the build of the pinned dependency.
  block()
    set(DISABLE_WERROR ON)
    # Clang's GNU frontend can target the MSVC ABI without setting CMake's
    # MSVC variable. json-c uses the pointer-sized Windows SSIZE_T in that ABI.
    if(WIN32 AND CMAKE_C_COMPILER_TARGET MATCHES "-windows-msvc")
      set(HAVE_SIZEOF_SSIZE_T TRUE)
      set(SIZEOF_SSIZE_T "${CMAKE_SIZEOF_VOID_P}")
    endif()
    # These json-c probes can run as static-library checks without linking.
    # Only ELF targets can use the resulting shared-library linker flags.
    if(NOT CMAKE_EXECUTABLE_FORMAT STREQUAL "ELF")
      set(BSYMBOLIC_WORKS FALSE)
      set(VERSION_SCRIPT_WORKS FALSE)
    elseif(APPLE)
      # The static try-compile probe accepts flags the Mach-O linker rejects.
      set(BSYMBOLIC_WORKS FALSE)
      set(VERSION_SCRIPT_WORKS FALSE)
    endif()
    fetchcontent_makeavailable(asciichat_json_c)
  endblock()
  add_library(JSON-C::JSON-C ALIAS json-c)
  if(WIN32 AND TARGET json-c-static)
    set_target_properties(json-c-static PROPERTIES OUTPUT_NAME json-c-static)
  endif()

  if(NOT TARGET ZLIB::ZLIB)
    add_library(ZLIB::ZLIB ALIAS asciichat-zlib)
  endif()

  # RNP also derives HAVE_ZLIB_H/HAVE_BZLIB_H from these variables. The
  # parent dependency wrappers keep find_package results function-local.
  set(ZLIB_FOUND TRUE)
  if(TARGET BZip2::BZip2)
    set(BZIP2_FOUND TRUE)
  endif()

  set(CRYPTO_BACKEND openssl)
  set(ENABLE_DOC OFF)
  set(ENABLE_BLOWFISH OFF)
  set(ENABLE_CAST5 OFF)
  set(ENABLE_IDEA OFF)
  set(ENABLE_SM2 OFF)
  set(ENABLE_TWOFISH OFF)
  set(ENABLE_RIPEMD160 OFF)
  set(ENABLE_BRAINPOOL ON)
  # Use the OpenSSL already selected by ascii-chat. RNP's upstream feature
  # discovery invokes a nested compiler and runs its output on the build host.
  # That cannot inspect a staged OpenSSL or run a cross-compiled program.
  if(NOT OPENSSL_VERSION VERSION_GREATER_EQUAL "3.0.0")
    set(OPENSSL_VERSION "${ASCIICHAT_OPENSSL_SOURCE_VERSION}")
  endif()
  set(_patch "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../patches/RNPProviders.cmake")
  file(SHA256 "${_patch}" _patch_hash)
  asciichat_fetchcontent_declare(
    asciichat_rnp
    URL
    https://github.com/rnpgp/rnp/releases/download/v0.18.1/rnp-v0.18.1.tar.gz
    URL_HASH
    SHA256=423c8e32e1e591462f759adf8441b1c44bca96d9f5daff13b82e81a79f18ecfd
    PATCH_COMMAND
    ${CMAKE_COMMAND}
    "-DRNP_SOURCE_DIR=<SOURCE_DIR>"
    "-DRNP_PATCH_HASH=${_patch_hash}"
    -P
    "${_patch}"
    COMMAND
    ${CMAKE_COMMAND}
    "-DEMBEDDED_CMAKE_FILE=<SOURCE_DIR>/src/lib/CMakeLists.txt"
    "-DEXPORT_PATCH_HASH=${_export_patch_hash}"
    -P
    "${_export_patch}"
    EXCLUDE_FROM_ALL)
  fetchcontent_makeavailable(asciichat_rnp)
  if(USE_MUSL AND TARGET BZip2::BZip2)
    # RNP compiles its compression support in an object target. That target
    # needs the headers and build order from the staged musl BZip2 provider.
    target_link_libraries(librnp-obj PRIVATE BZip2::BZip2)
  endif()
  if(MSVC OR CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC")
    # RNP uses the wide-character dirent interfaces for G10 on Windows.
    asciichat_fetchcontent_declare(
      asciichat_rnp_dirent
      URL
      https://codeload.github.com/tronkko/dirent/tar.gz/refs/tags/1.26
      URL_HASH
      SHA256=a91662ee5243d2dae5aee7ed8527f95097afda517cc5cc7ca2699648a74a419c
      SOURCE_SUBDIR
      header-only)
    fetchcontent_makeavailable(asciichat_rnp_dirent)
    foreach(_target IN ITEMS rnp-common librnp-obj)
      target_include_directories(
        ${_target}
        SYSTEM
        PRIVATE "${asciichat_rnp_dirent_SOURCE_DIR}/include")
    endforeach()
  endif()
  add_library(asciichat-rnp INTERFACE)
  target_link_libraries(asciichat-rnp INTERFACE librnp)
  if(NOT BUILD_SHARED_LIBS)
    target_compile_definitions(asciichat-rnp INTERFACE RNP_STATIC)
  elseif(BUILD_STATIC_LIBS)
    add_dependencies(asciichat-rnp librnp-static)
  endif()
  if(BUILD_SHARED_LIBS)
    install(
      TARGETS librnp json-c sexpp
      RUNTIME DESTINATION bin COMPONENT Runtime
      LIBRARY DESTINATION lib COMPONENT Runtime NAMELINK_SKIP)
    if(APPLE)
      set(_rnp_runtime_path "@loader_path")
    elseif(UNIX)
      set(_rnp_runtime_path "\$ORIGIN")
    endif()
    if(DEFINED _rnp_runtime_path)
      set_property(
        TARGET librnp
        APPEND
        PROPERTY INSTALL_RPATH "${_rnp_runtime_path}")
    endif()
  endif()
endfunction()

asciichat_configure_rnp()
