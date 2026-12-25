# GnuTLS supplies HTTPS to the portable Linux FFmpeg build. Keep the
# dependency chain in the musl cache so it cannot pick up host glibc libs.
set(_ffmpeg_gnutls_version 3.8.14)
file(SHA256 "${CMAKE_CURRENT_LIST_FILE}" _ffmpeg_gnutls_script_id)
string(
  SHA256 _ffmpeg_gnutls_identity
  "${_ffmpeg_gnutls_script_id}|${ASCIICHAT_CLANG_EXECUTABLE}|${CMAKE_C_COMPILER_VERSION}|${MUSL_TARGET}|${MUSL_KERNEL_CFLAGS}|${MUSL_LIBDIR}|${CMAKE_BUILD_TYPE}"
)
string(SUBSTRING "${_ffmpeg_gnutls_identity}" 0 16 _ffmpeg_gnutls_identity)
set(_ffmpeg_gnutls_prefix
    "${DEPENDENCY_CACHE_BUILD_DIR}/gnutls/${_ffmpeg_gnutls_identity}/install")
set(_ffmpeg_gnutls_pkgconfig "${_ffmpeg_gnutls_prefix}/lib/pkgconfig")
set(_ffmpeg_gnutls_archives)
foreach(_library IN ITEMS gnutls hogweed nettle tasn1 gmp)
  list(APPEND _ffmpeg_gnutls_archives
       "${_ffmpeg_gnutls_prefix}/lib/lib${_library}.a")
endforeach()
set(_ffmpeg_gnutls_ready "${_ffmpeg_gnutls_prefix}/.ready")
set(_ffmpeg_gnutls_cached TRUE)
foreach(
  _ffmpeg_gnutls_output
  IN
  ITEMS
  ${_ffmpeg_gnutls_archives}
  "${_ffmpeg_gnutls_ready}"
  "${_ffmpeg_gnutls_pkgconfig}/gnutls.pc"
  "${_ffmpeg_gnutls_prefix}/include/gnutls/gnutls.h")
  if(NOT EXISTS "${_ffmpeg_gnutls_output}")
    set(_ffmpeg_gnutls_cached FALSE)
  endif()
endforeach()
if(_ffmpeg_gnutls_cached)
  add_custom_target(ffmpeg-gnutls-ready)
  return()
endif()

if(ASCIICHAT_LLD_EXECUTABLE)
  set(_ffmpeg_gnutls_lld_flag "-fuse-ld=${ASCIICHAT_LLD_EXECUTABLE}")
else()
  set(_ffmpeg_gnutls_lld_flag "-fuse-ld=lld")
endif()
set(_ffmpeg_gnutls_ldflags "-L${_ffmpeg_gnutls_prefix}/lib")
# GMP's GMP_PROG_CC_WORKS probe compiles and links conftest.c using $CC $CFLAGS
# $CPPFLAGS without $LDFLAGS. Provide a thin wrapper so link-mode invocations
# still receive the musl CRT/stdlib flags on both amd64 and arm64.
set(_ffmpeg_gnutls_cc_wrapper "${_ffmpeg_gnutls_prefix}/bin/musl-cc.sh")
file(MAKE_DIRECTORY "${_ffmpeg_gnutls_prefix}/bin")
file(
  WRITE "${_ffmpeg_gnutls_cc_wrapper}"
  "#!/bin/sh
case \" \$* \" in
  *\" -c \"*|*\" -E \"*|*\" -S \"*|*\" -M \"*|*\" -MM \"*|*\" --version \"*|*\" -v \"*)
    exec \"${ASCIICHAT_CLANG_EXECUTABLE}\" \"\$@\"
    ;;
  *)
    exec \"${ASCIICHAT_CLANG_EXECUTABLE}\" \"\$@\" ${_ffmpeg_gnutls_lld_flag} ${MUSL_DEP_LDFLAGS} -lc -lm
    ;;
esac
")
file(
  CHMOD
  "${_ffmpeg_gnutls_cc_wrapper}"
  PERMISSIONS
  OWNER_READ
  OWNER_WRITE
  OWNER_EXECUTE
  GROUP_READ
  GROUP_EXECUTE
  WORLD_READ
  WORLD_EXECUTE)

function(_asciichat_ffmpeg_tls_project name url sha256)
  cmake_parse_arguments(
    PARSE_ARGV 3 _tls "" ""
    "ARCHIVES;DEPENDS;OPTIONS;BUILD_TARGETS;INSTALL_TARGETS")
  if(NOT _tls_INSTALL_TARGETS)
    set(_tls_INSTALL_TARGETS install)
  endif()
  list(TRANSFORM _tls_ARCHIVES PREPEND "${_ffmpeg_gnutls_prefix}/lib/")
  externalproject_add(
    ffmpeg-${name}
    PREFIX
      "${DEPENDENCY_CACHE_BUILD_DIR}/${name}/${_ffmpeg_gnutls_identity}/build"
    SOURCE_DIR "${DEPENDENCY_CACHE_SRC_DIR}/${name}"
    URL "${url}"
    URL_HASH "SHA256=${sha256}"
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    CONFIGURE_COMMAND
      "${CMAKE_COMMAND}"
      -E
      env
      "CC=${_ffmpeg_gnutls_cc_wrapper}"
      "CFLAGS=${MUSL_KERNEL_CFLAGS} -O2 -std=gnu17"
      "CPPFLAGS=-I${_ffmpeg_gnutls_prefix}/include"
      "LDFLAGS=${_ffmpeg_gnutls_ldflags}"
      "PKG_CONFIG_PATH="
      "PKG_CONFIG_LIBDIR=${_ffmpeg_gnutls_pkgconfig}"
      <SOURCE_DIR>/configure
      "--host=${MUSL_TARGET}"
      "--prefix=${_ffmpeg_gnutls_prefix}"
      "--libdir=${_ffmpeg_gnutls_prefix}/lib"
      --enable-static
      --disable-shared
      ${_tls_OPTIONS}
    BUILD_COMMAND make ${_tls_BUILD_TARGETS}
    INSTALL_COMMAND make ${_tls_INSTALL_TARGETS}
    INSTALL_BYPRODUCTS ${_tls_ARCHIVES}
    DEPENDS ${_tls_DEPENDS}
    LOG_CONFIGURE TRUE
    LOG_BUILD TRUE
    LOG_INSTALL TRUE
    LOG_OUTPUT_ON_FAILURE TRUE)
endfunction()

_asciichat_ffmpeg_tls_project(
  gmp
  https://ftp.gnu.org/gnu/gmp/gmp-6.3.0.tar.xz
  a3c2b80201b89e68616f4ad30bc66aee4927c3ce50e33929ca819d5c43538898
  ARCHIVES
  libgmp.a
  OPTIONS
  --disable-cxx)
_asciichat_ffmpeg_tls_project(
  nettle
  https://ftp.gnu.org/gnu/nettle/nettle-3.10.2.tar.gz
  fe9ff51cb1f2abb5e65a6b8c10a92da0ab5ab6eaf26e7fc2b675c45f1fb519b5
  ARCHIVES
  libnettle.a
  libhogweed.a
  DEPENDS
  ffmpeg-gmp
  OPTIONS
  --disable-documentation
  BUILD_TARGETS
  libnettle.a
  libhogweed.a
  INSTALL_TARGETS
  install-here)
_asciichat_ffmpeg_tls_project(
  libtasn1
  https://ftp.gnu.org/gnu/libtasn1/libtasn1-4.21.0.tar.gz
  1d8a444a223cc5464240777346e125de51d8e6abf0b8bac742ac84609167dc87
  ARCHIVES
  libtasn1.a
  OPTIONS
  --disable-doc)
_asciichat_ffmpeg_tls_project(
  gnutls
  "https://www.gnupg.org/ftp/gcrypt/gnutls/v3.8/gnutls-${_ffmpeg_gnutls_version}.tar.xz"
  7e2d258071f5db9620aa7ff34259331d004f7beafa3eb18560cfaf60acfbf02a
  ARCHIVES
  libgnutls.a
  DEPENDS
  ffmpeg-nettle
  ffmpeg-libtasn1
  OPTIONS
  --disable-doc
  --disable-tools
  --disable-tests
  --disable-cxx
  --disable-nls
  --without-p11-kit
  --without-idn
  --without-tpm
  --without-tpm2
  --without-brotli
  --without-zlib
  --without-zstd
  --with-included-unistring
  --with-default-trust-store-file=/etc/ssl/certs/ca-certificates.crt)
add_custom_target(
  ffmpeg-gnutls-ready
  COMMAND "${CMAKE_COMMAND}" -E touch "${_ffmpeg_gnutls_ready}"
  DEPENDS ffmpeg-gnutls
  VERBATIM)
