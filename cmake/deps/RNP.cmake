include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/../utils/SourceDependency.cmake")

function(asciichat_configure_rnp)
  asciichat_dependency_defaults()
  set(_export_patch
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../patches/EmbeddedDependencyExport.cmake"
  )
  file(SHA256 "${_export_patch}" _export_patch_hash)
  dependency_cache_declare(
    json-c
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
  set(_patch "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../patches/RNPProviders.cmake")
  file(SHA256 "${_patch}" _patch_hash)
  dependency_cache_declare(
    rnp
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
  if(MSVC OR CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC")
    dependency_cache_declare(
      dirent
      URL
      https://codeload.github.com/tronkko/dirent/tar.gz/refs/tags/1.26
      URL_HASH
      SHA256=a91662ee5243d2dae5aee7ed8527f95097afda517cc5cc7ca2699648a74a419c
      SOURCE_SUBDIR
      header-only)
  endif()
  if(NOT ASCIICHAT_RNP_CACHE_CHILD AND (NOT BUILD_SHARED_LIBS OR UNIX))
    dependency_cache_populate(json-c)
    dependency_cache_populate(rnp)
    if(MSVC OR CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC")
      dependency_cache_populate(dirent)
    endif()
    get_filename_component(
      _rnp_repo "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../.."
      ABSOLUTE)
    include("${_rnp_repo}/cmake/utils/CachedChildLibrary.cmake")
    # The child must use the same target zlib as its parent, including for
    # cross builds where finding a host installation would be incorrect.
    if(TARGET asciichat-zlib)
      get_target_property(_rnp_zlib_library asciichat-zlib
                          ASCIICHAT_PROVIDER_LIBRARY)
      get_target_property(_rnp_zlib_include asciichat-zlib
                          INTERFACE_INCLUDE_DIRECTORIES)
      if(_rnp_zlib_library AND _rnp_zlib_include)
        set(ZLIB_LIBRARY "${_rnp_zlib_library}")
        set(ZLIB_INCLUDE_DIR "${_rnp_zlib_include}")
      endif()
    endif()
    set(ASCIICHAT_CACHED_LIBRARY_SHARED "${BUILD_SHARED_LIBS}")
    if(BUILD_SHARED_LIBS)
      # The cached libraries are also installed together. Their runtime
      # search path must work after they leave the cache directory.
      set(CMAKE_BUILD_WITH_INSTALL_RPATH ON)
      if(APPLE)
        set(CMAKE_INSTALL_RPATH "@loader_path")
      else()
        set(CMAKE_INSTALL_RPATH "$ORIGIN")
      endif()
    endif()
    asciichat_cached_child_library(
      rnp
      "${_rnp_repo}/cmake/deps/rnp"
      "${_rnp_repo}"
      ASCIICHAT_RNP_REPO_ROOT
      rnp-cached-ready
      asciichat-rnp-cached
      rnp
      _rnp_child_binary
      json-c
      sexpp)
    foreach(_dependency IN ITEMS asciichat-zlib-build asciichat-bzip2-build
            asciichat-openssl-musl)
      if(TARGET ${_dependency})
        add_dependencies(asciichat-rnp-build ${_dependency})
      endif()
    endforeach()
    foreach(_library IN ITEMS json-c sexpp)
      if(BUILD_SHARED_LIBS)
        add_library(asciichat-rnp-${_library} SHARED IMPORTED GLOBAL)
        set(_rnp_dependency_path
            "${_rnp_child_binary}/lib/${CMAKE_SHARED_LIBRARY_PREFIX}${_library}${CMAKE_SHARED_LIBRARY_SUFFIX}"
        )
      else()
        add_library(asciichat-rnp-${_library} STATIC IMPORTED GLOBAL)
        set(_rnp_dependency_path
            "${_rnp_child_binary}/lib/${CMAKE_STATIC_LIBRARY_PREFIX}${_library}${CMAKE_STATIC_LIBRARY_SUFFIX}"
        )
      endif()
      set_target_properties(
        asciichat-rnp-${_library}
        PROPERTIES IMPORTED_LOCATION "${_rnp_dependency_path}")
      add_dependencies(asciichat-rnp-${_library} asciichat-rnp-build)
    endforeach()
    set_target_properties(
      asciichat-rnp-cached
      PROPERTIES IMPORTED_LINK_INTERFACE_LANGUAGES CXX)
    target_include_directories(
      asciichat-rnp-cached
      INTERFACE "${_rnp_child_binary}/interface")
    if(NOT BUILD_SHARED_LIBS)
      target_compile_definitions(asciichat-rnp-cached INTERFACE RNP_STATIC)
    endif()
    target_link_libraries(
      asciichat-rnp-cached
      INTERFACE
        asciichat-rnp-json-c asciichat-rnp-sexpp OpenSSL::Crypto ZLIB::ZLIB
        ${CMAKE_DL_LIBS})
    if(TARGET BZip2::BZip2)
      target_link_libraries(asciichat-rnp-cached INTERFACE BZip2::BZip2)
    endif()
    add_library(asciichat-rnp INTERFACE)
    target_link_libraries(asciichat-rnp INTERFACE asciichat-rnp-cached)
    if(BUILD_SHARED_LIBS)
      install(
        DIRECTORY "${_rnp_child_binary}/lib/"
        DESTINATION lib
        COMPONENT Runtime
        FILES_MATCHING
        PATTERN "*.so*"
        PATTERN "*.dylib")
    endif()
    return()
  endif()
  if(WIN32 AND BUILD_SHARED_LIBS AND NOT ASCIICHAT_RNP_CACHE_CHILD)
    # The child builds these dependencies later, but packaging needs their
    # license texts during the parent configure.
    dependency_cache_populate(json-c)
    dependency_cache_populate(rnp)
    if(MSVC OR CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC")
      dependency_cache_populate(dirent)
    endif()
    get_filename_component(
      _rnp_repo "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../.."
      ABSOLUTE)
    include("${_rnp_repo}/cmake/utils/CachedChildLibrary.cmake")
    set(ASCIICHAT_CACHED_LIBRARY_SHARED ON)
    asciichat_cached_child_library(
      rnp
      "${_rnp_repo}/cmake/deps/rnp"
      "${_rnp_repo}"
      ASCIICHAT_RNP_REPO_ROOT
      rnp-cached-ready
      asciichat-rnp-cached
      rnp
      _rnp_child_binary
      json-c
      sexpp)
    add_library(asciichat-rnp-json-c SHARED IMPORTED GLOBAL)
    set_target_properties(
      asciichat-rnp-json-c
      PROPERTIES
        IMPORTED_LOCATION
        "${_rnp_child_binary}/bin/json-c${CMAKE_SHARED_LIBRARY_SUFFIX}"
        IMPORTED_IMPLIB
        "${_rnp_child_binary}/lib/${CMAKE_IMPORT_LIBRARY_PREFIX}json-c${CMAKE_IMPORT_LIBRARY_SUFFIX}"
    )
    add_dependencies(asciichat-rnp-json-c asciichat-rnp-build)
    add_library(asciichat-rnp-sexpp SHARED IMPORTED GLOBAL)
    set_target_properties(
      asciichat-rnp-sexpp
      PROPERTIES
        IMPORTED_LOCATION
        "${_rnp_child_binary}/bin/sexpp${CMAKE_SHARED_LIBRARY_SUFFIX}"
        IMPORTED_IMPLIB
        "${_rnp_child_binary}/lib/${CMAKE_IMPORT_LIBRARY_PREFIX}sexpp${CMAKE_IMPORT_LIBRARY_SUFFIX}"
    )
    add_dependencies(asciichat-rnp-sexpp asciichat-rnp-build)
    target_include_directories(
      asciichat-rnp-cached
      INTERFACE "${_rnp_child_binary}/interface")
    add_library(asciichat-rnp INTERFACE)
    target_link_libraries(asciichat-rnp INTERFACE asciichat-rnp-cached)
    install(
      FILES "$<TARGET_FILE:asciichat-rnp-cached>"
      "$<TARGET_FILE:asciichat-rnp-json-c>" "$<TARGET_FILE:asciichat-rnp-sexpp>"
      DESTINATION bin
      COMPONENT Runtime)
    return()
  endif()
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
    dependency_cache_makeavailable(json-c)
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
  dependency_cache_makeavailable(rnp)
  if(USE_MUSL AND TARGET BZip2::BZip2)
    # RNP compiles its compression support in an object target. That target
    # needs the headers and build order from the staged musl BZip2 provider.
    target_link_libraries(librnp-obj PRIVATE BZip2::BZip2)
  endif()
  if(MSVC OR CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC")
    # RNP uses the wide-character dirent interfaces for G10 on Windows.
    dependency_cache_makeavailable(dirent)
    foreach(_target IN ITEMS rnp-common librnp-obj)
      target_include_directories(
        ${_target}
        SYSTEM
        PRIVATE "${dirent_SOURCE_DIR}/include")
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
