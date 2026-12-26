include_guard(GLOBAL)
include(${CMAKE_SOURCE_DIR}/cmake/utils/DependencyTargets.cmake)

add_library(core-dependencies INTERFACE)

function(_asciichat_wrap_target canonical)
  if(TARGET "${canonical}")
    return()
  endif()
  foreach(_candidate IN LISTS ARGN)
    if(TARGET "${_candidate}")
      add_library("${canonical}" INTERFACE)
      target_link_libraries("${canonical}" INTERFACE "${_candidate}")
      return()
    endif()
  endforeach()
  # Package modules that have not yet migrated may still expose an absolute
  # archive path.  Convert that legacy result into the same interface-target
  # contract here; consumers never link the variable directly.
  set(_archives)
  foreach(_candidate IN LISTS ARGN)
    if(IS_ABSOLUTE "${_candidate}" OR EXISTS "${_candidate}")
      list(APPEND _archives "${_candidate}")
    endif()
  endforeach()
  if(_archives)
    add_library("${canonical}" INTERFACE)
    target_link_libraries("${canonical}" INTERFACE ${_archives})
    return()
  endif()
  message(FATAL_ERROR "Required dependency target is missing: ${canonical}")
endfunction()

_asciichat_wrap_target(portaudio portaudio portaudio_static)
_asciichat_wrap_target(opus Opus::opus opus)
_asciichat_wrap_target(fftw FFTW3::fftw3 fftw3 fftw3f)
_asciichat_wrap_target(fftw-float FFTW3::fftw3f fftw3f)
_asciichat_wrap_target(zstd zstd::libzstd zstd::zstd)
_asciichat_wrap_target(libsodium libsodium unofficial-sodium::sodium sodium)

foreach(
  _target
  IN
  ITEMS
  libuv
  portaudio
  opus
  fftw
  fftw-float
  zstd
  libsodium
  rnnoise)
  target_link_libraries(core-dependencies INTERFACE "${_target}")
endforeach()

if(TARGET rnp)
  target_link_libraries(core-dependencies INTERFACE rnp sqlite3)
endif()

if(TARGET libgpg-error)
  target_link_libraries(core-dependencies INTERFACE libgpg-error)
endif()

if(TARGET libassuan)
  target_link_libraries(core-dependencies INTERFACE libassuan)
endif()

if(TARGET libssh)
  target_link_libraries(core-dependencies INTERFACE libssh)
endif()

if(TARGET alsa)
  target_link_libraries(core-dependencies INTERFACE alsa)
endif()

# Canonical dependency contract.  Each dependency module may use a native
# imported target, a source-built target, or a package target internally; the
# rest of ascii-chat consumes only these stable names.
_asciichat_wrap_target(libplatform libplatform::libplatform)
_asciichat_wrap_target(libflags ${ASCIICHAT_LIBFLAGS_TARGET})
if(NOT EMSCRIPTEN)
  _asciichat_wrap_target(libuv)
  _asciichat_wrap_target(libgpg-error libgpg-error)
  _asciichat_wrap_target(libassuan libassuan)
  _asciichat_wrap_target(libssh libssh)
endif()
_asciichat_wrap_target(utf8proc utf8proc)
_asciichat_wrap_target(yyjson yyjson::yyjson yyjson)
_asciichat_wrap_target(pcre2)
_asciichat_wrap_target(sqlite3)
_asciichat_wrap_target(libwebsockets libwebsockets::libwebsockets websockets
                       websockets_shared)
_asciichat_wrap_target(libdatachannel libdatachannel)
_asciichat_wrap_target(miniupnpc)
_asciichat_wrap_target(freetype Freetype::Freetype PkgConfig::FREETYPE freetype)
if(NOT WIN32 AND NOT (PLATFORM_IOS AND NOT BUILD_EXECUTABLES))
  _asciichat_wrap_target(fontconfig PkgConfig::FONTCONFIG
                         ${FONTCONFIG_LINK_LIBRARIES})
endif()
_asciichat_wrap_target(vterm vterm PkgConfig::VTERM vterm)
_asciichat_wrap_target(openssl OpenSSL::SSL OpenSSL::Crypto)
_asciichat_wrap_target(bearssl)
if(PLATFORM_LINUX)
  if(TARGET systemd)
    _asciichat_wrap_target(systemd systemd)
  endif()
endif()
_asciichat_wrap_target(webrtc-aec3 webrtc_audio_processing)
_asciichat_wrap_target(ffmpeg)
_asciichat_wrap_target(x264 x264::x264)
_asciichat_wrap_target(x265 x265::x265 x265-static)
_asciichat_wrap_target(bzip2 BZip2::BZip2)
_asciichat_wrap_target(expat EXPAT::EXPAT expat)
_asciichat_wrap_target(fftw fftw)
_asciichat_wrap_target(fftw-float fftw-float)
_asciichat_wrap_target(gotel gotel::gotel gotel)
_asciichat_wrap_target(ngtcp2 ngtcp2 ngtcp2_static ngtcp2)
_asciichat_wrap_target(nghttp3 nghttp3 nghttp3)
_asciichat_wrap_target(quic quic)
_asciichat_wrap_target(zlib zlib ZLIB::ZLIB ZLIB::zlib)
_asciichat_wrap_target(zstd zstd zstd::libzstd)
_asciichat_wrap_target(libsodium libsodium)
_asciichat_wrap_target(opus opus)
if(NOT PLATFORM_IOS AND NOT EMSCRIPTEN)
  _asciichat_wrap_target(portaudio portaudio)
endif()
_asciichat_wrap_target(rnnoise rnnoise)

# Export the namespaced spelling alongside the historical target names.  The
# latter remain for compatibility with existing CMake consumers, while new
# code can use the same stable namespace for every ascii-chat dependency.
foreach(
  _dependency_name
  IN
  ITEMS
  libplatform
  libflags
  libuv
  libgpg-error
  libassuan
  libssh
  utf8proc
  yyjson
  pcre2
  sqlite3
  libwebsockets
  libdatachannel
  miniupnpc
  freetype
  fontconfig
  vterm
  openssl
  bearssl
  systemd
  webrtc-aec3
  ffmpeg
  x264
  x265
  bzip2
  expat
  fftw
  fftw-float
  gotel
  ngtcp2
  nghttp3
  quic
  zlib
  zstd
  libsodium
  opus
  rnnoise
  abseil
  portaudio
  icu
  ctoon
  nghttp2
  mimalloc
  mdns
  tomlc17)
  if(TARGET "${_dependency_name}")
    _asciichat_publish_dependency_alias("${_dependency_name}"
                                        "${_dependency_name}")
  endif()
endforeach()

if(NOT TARGET abseil)
  add_library(abseil INTERFACE)
  foreach(_absl_target IN ITEMS absl::base absl::strings absl::synchronization)
    if(TARGET "${_absl_target}")
      target_link_libraries(abseil INTERFACE "${_absl_target}")
    endif()
  endforeach()
endif()

if(NOT TARGET openssl)
  add_library(openssl INTERFACE)
  target_link_libraries(openssl INTERFACE OpenSSL::SSL OpenSSL::Crypto)
endif()

# The aggregate is also the transitive closure for the executable.  Keep these
# module-owned targets here so static consumers cannot accidentally drop a
# dependency merely because its old *_LIBRARIES variable was empty.
foreach(
  _target
  IN
  ITEMS
  icu
  ctoon
  ffmpeg
  quic
  ngtcp2
  ngtcp2
  ngtcp2_static
  ngtcp2_crypto_ossl_static
  nghttp3
  nghttp3
  gotel
  gotel::gotel
  gotel
  gotel-pcre2
  gotel-sqlite
  utf8proc
  utf8proc
  libplatform-utf8proc
  libflags
  libflags::flags
  nghttp2
  nghttp2::nghttp2
  nghttp2
  nghttp2_static
  vcpkg-nghttp2
  webrtc-aec3
  webrtc_audio_processing
  vterm
  miniupnpc
  libgpg-error
  libassuan
  libssh
  libdatachannel
  libwebsockets
  freetype
  fontconfig
  openssl
  bearssl
  sqlite3
  pcre2
  libsodium
  zstd
  portaudio
  opus
  ffmpeg
  mimalloc)
  if(TARGET "${_target}")
    target_link_libraries(core-dependencies INTERFACE "${_target}")
  endif()
endforeach()

if(TARGET libexecinfo)
  target_link_libraries(core-dependencies INTERFACE libexecinfo)
endif()
