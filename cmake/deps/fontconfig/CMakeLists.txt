cmake_minimum_required(VERSION 3.30)
project(cached_fontconfig LANGUAGES C)
include(ExternalProject)

set(_env
    "${CMAKE_COMMAND}"
    -E
    env
    "GPERF=${FONTCACHE_GPERF}"
    "PKG_CONFIG_PATH=${FONTCACHE_EXPAT_PREFIX}/lib/pkgconfig:${FONTCACHE_FREETYPE_PREFIX}/lib/pkgconfig"
    "PKG_CONFIG_LIBDIR=${FONTCACHE_EXPAT_PREFIX}/lib/pkgconfig:${FONTCACHE_FREETYPE_PREFIX}/lib/pkgconfig"
    --)
set(_make_args "SUBDIRS=fontconfig fc-case fc-lang src conf.d its po po-conf")
if(FONTCACHE_MUSL)
  # Fontconfig 2.14.2 generates the case and language tables with host Python.
  # Keep executable startup/runtime inputs on configure's link probes only.
  # Otherwise Libtool embeds the compiler-rt archive inside libfontconfig.a.
  set(_make_args "SUBDIRS=fontconfig fc-case fc-lang src conf.d" "LDFLAGS="
      "noinst_PROGRAMS=")
  # fcarch just prints the cache architecture. Compile its ABI assertions
  # with the target compiler without linking or running a target utility.
  set(_check_arch COMMAND ${_env} make -C src fcarch.o)
  list(INSERT _env -1 "CC_FOR_BUILD=${FONTCACHE_CC_FOR_BUILD}")
  set(_wrapper "${CMAKE_BINARY_DIR}/configure-wrapper.sh")
  file(
    CONFIGURE
    OUTPUT "${_wrapper}"
    CONTENT
      "#!/bin/sh\nset -eu\nexport CC='${FONTCACHE_CC}'\nexport CFLAGS='${FONTCACHE_CFLAGS}'\nexport LDFLAGS='${FONTCACHE_LDFLAGS}'\nexec '${FONTCONFIG_SOURCE_DIR}/configure' \"$@\"\n"
    @ONLY)
  file(
    CHMOD
    "${_wrapper}"
    PERMISSIONS
    OWNER_READ
    OWNER_WRITE
    OWNER_EXECUTE
    GROUP_READ
    GROUP_EXECUTE
    WORLD_READ
    WORLD_EXECUTE)
  set(_configure "${_wrapper}")
else()
  set(_configure
      "${CMAKE_COMMAND}"
      -E
      env
      "CC=${FONTCACHE_CC}"
      "GPERF=${FONTCACHE_GPERF}"
      "CFLAGS=${FONTCACHE_CFLAGS}"
      "LDFLAGS=${FONTCACHE_LDFLAGS}"
      --
      "${FONTCONFIG_SOURCE_DIR}/configure")
endif()

externalproject_add(
  fontconfig-project
  SOURCE_DIR "${FONTCONFIG_SOURCE_DIR}"
  PREFIX "${CMAKE_BINARY_DIR}/external"
  DOWNLOAD_COMMAND ""
  UPDATE_COMMAND ""
  PATCH_COMMAND ""
  CONFIGURE_COMMAND
    ${_env}
    ${_configure}
    --prefix=${FONTCACHE_PREFIX}
    --disable-docs
    --disable-cache-build
    --enable-static
    --disable-shared
    --with-baseconfigdir=${FONTCACHE_PREFIX}/etc/fonts
    ${FONTCACHE_BUILD}
    ${FONTCACHE_HOST}
    # Only the library and its configuration data are needed by consumers.
    # Building upstream tests and command-line tools also tries to use APIs
    # unavailable to iOS targets.
  BUILD_COMMAND ${_env} make ${_make_args} ${_check_arch}
  INSTALL_COMMAND ${_env} make ${_make_args} install
  INSTALL_BYPRODUCTS "${FONTCACHE_PREFIX}/lib/libfontconfig.a"
  LOG_CONFIGURE TRUE
  LOG_BUILD TRUE
  LOG_INSTALL TRUE
  LOG_OUTPUT_ON_FAILURE TRUE)
# Reconfigure and relink if either staged provider changes, while retaining
# the child graph and its stamps across unchanged parent build directories.
externalproject_add_step(
  fontconfig-project provider-inputs
  COMMAND "${CMAKE_COMMAND}" -E true
  DEPENDEES patch
  DEPENDERS configure
  DEPENDS
    "${FONTCACHE_EXPAT_PREFIX}/lib/libexpat.a"
    "${FONTCACHE_FREETYPE_PREFIX}/lib/libfreetype.a")
add_custom_target(fontconfig-cache DEPENDS fontconfig-project)
