# =============================================================================
# Gotel / OTLP-C telemetry dependency
# =============================================================================

include_guard(GLOBAL)
include(${CMAKE_CURRENT_LIST_DIR}/../utils/SourceDependency.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/../utils/CachedSource.cmake)

if(EMSCRIPTEN)
  return()
endif()

if(ASCIICHAT_GOTEL_REPO_ROOT)
  set(_asciichat_gotel_repo "${ASCIICHAT_GOTEL_REPO_ROOT}")
else()
  set(_asciichat_gotel_repo "${CMAKE_SOURCE_DIR}")
endif()
asciichat_cached_source_copy(
  _asciichat_gotel_source "${_asciichat_gotel_repo}/deps/ascii-chat-deps/gotel"
  gotel)
set(_asciichat_sequel_revision 27a13152f69de7ac004e1485c85669f88be5160e)
string(SUBSTRING "${_asciichat_sequel_revision}" 0 12
       _asciichat_sequel_revision_short)

# Keep telemetry and its generated OTLP/Sequel build graph in one persistent
# child project when its providers can be passed to a standalone build.
set(_asciichat_cached_gotel FALSE)
if(
  (WIN32 AND USE_VCPKG OR
   CMAKE_SYSTEM_NAME STREQUAL "Linux" OR PLATFORM_IOS)
  AND
  NOT
  ASCIICHAT_GOTEL_CACHE_CHILD
  AND
  TARGET
  sqlite3
  AND
  TARGET
  utf8proc
  AND
  TARGET
  pcre2)
  get_target_property(_gotel_sqlite_imported sqlite3 IMPORTED)
endif()
if(_gotel_sqlite_imported)
  get_target_property(GOTEL_PCRE2_INCLUDES pcre2 INTERFACE_INCLUDE_DIRECTORIES)
  get_target_property(GOTEL_PCRE2_LIBRARY pcre2 INTERFACE_LINK_LIBRARIES)
  if(TARGET "${GOTEL_PCRE2_LIBRARY}")
    if(WIN32)
      get_target_property(_gotel_pcre2_location "${GOTEL_PCRE2_LIBRARY}"
                          IMPORTED_IMPLIB)
    endif()
    if(NOT _gotel_pcre2_location OR _gotel_pcre2_location MATCHES "-NOTFOUND$")
      get_target_property(_gotel_pcre2_location "${GOTEL_PCRE2_LIBRARY}"
                          IMPORTED_LOCATION)
    endif()
    if(NOT _gotel_pcre2_location OR _gotel_pcre2_location MATCHES "-NOTFOUND$")
      get_target_property(_gotel_pcre2_location "${GOTEL_PCRE2_LIBRARY}"
                          INTERFACE_LINK_LIBRARIES)
    endif()
    if(_gotel_pcre2_location AND NOT _gotel_pcre2_location MATCHES "-NOTFOUND$")
      set(GOTEL_PCRE2_LIBRARY "${_gotel_pcre2_location}")
    endif()
  endif()
  get_target_property(GOTEL_SQLITE_INCLUDES sqlite3
                      INTERFACE_INCLUDE_DIRECTORIES)
  get_target_property(GOTEL_SQLITE_RUNTIME sqlite3 IMPORTED_LOCATION)
  get_target_property(GOTEL_SQLITE_LIBRARY sqlite3 IMPORTED_IMPLIB)
  if(NOT WIN32 OR NOT BUILD_SHARED_LIBS)
    set(GOTEL_SQLITE_LIBRARY "${GOTEL_SQLITE_RUNTIME}")
  endif()
  get_target_property(GOTEL_UTF8PROC_INCLUDES utf8proc
                      INTERFACE_INCLUDE_DIRECTORIES)
  get_target_property(GOTEL_UTF8PROC_LIBRARY utf8proc IMPORTED_LOCATION)
  if(WIN32)
    set(GOTEL_NGHTTP2_INCLUDES
        "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include")
    set(_nghttp2_dirs "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/lib")
    if(VCPKG_BUILD_TYPE STREQUAL "debug")
      list(PREPEND _nghttp2_dirs
           "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/debug/lib")
    endif()
    find_library(
      GOTEL_NGHTTP2_LIBRARY
      NAMES nghttp2 nghttp2d NAMES_PER_DIR
      PATHS ${_nghttp2_dirs} NO_DEFAULT_PATH
      NO_CACHE)
    set(_asciichat_gotel_nghttp2_library "${GOTEL_NGHTTP2_LIBRARY}")
  endif()
  set(_asciichat_cached_gotel TRUE)
  foreach(
    _input
    IN
    ITEMS
    GOTEL_PCRE2_INCLUDES
    GOTEL_PCRE2_LIBRARY
    GOTEL_SQLITE_INCLUDES
    GOTEL_SQLITE_RUNTIME
    GOTEL_SQLITE_LIBRARY
    GOTEL_UTF8PROC_INCLUDES
    GOTEL_UTF8PROC_LIBRARY)
    if(NOT ${_input} OR NOT IS_ABSOLUTE "${${_input}}")
      set(_asciichat_cached_gotel FALSE)
    endif()
  endforeach()
  if(
    WIN32 AND
    (NOT GOTEL_NGHTTP2_LIBRARY OR NOT EXISTS "${GOTEL_NGHTTP2_INCLUDES}/nghttp2/nghttp2.h")
  )
    set(_asciichat_cached_gotel FALSE)
  endif()
endif()
if(_asciichat_cached_gotel)
  message(STATUS "Using cached Gotel build")
  include("${CMAKE_CURRENT_LIST_DIR}/../utils/CachedChildLibrary.cmake")
  file(SHA256 "${CMAKE_CURRENT_LIST_FILE}" GOTEL_INTEGRATION_HASH)
  set(GOTEL_SOURCE_IDENTITY "${_asciichat_gotel_source}")
  set(GOTEL_CACHE_TEST_SUPPORT "${BUILD_TESTS}")
  set(ASCIICHAT_CACHED_LIBRARY_SHARED "${BUILD_SHARED_LIBS}")
  asciichat_cached_child_library(
    gotel
    "${CMAKE_CURRENT_LIST_DIR}/gotel"
    "${_asciichat_gotel_repo}"
    ASCIICHAT_GOTEL_REPO_ROOT
    gotel-ready
    gotel
    gotel
    _gotel_child_binary)
  unset(ASCIICHAT_CACHED_LIBRARY_SHARED)
  add_dependencies(gotel-build sqlite3mc-build utf8proc-build pcre2)
  if(TARGET openssl-build)
    add_dependencies(gotel-build openssl-build)
  endif()
  add_library(gotel::gotel ALIAS gotel)
  if(BUILD_TESTS)
    add_library(gotel-testing STATIC IMPORTED GLOBAL)
    set_target_properties(
      gotel-testing
      PROPERTIES
        IMPORTED_LOCATION
        "${_gotel_child_binary}/lib/${CMAKE_STATIC_LIBRARY_PREFIX}gotel-testing${CMAKE_STATIC_LIBRARY_SUFFIX}"
    )
    target_include_directories(
      gotel-testing
      INTERFACE "${_asciichat_gotel_source}/c/include")
    target_link_libraries(gotel-testing INTERFACE gotel)
    add_dependencies(gotel-testing gotel-build)
    add_library(gotel::testing ALIAS gotel-testing)
  endif()
  foreach(_library IN ITEMS otlp_c sequel gotel_cxx)
    if(BUILD_SHARED_LIBS)
      add_library(${_library} SHARED IMPORTED GLOBAL)
    else()
      add_library(${_library} STATIC IMPORTED GLOBAL)
    endif()
    if(WIN32 AND BUILD_SHARED_LIBS)
      set_target_properties(
        ${_library}
        PROPERTIES
          IMPORTED_LOCATION
          "${_gotel_child_binary}/bin/${_library}${CMAKE_SHARED_LIBRARY_SUFFIX}"
          IMPORTED_IMPLIB
          "${_gotel_child_binary}/lib/${CMAKE_IMPORT_LIBRARY_PREFIX}${_library}${CMAKE_IMPORT_LIBRARY_SUFFIX}"
      )
    elseif(BUILD_SHARED_LIBS)
      set_target_properties(
        ${_library}
        PROPERTIES
          IMPORTED_LOCATION
          "${_gotel_child_binary}/lib/${CMAKE_SHARED_LIBRARY_PREFIX}${_library}${CMAKE_SHARED_LIBRARY_SUFFIX}"
      )
    else()
      set_target_properties(
        ${_library}
        PROPERTIES
          IMPORTED_LOCATION
          "${_gotel_child_binary}/lib/${CMAKE_STATIC_LIBRARY_PREFIX}${_library}${CMAKE_STATIC_LIBRARY_SUFFIX}"
      )
    endif()
    add_dependencies(${_library} gotel-build)
  endforeach()
  add_library(otlp-c::otlp_c ALIAS otlp_c)
  add_library(sequel::sequel ALIAS sequel)
  add_library(gotel::cxx ALIAS gotel_cxx)
  set(_gotel_sequel_include
      "${DEPENDENCY_CACHE_SRC_DIR}/sequel/${_asciichat_sequel_revision_short}/include"
  )
  set(_gotel_otlp_include "${DEPENDENCY_CACHE_SRC_DIR}/otlp-c/include")
  if(NOT WIN32)
    include(FetchContent)
    set(_gotel_sequel_source
        "${DEPENDENCY_CACHE_SRC_DIR}/sequel/${_asciichat_sequel_revision_short}"
    )
    if(EXISTS "${_gotel_sequel_source}/CMakeLists.txt")
      dependency_cache_declare(
        sequel SOURCE_DIR "${_gotel_sequel_source}" BINARY_DIR
        "${DEPENDENCY_CACHE_BUILD_DIR}/sequel/${_asciichat_sequel_revision_short}"
      )
    else()
      dependency_cache_declare(
        sequel
        GIT_REPOSITORY
        https://github.com/zfogg/sequel.git
        GIT_TAG
        "${_asciichat_sequel_revision}"
        SOURCE_DIR
        "${_gotel_sequel_source}"
        BINARY_DIR
        "${DEPENDENCY_CACHE_BUILD_DIR}/sequel/${_asciichat_sequel_revision_short}"
      )
    endif()
    dependency_cache_populate(sequel)
    if(EXISTS "${DEPENDENCY_CACHE_SRC_DIR}/otlp-c/CMakeLists.txt")
      dependency_cache_declare(
        otlp_c SOURCE_DIR "${DEPENDENCY_CACHE_SRC_DIR}/otlp-c" BINARY_DIR
        "${DEPENDENCY_CACHE_BUILD_DIR}/otlp-c")
    else()
      dependency_cache_declare(
        otlp_c
        GIT_REPOSITORY
        https://github.com/riboseinc/otlp-c.git
        GIT_TAG
        0798449d66331c3953b8ba9354164cfbf2f3bdaf
        SOURCE_DIR
        "${DEPENDENCY_CACHE_SRC_DIR}/otlp-c"
        BINARY_DIR
        "${DEPENDENCY_CACHE_BUILD_DIR}/otlp-c")
    endif()
    dependency_cache_populate(otlp_c)
  endif()
  file(MAKE_DIRECTORY "${_gotel_sequel_include}" "${_gotel_otlp_include}")
  target_include_directories(sequel INTERFACE "${_gotel_sequel_include}")
  target_include_directories(otlp_c INTERFACE "${_gotel_otlp_include}")
  if(BUILD_SHARED_LIBS)
    target_compile_definitions(otlp_c INTERFACE OTLP_C_SHARED_LIB=1)
  endif()
  target_include_directories(
    gotel
    INTERFACE "${_asciichat_gotel_source}/c/include")
  target_compile_definitions(gotel INTERFACE GOTEL_WITH_SQLITE=1)
  if(NOT BUILD_SHARED_LIBS)
    target_compile_definitions(gotel INTERFACE GOTEL_STATIC)
    target_compile_definitions(gotel_cxx INTERFACE GOTEL_CXX_STATIC)
    target_compile_definitions(sequel INTERFACE SEQUEL_STATIC)
  endif()
  target_link_libraries(gotel INTERFACE otlp_c sequel sqlite3)
  if(NOT WIN32)
    if(NOT TARGET OpenSSL::SSL)
      find_package(OpenSSL REQUIRED)
    endif()
    target_link_libraries(gotel INTERFACE OpenSSL::SSL OpenSSL::Crypto)
    if(NOT BUILD_SHARED_LIBS)
      find_package(Threads REQUIRED)
      target_link_libraries(
        gotel
        INTERFACE utf8proc pcre2 Threads::Threads m ${CMAKE_DL_LIBS})
    endif()
  endif()
  target_include_directories(
    gotel_cxx
    INTERFACE "${_asciichat_gotel_source}/c/src/cxx/include")
  target_link_libraries(gotel_cxx INTERFACE gotel)
  add_library(nghttp2 INTERFACE)
  if(NOT WIN32)
    set(_gotel_nghttp2_source "${DEPENDENCY_CACHE_SRC_DIR}/nghttp2/43b29f991403"
    )
    set(_gotel_nghttp2_build "${_gotel_child_binary}/dependencies/nghttp2/gotel"
    )
    if(NOT EXISTS "${_gotel_nghttp2_source}/CMakeLists.txt")
      find_package(Git QUIET)
      if(GIT_EXECUTABLE)
        set(_nghttp2_repo "https://github.com/nghttp2/nghttp2.git")
        set(_nghttp2_tag "43b29f991403b5419dd0bea2840581078ead9bf8")
        foreach(_attempt 1 2 3 4 5)
          file(REMOVE_RECURSE "${_gotel_nghttp2_source}")
          execute_process(
            COMMAND
              "${GIT_EXECUTABLE}" clone --no-checkout "${_nghttp2_repo}"
              "${_gotel_nghttp2_source}"
            RESULT_VARIABLE _clone_rc)
          if(_clone_rc EQUAL 0)
            execute_process(
              COMMAND
                "${GIT_EXECUTABLE}" -C "${_gotel_nghttp2_source}" checkout
                --detach "${_nghttp2_tag}"
              RESULT_VARIABLE _checkout_rc)
            if(_checkout_rc EQUAL 0
               AND EXISTS "${_gotel_nghttp2_source}/CMakeLists.txt")
              break()
            endif()
          endif()
          file(REMOVE_RECURSE "${_gotel_nghttp2_source}")
          if(_attempt LESS 5)
            math(EXPR _delay "1 << ${_attempt}")
            message(
              WARNING
                "nghttp2 clone attempt ${_attempt}/5 failed (rc=${_clone_rc}); retrying in ${_delay}s..."
            )
            execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep "${_delay}")
          endif()
        endforeach()
      endif()
    endif()
    if(EXISTS "${_gotel_nghttp2_source}/CMakeLists.txt")
      dependency_cache_declare(
        gotel_nghttp2 SOURCE_DIR "${_gotel_nghttp2_source}" BINARY_DIR
        "${_gotel_nghttp2_build}")
    else()
      dependency_cache_declare(
        gotel_nghttp2
        GIT_REPOSITORY
        https://github.com/nghttp2/nghttp2.git
        GIT_TAG
        43b29f991403b5419dd0bea2840581078ead9bf8
        SOURCE_DIR
        "${_gotel_nghttp2_source}"
        BINARY_DIR
        "${_gotel_nghttp2_build}")
    endif()
    dependency_cache_populate(gotel_nghttp2)
    file(MAKE_DIRECTORY "${_gotel_nghttp2_build}/lib/includes")
    if(BUILD_SHARED_LIBS)
      set(_asciichat_gotel_nghttp2_library
          "${_gotel_child_binary}/lib/${CMAKE_SHARED_LIBRARY_PREFIX}nghttp2${CMAKE_SHARED_LIBRARY_SUFFIX}"
      )
    else()
      set(_asciichat_gotel_nghttp2_library
          "${_gotel_child_binary}/lib/${CMAKE_STATIC_LIBRARY_PREFIX}nghttp2${CMAKE_STATIC_LIBRARY_SUFFIX}"
      )
      target_compile_definitions(nghttp2 INTERFACE NGHTTP2_STATICLIB)
      target_link_libraries(otlp_c INTERFACE nghttp2)
    endif()
    target_include_directories(
      nghttp2
      INTERFACE
        "${_gotel_nghttp2_source}/lib/includes"
        "${_gotel_nghttp2_build}/lib/includes")
    add_dependencies(nghttp2 gotel-build)
  endif()
  target_link_libraries(nghttp2 INTERFACE "${_asciichat_gotel_nghttp2_library}")
  if(WIN32 AND NOT BUILD_SHARED_LIBS)
    target_link_libraries(gotel INTERFACE utf8proc pcre2 shell32 advapi32)
    target_link_libraries(
      otlp_c
      INTERFACE nghttp2 OpenSSL::SSL OpenSSL::Crypto ws2_32 crypt32 bcrypt)
  endif()
  include_directories("${_asciichat_gotel_source}/c/include"
                      "${_gotel_otlp_include}" "${_gotel_sequel_include}")
  add_compile_definitions(GOTEL_WITH_SQLITE=1)
  foreach(_library IN ITEMS gotel gotel_cxx otlp_c sequel)
    if(WIN32 AND BUILD_SHARED_LIBS)
      install(
        FILES "$<TARGET_FILE:${_library}>"
        DESTINATION bin
        COMPONENT Runtime)
      install(
        FILES "$<TARGET_LINKER_FILE:${_library}>"
        DESTINATION lib
        COMPONENT Development)
    elseif(BUILD_SHARED_LIBS)
      install(
        FILES "$<TARGET_FILE:${_library}>"
        DESTINATION lib
        COMPONENT Runtime)
    else()
      install(
        FILES "$<TARGET_FILE:${_library}>"
        DESTINATION lib
        COMPONENT Development)
    endif()
  endforeach()
  if(NOT WIN32 AND BUILD_SHARED_LIBS)
    install(
      DIRECTORY "${_gotel_child_binary}/lib/"
      DESTINATION lib
      COMPONENT Runtime
      FILES_MATCHING
      PATTERN "libnghttp2.so*")
  elseif(NOT WIN32)
    install(
      FILES "${_asciichat_gotel_nghttp2_library}"
      DESTINATION lib
      COMPONENT Development)
  endif()
  return()
endif()

set(GOTEL_BUILD_TEST_SUPPORT ${BUILD_TESTS}
    CACHE BOOL "Build reusable telemetry test helpers" FORCE)
set(GOTEL_WITH_SQLITE ON CACHE BOOL "Build SQLite telemetry adapter" FORCE)
# gRPC is part of the application's telemetry contract and must be built on
# every native configuration.
set(GOTEL_WITH_GRPC ON
    CACHE BOOL "Build native OTLP/gRPC telemetry transport" FORCE)
if(TARGET utf8proc)
  if(NOT TARGET utf8proc::utf8proc AND NOT TARGET utf8proc)
    add_library(utf8proc::utf8proc ALIAS utf8proc)
  endif()
  set(GOTEL_UTF8PROC_TARGET utf8proc
      CACHE STRING "Use ascii-chat's utf8proc target" FORCE)
  set(SEQUEL_UTF8PROC_TARGET utf8proc
      CACHE STRING "Use ascii-chat's utf8proc target" FORCE)
else()
  set(GOTEL_UTF8PROC_TARGET utf8proc
      CACHE STRING "Use ascii-chat's utf8proc target" FORCE)
endif()
# Gotel links Sequel's C target. Skip the optional facade's C++2d probe.
set(SEQUEL_BUILD_CXX OFF CACHE BOOL "Build Sequel's C++ facade" FORCE)

add_library(gotel-pcre2 INTERFACE)
target_link_libraries(gotel-pcre2 INTERFACE pcre2)
set(GOTEL_PCRE2_TARGET gotel-pcre2
    CACHE STRING "Use ascii-chat's PCRE2 dependency" FORCE)

add_library(gotel-sqlite INTERFACE)
target_link_libraries(gotel-sqlite INTERFACE sqlite3)
set(GOTEL_SQLITE_TARGET gotel-sqlite
    CACHE STRING "Use ascii-chat's SQLite3 dependency" FORCE)

# Keep the vendored C++ facade aligned with ascii-chat's C++26 toolchain.
if(CMAKE_C_COMPILER_ID STREQUAL "MSVC")
  set(GOTEL_CXX_STANDARD 23
      CACHE STRING "C++ standard for the gotel facade" FORCE)
else()
  set(GOTEL_CXX_STANDARD 26
      CACHE STRING "C++ standard for the gotel facade" FORCE)
endif()

# Gotel links to Sequel's C target. Leave its optional C++2d facade opt-in.
option(SEQUEL_BUILD_CXX "Build the optional Sequel C++ facade" OFF)

# Gotel declares Sequel in its nested CMake project. Predeclare the persistent
# cache checkout here so reconfiguring another parent build directory does not
# clone Sequel again.
include(FetchContent)
string(REGEX REPLACE "[^A-Za-z0-9_.-]" "-" _asciichat_gotel_generator_cache
       "${CMAKE_GENERATOR}")
string(REGEX REPLACE "[^A-Za-z0-9_.-]" "-" _asciichat_gotel_compiler_cache
       "${CMAKE_C_COMPILER_ID}")
if(NOT _asciichat_gotel_compiler_cache)
  set(_asciichat_gotel_compiler_cache default)
endif()
set(_asciichat_gotel_cache_dir
    "${DEPENDENCY_CACHE_BUILD_DIR}/gotel/${_asciichat_gotel_generator_cache}")
if(ASCIICHAT_GOTEL_CACHE_CHILD)
  set(_asciichat_gotel_cache_dir "${CMAKE_BINARY_DIR}")
endif()
file(MAKE_DIRECTORY "${_asciichat_gotel_cache_dir}")
# Key the cache by revision so a populated checkout cannot mask a pin update.
string(SUBSTRING "${_asciichat_sequel_revision}" 0 12 _asciichat_sequel_key)
set(_asciichat_sequel_source
    "${DEPENDENCY_CACHE_SRC_DIR}/sequel/${_asciichat_sequel_key}")
set(_asciichat_sequel_build
    "${DEPENDENCY_CACHE_BUILD_DIR}/sequel/${_asciichat_sequel_key}")
if(EXISTS "${_asciichat_sequel_source}/CMakeLists.txt")
  dependency_cache_declare(sequel SOURCE_DIR "${_asciichat_sequel_source}"
                           BINARY_DIR "${_asciichat_sequel_build}")
else()
  dependency_cache_declare(
    sequel
    GIT_REPOSITORY
    https://github.com/zfogg/sequel.git
    GIT_TAG
    "${_asciichat_sequel_revision}"
    SOURCE_DIR
    "${_asciichat_sequel_source}"
    BINARY_DIR
    "${_asciichat_sequel_build}")
endif()
set(_asciichat_otlp_c_source "${DEPENDENCY_CACHE_SRC_DIR}/otlp-c")
if(EXISTS "${_asciichat_otlp_c_source}/CMakeLists.txt")
  dependency_cache_declare(otlp_c SOURCE_DIR "${_asciichat_otlp_c_source}"
                           BINARY_DIR "${DEPENDENCY_CACHE_BUILD_DIR}/otlp-c")
else()
  dependency_cache_declare(
    otlp_c
    GIT_REPOSITORY
    https://github.com/riboseinc/otlp-c.git
    GIT_TAG
    0798449d66331c3953b8ba9354164cfbf2f3bdaf
    SOURCE_DIR
    "${_asciichat_otlp_c_source}"
    BINARY_DIR
    "${DEPENDENCY_CACHE_BUILD_DIR}/otlp-c")
endif()
set(_asciichat_gotel_nghttp2_source
    "${DEPENDENCY_CACHE_SRC_DIR}/nghttp2/43b29f991403")
if(EXISTS "${_asciichat_gotel_nghttp2_source}/CMakeLists.txt")
  dependency_cache_declare(
    gotel_nghttp2 SOURCE_DIR "${_asciichat_gotel_nghttp2_source}" BINARY_DIR
    "${DEPENDENCY_CACHE_BUILD_DIR}/nghttp2/gotel")
else()
  dependency_cache_declare(
    gotel_nghttp2
    GIT_REPOSITORY
    https://github.com/nghttp2/nghttp2.git
    GIT_TAG
    43b29f991403b5419dd0bea2840581078ead9bf8
    SOURCE_DIR
    "${_asciichat_gotel_nghttp2_source}"
    BINARY_DIR
    "${DEPENDENCY_CACHE_BUILD_DIR}/nghttp2/gotel")
endif()

# Keep Gotel and its fetched otlp-c/Sequel build trees in the persistent
# dependency cache. Generated Gotel sources are emitted into this same stable
# tree so the shared Debug dependency build does not depend on the parent
# application's binary directory.
# Gotel's gRPC adapter requires the pinned nghttp2 API used by grpc.c. Do not
# substitute an older system package; the child project uses the cache-backed
# source checkout when no compatible target is preconfigured.
# These dependency revisions are pinned in the vendored Gotel checkout.  Keep
# FetchContent from running its git update step on every configure: updating a
# populated git checkout refreshes all source mtimes, which makes Ninja treat
# the entire gotel/nghttp2/otlp-c dependency tree as stale on the next build.
# First-time population still occurs when a source directory is absent.  Do
# not force FETCHCONTENT_FULLY_DISCONNECTED here: a cold CI dependency cache
# must be allowed to download the pinned sources.
set(_asciichat_parent_fetchcontent_updates_disconnected
    ${FETCHCONTENT_UPDATES_DISCONNECTED})
set(_asciichat_parent_fetchcontent_fully_disconnected
    ${FETCHCONTENT_FULLY_DISCONNECTED})
set(FETCHCONTENT_UPDATES_DISCONNECTED ON)
set(FETCHCONTENT_FULLY_DISCONNECTED OFF)
set(_asciichat_fetchcontent_base_dir_was_defined FALSE)
if(DEFINED FETCHCONTENT_BASE_DIR)
  set(_asciichat_fetchcontent_base_dir_was_defined TRUE)
  set(_asciichat_parent_fetchcontent_base_dir "${FETCHCONTENT_BASE_DIR}")
endif()
# Child dependencies need compiler/generator-specific FetchContent binary
# trees. Reusing the unqualified dependency root lets Ninja, MSYS Makefiles,
# and Visual Studio overwrite one another's generated build metadata. The
# source checkouts remain explicitly pinned above and are still shared by all
# configurations; only generated child build files are isolated here.
set(_asciichat_gotel_fetchcontent_base_dir "${_asciichat_gotel_cache_dir}/fetch"
)
set(FETCHCONTENT_BASE_DIR "${_asciichat_gotel_fetchcontent_base_dir}")
set(FETCHCONTENT_BASE_DIR "${_asciichat_gotel_fetchcontent_base_dir}"
    CACHE PATH "Persistent dependency source/build cache" FORCE)
# A prior parent configure may have cached child binary directories under the
# old unqualified base.  Keep the source checkouts, but let FetchContent
# regenerate each child build tree under the selected compiler/generator.
foreach(_asciichat_fetchcontent_name IN ITEMS sequel otlp_c gotel_nghttp2)
  unset(${_asciichat_fetchcontent_name}_BINARY_DIR CACHE)
  unset(${_asciichat_fetchcontent_name}_BINARY_DIR)
endforeach()
set(sequel_BINARY_DIR "${_asciichat_sequel_build}"
    CACHE PATH "Sequel FetchContent build directory" FORCE)
set(otlp_c_BINARY_DIR "${DEPENDENCY_CACHE_BUILD_DIR}/otlp-c"
    CACHE PATH "otlp-c FetchContent build directory" FORCE)
set(gotel_nghttp2_BINARY_DIR "${DEPENDENCY_CACHE_BUILD_DIR}/nghttp2/gotel"
    CACHE PATH "Gotel nghttp2 FetchContent build directory" FORCE)
if(EXISTS "${_asciichat_sequel_source}/CMakeLists.txt")
  set(FETCHCONTENT_SOURCE_DIR_SEQUEL "${_asciichat_sequel_source}"
      CACHE PATH "Sequel FetchContent source directory" FORCE)
else()
  unset(FETCHCONTENT_SOURCE_DIR_SEQUEL CACHE)
  unset(FETCHCONTENT_SOURCE_DIR_SEQUEL)
endif()
if(EXISTS "${_asciichat_otlp_c_source}/CMakeLists.txt")
  set(FETCHCONTENT_SOURCE_DIR_OTLP_C "${_asciichat_otlp_c_source}"
      CACHE PATH "otlp-c FetchContent source directory" FORCE)
else()
  unset(FETCHCONTENT_SOURCE_DIR_OTLP_C CACHE)
  unset(FETCHCONTENT_SOURCE_DIR_OTLP_C)
endif()

if(USE_MUSL AND NOT TARGET nghttp2_static)
  # The musl application links its native HTTP/2 server against a static
  # nghttp2 target. Build that target directly instead of enabling Gotel's
  # unrelated gRPC adapter just to make it appear.
  set(ENABLE_LIB_ONLY ON CACHE BOOL "Build nghttp2 library only" FORCE)
  set(BUILD_STATIC_LIBS ON CACHE BOOL "Build nghttp2 static libraries" FORCE)
  set(ENABLE_HTTP3 OFF CACHE BOOL "Disable nghttp2 HTTP/3 integration" FORCE)
  set(ENABLE_APP OFF CACHE BOOL "Disable nghttp2 applications" FORCE)
  set(ENABLE_HPACK_TOOLS OFF CACHE BOOL "Disable nghttp2 HPACK tools" FORCE)
  set(ENABLE_EXAMPLES OFF CACHE BOOL "Disable nghttp2 examples" FORCE)
  set(ENABLE_DOC OFF CACHE BOOL "Disable nghttp2 documentation" FORCE)
  set(BUILD_TESTING OFF CACHE BOOL "Disable nghttp2 tests" FORCE)
  # This is an HTTP/2-only build. Do not let nghttp2 probe optional QUIC
  # packages whose generated headers are produced later by ExternalProject.
  set(_asciichat_saved_nghttp2_disable_packages)
  foreach(
    _package
    Libngtcp2
    Libnghttp3
    Systemd
    Jansson
    Libevent
    LibXml2
    Jemalloc
    OpenSSL)
    set(_asciichat_saved_${_package}_disable
        "${CMAKE_DISABLE_FIND_PACKAGE_${_package}}")
    set(CMAKE_DISABLE_FIND_PACKAGE_${_package} TRUE)
  endforeach()
  dependency_cache_makeavailable(gotel_nghttp2)
  foreach(
    _package
    Libngtcp2
    Libnghttp3
    Systemd
    Jansson
    Libevent
    LibXml2
    Jemalloc
    OpenSSL)
    set(CMAKE_DISABLE_FIND_PACKAGE_${_package}
        "${_asciichat_saved_${_package}_disable}")
  endforeach()
  unset(_asciichat_saved_nghttp2_disable_packages)
  if(TARGET nghttp2_static)
    set_target_properties(
      nghttp2_static
      PROPERTIES POSITION_INDEPENDENT_CODE ON)
    set(GOTEL_NGHTTP2_TARGET nghttp2_static
        CACHE STRING "Reuse the application nghttp2 target for gotel gRPC" FORCE
    )
  endif()
endif()

if(WIN32 AND ASCIICHAT_GOTEL_CACHE_CHILD)
  # The parent already selected the matching vcpkg library. Supplying its
  # target prevents Gotel's gRPC adapter from fetching a second nghttp2.
  add_library(vcpkg-nghttp2 UNKNOWN IMPORTED GLOBAL)
  set_target_properties(
    vcpkg-nghttp2
    PROPERTIES
      IMPORTED_LOCATION "${GOTEL_NGHTTP2_LIBRARY}" INTERFACE_INCLUDE_DIRECTORIES
      "${GOTEL_NGHTTP2_INCLUDES}")
  if(VCPKG_TARGET_TRIPLET MATCHES "-static$")
    target_compile_definitions(vcpkg-nghttp2 INTERFACE NGHTTP2_STATICLIB)
  endif()
  set(GOTEL_NGHTTP2_TARGET vcpkg-nghttp2
      CACHE STRING "Existing nghttp2 target for gotel gRPC" FORCE)
elseif(NOT USE_MUSL)
  unset(GOTEL_NGHTTP2_TARGET CACHE)
  unset(GOTEL_NGHTTP2_TARGET)
  # A package-manager target is already configured on Windows/vcpkg. Reuse
  # it when present; otherwise the gRPC subproject populates the pinned
  # source checkout below.
  find_package(nghttp2 CONFIG QUIET)
  set(_asciichat_nghttp2_vcpkg_root
      "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}")
  if(NOT EXISTS "${_asciichat_nghttp2_vcpkg_root}")
    set(_asciichat_nghttp2_vcpkg_root
        "${_VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}")
  endif()
  if(EXISTS "${_asciichat_nghttp2_vcpkg_root}")
    unset(_asciichat_nghttp2_include_dir CACHE)
    unset(_asciichat_nghttp2_release_library CACHE)
    unset(_asciichat_nghttp2_debug_library CACHE)
    find_path(
      _asciichat_nghttp2_include_dir
      NAMES nghttp2/nghttp2.h
      PATHS "${_asciichat_nghttp2_vcpkg_root}/include" NO_DEFAULT_PATH)
    find_library(
      _asciichat_nghttp2_release_library
      NAMES nghttp2
      PATHS "${_asciichat_nghttp2_vcpkg_root}/lib" NO_DEFAULT_PATH)
    find_library(
      _asciichat_nghttp2_debug_library
      NAMES nghttp2 nghttp2d
      PATHS "${_asciichat_nghttp2_vcpkg_root}/debug/lib" NO_DEFAULT_PATH)
    if(VCPKG_BUILD_TYPE STREQUAL "release"
       AND NOT _asciichat_nghttp2_debug_library)
      set(_asciichat_nghttp2_debug_library
          "${_asciichat_nghttp2_release_library}")
    endif()
    if(
      _asciichat_nghttp2_include_dir AND _asciichat_nghttp2_release_library AND
      _asciichat_nghttp2_debug_library)
      if(NOT TARGET vcpkg-nghttp2)
        add_library(vcpkg-nghttp2 UNKNOWN IMPORTED GLOBAL)
        set_target_properties(
          vcpkg-nghttp2
          PROPERTIES
            INTERFACE_INCLUDE_DIRECTORIES
            "${_asciichat_nghttp2_include_dir}"
            IMPORTED_CONFIGURATIONS
            "DEBUG;RELEASE"
            MAP_IMPORTED_CONFIG_DEV
            DEBUG
            MAP_IMPORTED_CONFIG_RELWITHDEBINFO
            RELEASE
            IMPORTED_LOCATION_DEBUG
            "${_asciichat_nghttp2_debug_library}"
            IMPORTED_LOCATION_RELEASE
            "${_asciichat_nghttp2_release_library}"
            IMPORTED_IMPLIB_DEBUG
            "${_asciichat_nghttp2_debug_library}"
            IMPORTED_IMPLIB_RELEASE
            "${_asciichat_nghttp2_release_library}")
      endif()
      set(GOTEL_NGHTTP2_TARGET vcpkg-nghttp2
          CACHE STRING "Existing nghttp2 target for gotel gRPC" FORCE)
    endif()
  endif()
endif()

set(_asciichat_gotel_parent_c_flags "${CMAKE_C_FLAGS}")
if(UNIX)
  string(APPEND CMAKE_C_FLAGS " -D_POSIX_C_SOURCE=200809L")
endif()
add_subdirectory(
  ${_asciichat_gotel_source}/c "${_asciichat_gotel_cache_dir}/build"
  EXCLUDE_FROM_ALL)
set(CMAKE_C_FLAGS "${_asciichat_gotel_parent_c_flags}")
unset(_asciichat_gotel_parent_c_flags)

# Expose one application-owned interface after Gotel has configured its gRPC
# provider. Consumers must not rediscover nghttp2 or link a host package.
if(GOTEL_NGHTTP2_TARGET AND TARGET "${GOTEL_NGHTTP2_TARGET}")
  set(_asciichat_nghttp2_target "${GOTEL_NGHTTP2_TARGET}")
elseif(TARGET nghttp2_static)
  set(_asciichat_nghttp2_target nghttp2_static)
elseif(TARGET nghttp2)
  set(_asciichat_nghttp2_target nghttp2)
elseif(TARGET nghttp2::nghttp2)
  set(_asciichat_nghttp2_target nghttp2::nghttp2)
elseif(TARGET vcpkg-nghttp2)
  set(_asciichat_nghttp2_target vcpkg-nghttp2)
endif()
if(NOT _asciichat_nghttp2_target)
  message(FATAL_ERROR "Gotel requires its cache-backed nghttp2 target")
endif()
if(NOT TARGET nghttp2)
  add_library(nghttp2 INTERFACE)
  target_link_libraries(nghttp2 INTERFACE "${_asciichat_nghttp2_target}")
endif()

# Keep the produced libraries beside the cached Gotel build, rather than in
# the parent application's build tree. This makes the cache self-contained
# and lets Ninja reuse valid archives across parent reconfigures.
file(MAKE_DIRECTORY "${_asciichat_gotel_cache_dir}/lib")
foreach(_asciichat_gotel_target gotel gotel_cxx otlp_c sequel)
  if(TARGET ${_asciichat_gotel_target})
    set_target_properties(
      ${_asciichat_gotel_target}
      PROPERTIES
        ARCHIVE_OUTPUT_DIRECTORY "${_asciichat_gotel_cache_dir}/lib"
        LIBRARY_OUTPUT_DIRECTORY "${_asciichat_gotel_cache_dir}/lib"
        RUNTIME_OUTPUT_DIRECTORY "${_asciichat_gotel_cache_dir}/bin")
  endif()
endforeach()

# The vendored Gotel shared target calls its TLS selection helper directly,
# while some Apple linkers do not export that helper from the separately built
# otlp-c dylib.  Keep the helper implementation in Gotel as well so the
# application does not depend on dylib export behavior for this internal API.
if(APPLE AND TARGET gotel)
  target_sources(gotel PRIVATE "${_asciichat_gotel_source}/c/src/tls.c")
  target_link_libraries(
    gotel
    PRIVATE
      OpenSSL::SSL OpenSSL::Crypto "-framework CoreFoundation"
      "-framework Security")
endif()

# gotel's gRPC adapter uses one private URL bit to distinguish its HTTP/2
# transport. Keep that integration detail in the generated bridge header; do
# not modify the pinned otlp-c checkout or require a commit in that repository.
set(_asciichat_otlp_http_header
    "${_asciichat_gotel_cache_dir}/build/otlp-tls/http_client.h")
if(EXISTS "${_asciichat_otlp_http_header}")
  file(READ "${_asciichat_otlp_http_header}" _asciichat_otlp_http_text)
  if(NOT _asciichat_otlp_http_text MATCHES "int grpc;")
    string(REPLACE "int tls;" "int tls;\n int grpc;" _asciichat_otlp_http_text
           "${_asciichat_otlp_http_text}")
    file(READ "${_asciichat_otlp_http_header}" _asciichat_otlp_http_existing)
    if(NOT _asciichat_otlp_http_existing STREQUAL _asciichat_otlp_http_text)
      file(
        WRITE "${_asciichat_otlp_http_header}" "${_asciichat_otlp_http_text}")
    endif()
    unset(_asciichat_otlp_http_existing)
  endif()
endif()

if(_asciichat_fetchcontent_base_dir_was_defined)
  set(FETCHCONTENT_BASE_DIR "${_asciichat_parent_fetchcontent_base_dir}")
  set(FETCHCONTENT_BASE_DIR "${_asciichat_parent_fetchcontent_base_dir}"
      CACHE PATH "FetchContent source cache" FORCE)
else()
  unset(FETCHCONTENT_BASE_DIR)
  unset(FETCHCONTENT_BASE_DIR CACHE)
endif()

# gotel's vendored CMake target supplies utf8proc for both gotel and the
# application. Configure it after gotel so ascii-chat does not create a second
# target with the same name before gotel is added.
if(TARGET gotel)
  target_include_directories(gotel PRIVATE "${_asciichat_gotel_source}/c/src")
endif()

# gotel's public SQL header includes sequel.h directly.  The sequel target's
# include directory is not exposed by older gotel revisions, so propagate the
# target-owned header directory to project consumers before recast compiles
# sources that include gotel/gotel.h.
if(TARGET sequel)
  get_target_property(_asciichat_sequel_source_dir sequel SOURCE_DIR)
  if(EXISTS "${_asciichat_sequel_source_dir}/include")
    include_directories("${_asciichat_sequel_source_dir}/include")
  endif()
endif()

if(USE_MUSL AND TARGET gotel_cxx AND ALPINE_LIBCXX_INCLUDE_DIR)
  target_include_directories(
    gotel_cxx
    SYSTEM
    PRIVATE "${ALPINE_LIBCXX_INCLUDE_DIR}")
endif()

if(WIN32 AND CMAKE_C_COMPILER_ID MATCHES "Clang")
  foreach(_target gotel otlp_c sequel)
    if(TARGET ${_target})
      target_compile_definitions(${_target} PRIVATE _CRT_SECURE_NO_WARNINGS)
    endif()
  endforeach()
  if(TARGET otlp_c)
    target_compile_options(otlp_c PRIVATE -Wno-sign-conversion)
  endif()
  if(TARGET nghttp2_static)
    target_compile_options(nghttp2_static PRIVATE -Wno-shorten-64-to-32)
  endif()
endif()

# Keep the pinned exporter's serialized batch immutable while HTTP owns it.
# Otherwise the next tick appends records that clear_in_flight_batch frees
# unsent.
get_target_property(_otel_source_root otlp_c SOURCE_DIR)
file(READ "${_otel_source_root}/src/exporter.c" _otel_exporter)
set(_otel_flush_shutdown
    "\tif (otlp_atomic_load_int(&e->shutdown_requested, OTLP_MEMORY_ORDER_ACQUIRE)) {\n\t\tif (e->in_flight) {\n\t\t\totlp_http_request_free(e->in_flight);\n\t\t\te->in_flight = NULL;\n\t\t\te->in_flight_count = 0;\n\t\t}\n\t\tfor (int s = 0; s < 3; ++s)\n\t\t\tdrain_signal(&e->sig[s], SIGNAL_SPECS[s].free_item);\n\t\treturn OTLP_OK;\n\t}\n"
)
string(
  REPLACE
  "\tif (!e)\n\t\treturn OTLP_ERR_NULL;\n\tdeadline = otlp_platform_now_mono_ms() + e->flush_timeout_ms;"
  "\tif (!e)\n\t\treturn OTLP_ERR_NULL;\n${_otel_flush_shutdown}\tdeadline = otlp_platform_now_mono_ms() + e->flush_timeout_ms;"
  _otel_exporter "${_otel_exporter}")
set(_otel_drain "\t\t\twhile (e->sig[s].pending_count < e->sig[s].pending_cap)")
string(FIND "${_otel_exporter}" "${_otel_drain}" _otel_drain_offset)
if(_otel_drain_offset EQUAL -1)
  message(FATAL_ERROR "Pinned otlp-c exporter queue implementation changed")
endif()
string(
  REPLACE "${_otel_drain}"
  "\t\t\tif (e->in_flight && e->in_flight_signal == s)\n\t\t\t\tcontinue;\n${_otel_drain}"
  _otel_exporter "${_otel_exporter}")
# A shutdown request must also cancel an already in-flight HTTP request. The
# exporter tick loop is the single owner of that request, so freeing it here
# is safe and lets gotel_drain() observe an empty queue on its next iteration.
set(_otel_inflight_step
    "\t\t\totlp_status_t st = otlp_http_request_step(e->in_flight);")
string(FIND "${_otel_exporter}" "${_otel_inflight_step}" _otel_inflight_offset)
if(_otel_inflight_offset EQUAL -1)
  message(
    FATAL_ERROR
      "Pinned otlp-c exporter in-flight request implementation changed")
endif()
string(
  REPLACE "${_otel_inflight_step}"
  "\t\t\tif (otlp_atomic_load_int(&e->shutdown_requested, OTLP_MEMORY_ORDER_ACQUIRE)) {\n\t\t\t\totlp_http_request_free(e->in_flight);\n\t\t\t\te->in_flight = NULL;\n\t\t\t\te->in_flight_count = 0;\n\t\t\t\twork_done = true;\n\t\t\t\tcontinue;\n\t\t\t}\n${_otel_inflight_step}"
  _otel_exporter "${_otel_exporter}")
string(SHA256 _otel_patched_hash "${_otel_exporter}")
string(SUBSTRING "${_otel_patched_hash}" 0 20 _otel_patched_hash)
set(_otel_patched_dir
    "${DEPENDENCY_CACHE_SRC_DIR}/otlp-c/patched/${_otel_patched_hash}")
file(MAKE_DIRECTORY "${_otel_patched_dir}")
file(
  CONFIGURE
  OUTPUT "${_otel_patched_dir}/otlp_exporter.c"
  CONTENT "${_otel_exporter}"
  @ONLY)
get_target_property(_otel_sources otlp_c SOURCES)
list(FILTER _otel_sources EXCLUDE REGEX "(^|/)exporter\\.c$")
set_property(TARGET otlp_c PROPERTY SOURCES "${_otel_sources}")
target_sources(otlp_c PRIVATE "${_otel_patched_dir}/otlp_exporter.c")

set(FETCHCONTENT_UPDATES_DISCONNECTED
    ${_asciichat_parent_fetchcontent_updates_disconnected})
set(FETCHCONTENT_FULLY_DISCONNECTED
    ${_asciichat_parent_fetchcontent_fully_disconnected})
unset(_asciichat_parent_fetchcontent_base_dir)
unset(_asciichat_gotel_fetchcontent_base_dir)
unset(_asciichat_fetchcontent_base_dir_was_defined)
unset(_asciichat_parent_fetchcontent_updates_disconnected)
unset(_asciichat_parent_fetchcontent_fully_disconnected)
add_compile_definitions(GOTEL_WITH_SQLITE=1)
include_directories($<TARGET_PROPERTY:gotel,INTERFACE_INCLUDE_DIRECTORIES>
                    $<TARGET_PROPERTY:otlp_c,INTERFACE_INCLUDE_DIRECTORIES>)
