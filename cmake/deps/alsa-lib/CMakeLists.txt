cmake_minimum_required(VERSION 3.30)
project(cached_alsa LANGUAGES C)
include(ExternalProject)
set(_env
    "${CMAKE_COMMAND}"
    -E
    env
    "CC=${ALSACACHE_CC}"
    "CFLAGS=${ALSACACHE_CFLAGS}"
    "LDFLAGS=${ALSACACHE_LDFLAGS}"
    --)
externalproject_add(
  alsa-project
  SOURCE_DIR "${ALSA_SOURCE_DIR}"
  PREFIX "${CMAKE_BINARY_DIR}/external"
  DOWNLOAD_COMMAND ""
  UPDATE_COMMAND ""
  PATCH_COMMAND ""
  CONFIGURE_COMMAND
    ${_env}
    "${ALSA_SOURCE_DIR}/configure"
    --host=${ALSACACHE_HOST}
    --prefix=${ALSACACHE_PREFIX}
    --enable-static
    --disable-shared
    --disable-maintainer-mode
    # Only libasound and its headers are consumed. The top-level targets also
    # link unrelated host utilities such as aserver against static musl.
  BUILD_COMMAND ${_env} make -C include
  COMMAND ${_env} make -C src
  INSTALL_COMMAND ${_env} make -C include install
  COMMAND ${_env} make -C src install
  INSTALL_BYPRODUCTS "${ALSACACHE_PREFIX}/lib/libasound.a"
  LOG_CONFIGURE TRUE
  LOG_BUILD TRUE
  LOG_INSTALL TRUE
  LOG_OUTPUT_ON_FAILURE TRUE)
add_custom_target(alsa-cache DEPENDS alsa-project)
