# Build libsystemd from source for static musl releases.
if(NOT USE_MUSL)
  if(PLATFORM_LINUX)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(_asciichat_systemd REQUIRED libsystemd)
    add_library(systemd INTERFACE)
    target_include_directories(
      systemd
      INTERFACE ${_asciichat_systemd_INCLUDE_DIRS})
    target_link_libraries(systemd INTERFACE ${_asciichat_systemd_LIBRARIES})
    target_compile_definitions(systemd INTERFACE HAVE_LIBSYSTEMD=1)
  endif()
  return()
endif()

if(USE_MUSL AND NOT EXISTS "${MUSL_INCLUDE_DIR}/sys/capability.h")
  message(WARNING "Skipping systemd for musl: sys/capability.h is unavailable")
  return()
endif()

include(ExternalProject)
include("${CMAKE_CURRENT_LIST_DIR}/../utils/ExternalDep.cmake")
find_program(ASCIICHAT_MESON_EXECUTABLE meson REQUIRED)
find_program(ASCIICHAT_MAKE_EXECUTABLE make REQUIRED)

set(SYSTEMD_VERSION 256.9)
set(SYSTEMD_CACHE_DIR "${DEPENDENCY_CACHE_BUILD_DIR}/systemd")
set(SYSTEMD_PREFIX "${SYSTEMD_CACHE_DIR}/install")
set(SYSTEMD_SOURCE "${DEPENDENCY_CACHE_SRC_DIR}/systemd")
set(SYSTEMD_BUILD "${SYSTEMD_CACHE_DIR}/build")
set(SYSTEMD_ARCHIVE "${SYSTEMD_CACHE_DIR}/systemd-${SYSTEMD_VERSION}.tar.gz")
file(MAKE_DIRECTORY "${SYSTEMD_CACHE_DIR}")
# Imported targets validate their interface include directories during CMake
# generation. Meson creates this directory during install, so stage it up front.
file(MAKE_DIRECTORY "${SYSTEMD_PREFIX}/include")

# systemd's static library requires libmount and libblkid.  Build those
# libraries from util-linux with the musl toolchain; using Ubuntu's glibc
# archives here would invalidate the fully-static musl artifact.
set(UTIL_LINUX_VERSION 2.40.4)
asciichat_external_autotools_project(
  util-linux
  USE_WRAPPER
  URL
  "https://mirrors.edge.kernel.org/pub/linux/utils/util-linux/v2.40/util-linux-${UTIL_LINUX_VERSION}.tar.xz"
  URL_HASH
  SHA256=5c1daf733b04e9859afdc3bd87cc481180ee0f88b5c0946b16fdec931975fb79
  PREFIX_VAR
  UTIL_LINUX_PREFIX
  BUILD_DIR_VAR
  UTIL_LINUX_BUILD
  MAKE_PROGRAM
  "${ASCIICHAT_MAKE_EXECUTABLE}"
  EXTRA_ENV
  ac_cv_func_getttynam=no
  ac_cv_func_scandirat=no
  CONFIGURE_ARGS
  --disable-all-programs
  --enable-libmount
  --enable-libblkid
  --disable-libsmartcols
  --disable-libuuid
  --disable-libfdisk
  --disable-liblastlog2
  --disable-nls
  ac_cv_func_getttynam=no
  ac_cv_func_scandirat=no
  BUILD_ARGS
  libmount.la
  libblkid.la
  ARCHIVES
  libmount.a
  libblkid.a)

if(NOT EXISTS "${SYSTEMD_ARCHIVE}")
  file(
    DOWNLOAD
    "https://github.com/systemd/systemd/archive/refs/tags/v${SYSTEMD_VERSION}.tar.gz"
    "${SYSTEMD_ARCHIVE}" EXPECTED_HASH
    SHA256=9f2bda967a30ec4602e7ea93d565eb43670ca1dffbb808c72758d5f0213508c8
    SHOW_PROGRESS)
endif()
if(NOT EXISTS "${SYSTEMD_SOURCE}/meson.build")
  file(MAKE_DIRECTORY "${DEPENDENCY_CACHE_SRC_DIR}")
  execute_process(
    COMMAND ${CMAKE_COMMAND} -E tar xzf "${SYSTEMD_ARCHIVE}"
    WORKING_DIRECTORY "${SYSTEMD_CACHE_DIR}")
  file(RENAME "${SYSTEMD_CACHE_DIR}/systemd-${SYSTEMD_VERSION}"
       "${SYSTEMD_SOURCE}")
endif()

asciichat_external_prepare_env(
  _systemd_env
  LANGUAGE
  CXX
  USE_WRAPPER
  INCLUDE_DIRS
  "${UTIL_LINUX_PREFIX}/include"
  LIB_DIRS
  "${UTIL_LINUX_PREFIX}/lib"
  PKG_CONFIG_DIRS
  "${UTIL_LINUX_PREFIX}/lib/pkgconfig")

externalproject_add(
  systemd-build
  SOURCE_DIR "${SYSTEMD_SOURCE}"
  BINARY_DIR "${SYSTEMD_BUILD}"
  DEPENDS util-linux-build
  CONFIGURE_COMMAND
    ${_systemd_env_ENV_CMD}
    ${ASCIICHAT_MESON_EXECUTABLE}
    setup
    "${SYSTEMD_BUILD}"
    "${SYSTEMD_SOURCE}"
    --prefix=${SYSTEMD_PREFIX}
    --libdir=lib
    --buildtype=release
    -Dmode=release
    -Dtests=false
    -Dman=false
    -Dstatic-libsystemd=pic
    -Dstatic-libudev=false
    -Dnetworkd=false
    -Dresolve=false
    -Ddefault-hierarchy=unified
  BUILD_COMMAND ninja -C "${SYSTEMD_BUILD}" libsystemd.a
  INSTALL_COMMAND
    ${ASCIICHAT_MESON_EXECUTABLE}
    install
    --no-rebuild
    --tags
    devel
    -C
    "${SYSTEMD_BUILD}"
  BUILD_BYPRODUCTS "${SYSTEMD_PREFIX}/lib/libsystemd.a"
  USES_TERMINAL_CONFIGURE TRUE
  USES_TERMINAL_BUILD TRUE
  USES_TERMINAL_INSTALL TRUE)

add_library(systemd STATIC IMPORTED GLOBAL)
set_target_properties(
  systemd
  PROPERTIES
    IMPORTED_LOCATION "${SYSTEMD_PREFIX}/lib/libsystemd.a"
    INTERFACE_INCLUDE_DIRECTORIES "${SYSTEMD_PREFIX}/include")
add_dependencies(systemd systemd-build)
