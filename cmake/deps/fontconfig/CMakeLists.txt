cmake_minimum_required(VERSION 3.30)
project(cached_fontconfig LANGUAGES C)
include(ExternalProject)

set(_env "${CMAKE_COMMAND}" -E env
  "GPERF=${FONTCACHE_GPERF}"
  "PKG_CONFIG_PATH=${FONTCACHE_EXPAT_PREFIX}/lib/pkgconfig:${FONTCACHE_FREETYPE_PREFIX}/lib/pkgconfig"
  "PKG_CONFIG_LIBDIR=${FONTCACHE_EXPAT_PREFIX}/lib/pkgconfig:${FONTCACHE_FREETYPE_PREFIX}/lib/pkgconfig"
  --)
if(FONTCACHE_MUSL)
  set(_wrapper "${CMAKE_BINARY_DIR}/configure-wrapper.sh")
  file(CONFIGURE OUTPUT "${_wrapper}"
    CONTENT "#!/bin/sh\nset -eu\nexport CC='${FONTCACHE_CC}'\nexport CFLAGS='${FONTCACHE_CFLAGS}'\nexport LDFLAGS='${FONTCACHE_LDFLAGS}'\nexec '${FONTCONFIG_SOURCE_DIR}/configure' \"$@\"\n"
    @ONLY)
  file(CHMOD "${_wrapper}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE
       GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
  set(_configure "${_wrapper}")
else()
  set(_configure "${CMAKE_COMMAND}" -E env "CC=${FONTCACHE_CC}"
    "GPERF=${FONTCACHE_GPERF}" "CFLAGS=${FONTCACHE_CFLAGS}"
    "LDFLAGS=${FONTCACHE_LDFLAGS}" -- "${FONTCONFIG_SOURCE_DIR}/configure")
endif()

ExternalProject_Add(fontconfig-project
  SOURCE_DIR "${FONTCONFIG_SOURCE_DIR}"
  PREFIX "${CMAKE_BINARY_DIR}/external"
  DOWNLOAD_COMMAND "" UPDATE_COMMAND "" PATCH_COMMAND ""
  CONFIGURE_COMMAND ${_env} ${_configure} --prefix=${FONTCACHE_PREFIX}
    --disable-docs --disable-cache-build --enable-static --disable-shared
    --with-baseconfigdir=${FONTCACHE_PREFIX}/etc/fonts ${FONTCACHE_HOST}
  BUILD_COMMAND ${_env} make
  INSTALL_COMMAND ${_env} make install
  INSTALL_BYPRODUCTS "${FONTCACHE_PREFIX}/lib/libfontconfig.a"
  LOG_CONFIGURE TRUE LOG_BUILD TRUE LOG_INSTALL TRUE LOG_OUTPUT_ON_FAILURE TRUE)
# Reconfigure and relink if either staged provider changes, while retaining
# the child graph and its stamps across unchanged parent build directories.
ExternalProject_Add_Step(fontconfig-project provider-inputs
  COMMAND "${CMAKE_COMMAND}" -E true
  DEPENDEES patch DEPENDERS configure
  DEPENDS "${FONTCACHE_EXPAT_PREFIX}/lib/libexpat.a"
          "${FONTCACHE_FREETYPE_PREFIX}/lib/libfreetype.a")
add_custom_target(fontconfig-cache DEPENDS fontconfig-project)
