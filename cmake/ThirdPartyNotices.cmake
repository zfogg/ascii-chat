# Generate notices for third-party code redistributed by ascii-chat.
#
# The generated files are deliberately build artifacts.  CMake's configure_file
# and file(GENERATE) operations only update their outputs when their contents
# change, which keeps package builds quiet and avoids needless rebuilds.

if(NOT DEFINED ASCIICHAT_SOURCE_DIR)
  set(ASCIICHAT_SOURCE_DIR "${CMAKE_SOURCE_DIR}")
endif()

set(ASCIICHAT_THIRD_PARTY_LICENSE_DIR
    "${CMAKE_BINARY_DIR}/share/doc/ascii-chat/third-party"
    CACHE PATH "Generated third-party license directory")
set(ASCIICHAT_THIRD_PARTY_NOTICE_FILE
    "${CMAKE_BINARY_DIR}/share/doc/ascii-chat/THIRD-PARTY-NOTICES.txt"
    CACHE FILEPATH "Generated third-party notices file")

set(_ASCIICHAT_THIRD_PARTY_ENTRIES)

function(ascii_chat_add_third_party)
  cmake_parse_arguments(ARG "" "NAME;VERSION;LICENSE;LICENSE_FILE;SOURCE_URL" ""
                        ${ARGN})

  foreach(_required NAME VERSION LICENSE LICENSE_FILE SOURCE_URL)
    if(NOT ARG_${_required})
      message(FATAL_ERROR "ascii_chat_add_third_party requires ${_required}")
    endif()
  endforeach()
  if(NOT EXISTS "${ARG_LICENSE_FILE}")
    message(
      FATAL_ERROR "Third-party license file does not exist: ${ARG_LICENSE_FILE}"
    )
  endif()

  get_filename_component(_license_name "${ARG_LICENSE_FILE}" NAME)
  string(MAKE_C_IDENTIFIER "${ARG_NAME}" _safe_name)
  set(_destination
      "${ASCIICHAT_THIRD_PARTY_LICENSE_DIR}/${_safe_name}-${_license_name}")
  configure_file("${ARG_LICENSE_FILE}" "${_destination}" COPYONLY)

  file(SHA256 "${ARG_LICENSE_FILE}" _license_hash)
  string(
    APPEND
    _ASCIICHAT_THIRD_PARTY_ENTRIES
    "Component: ${ARG_NAME}\n"
    "Version: ${ARG_VERSION}\n"
    "License: ${ARG_LICENSE}\n"
    "Source: ${ARG_SOURCE_URL}\n"
    "License file: third-party/${_safe_name}-${_license_name}\n"
    "License SHA256: ${_license_hash}\n\n")
  set(_ASCIICHAT_THIRD_PARTY_ENTRIES "${_ASCIICHAT_THIRD_PARTY_ENTRIES}"
      PARENT_SCOPE)
  set(_ASCIICHAT_THIRD_PARTY_COMPONENTS
      "${_ASCIICHAT_THIRD_PARTY_COMPONENTS};${ARG_NAME}"
      PARENT_SCOPE)
endfunction()

# These entries cover the vendored components used by the application and SDK.
# The vcpkg section below adds the complete copyright inventory for the selected
# build triplet, including statically linked ports.
ascii_chat_add_third_party(
  NAME
  bearssl
  VERSION
  "0.6"
  LICENSE
  "MIT"
  LICENSE_FILE
  "${ASCIICHAT_SOURCE_DIR}/deps/ascii-chat-deps/bearssl/LICENSE.txt"
  SOURCE_URL
  "https://www.bearssl.org/")
ascii_chat_add_third_party(
  NAME
  libplatform
  VERSION
  "git submodule"
  LICENSE
  "MIT"
  LICENSE_FILE
  "${ASCIICHAT_SOURCE_DIR}/deps/ascii-chat-deps/libplatform/LICENSE"
  SOURCE_URL
  "https://github.com/zfogg/libplatform")
ascii_chat_add_third_party(
  NAME
  gotel
  VERSION
  "git submodule"
  LICENSE
  "See bundled license text"
  LICENSE_FILE
  "${ASCIICHAT_SOURCE_DIR}/deps/ascii-chat-deps/gotel/LICENSE"
  SOURCE_URL
  "https://github.com/zfogg/gotel")
ascii_chat_add_third_party(
  NAME
  libsodium-bcrypt-pbkdf
  VERSION
  "vendored"
  LICENSE
  "ISC"
  LICENSE_FILE
  "${ASCIICHAT_SOURCE_DIR}/deps/ascii-chat-deps/libsodium-bcrypt-pbkdf/LICENSE"
  SOURCE_URL
  "https://github.com/zfogg/libsodium-bcrypt-pbkdf")
if(TARGET asciichat-rnp)
  # RNP is the direct dependency. Keep its bundled providers' copyright
  # and license terms together with RNP's license when redistributing them.
  include(FetchContent)
  fetchcontent_getproperties(rnp SOURCE_DIR _rnp_source)
  fetchcontent_getproperties(json-c SOURCE_DIR _json_c_source)
  set(_rnp_license_sources
      "${_rnp_source}/LICENSE.md" "${_rnp_source}/LICENSE-OCB.md"
      "${_rnp_source}/src/libsexpp/LICENSE.md"
      "${_json_c_source}/COPYING")
  if(MSVC OR CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC")
    fetchcontent_getproperties(dirent SOURCE_DIR _dirent_source)
    list(APPEND _rnp_license_sources "${_dirent_source}/LICENSE")
  endif()
  set_property(
    DIRECTORY
    APPEND
    PROPERTY CMAKE_CONFIGURE_DEPENDS ${_rnp_license_sources})
  set(_rnp_license_text "")
  foreach(_rnp_license IN LISTS _rnp_license_sources)
    file(READ "${_rnp_license}" _rnp_license_part)
    string(APPEND _rnp_license_text "${_rnp_license_part}\n\n")
  endforeach()
  set(_rnp_license_bundle "${CMAKE_CURRENT_BINARY_DIR}/RNP-LICENSES.txt")
  file(
    CONFIGURE
    OUTPUT "${_rnp_license_bundle}"
    CONTENT "${_rnp_license_text}"
    @ONLY)
  ascii_chat_add_third_party(
    NAME
    rnp
    VERSION
    "0.18.1"
    LICENSE
    "See bundled license text"
    LICENSE_FILE
    "${_rnp_license_bundle}"
    SOURCE_URL
    "https://github.com/rnpgp/rnp")
endif()

if(TARGET whisper AND NOT whisper_DIR)
  include(FetchContent)
  fetchcontent_getproperties(whisper.cpp SOURCE_DIR _whisper_source_dir)
  ascii_chat_add_third_party(
    NAME
    whisper.cpp
    VERSION
    "1.9.6"
    LICENSE
    "MIT"
    LICENSE_FILE
    "${_whisper_source_dir}/LICENSE"
    SOURCE_URL
    "https://github.com/ggml-org/whisper.cpp")
endif()

ascii_chat_add_third_party(
  NAME
  mdns
  VERSION
  "1.4.3"
  LICENSE
  "Public domain"
  LICENSE_FILE
  "${ASCIICHAT_SOURCE_DIR}/deps/ascii-chat-deps/mdns/LICENSE"
  SOURCE_URL
  "https://github.com/mjansson/mdns")
ascii_chat_add_third_party(
  NAME
  sokol
  VERSION
  "vendored"
  LICENSE
  "zlib"
  LICENSE_FILE
  "${ASCIICHAT_SOURCE_DIR}/deps/ascii-chat-deps/sokol/LICENSE"
  SOURCE_URL
  "https://github.com/floooh/sokol")
ascii_chat_add_third_party(
  NAME
  tomlc17
  VERSION
  "vendored"
  LICENSE
  "MIT"
  LICENSE_FILE
  "${ASCIICHAT_SOURCE_DIR}/deps/ascii-chat-deps/tomlc17/LICENSE"
  SOURCE_URL
  "https://github.com/cktan/tomlc17")
ascii_chat_add_third_party(
  NAME
  uthash
  VERSION
  "vendored"
  LICENSE
  "BSD-1-Clause"
  LICENSE_FILE
  "${ASCIICHAT_SOURCE_DIR}/deps/ascii-chat-deps/uthash/LICENSE"
  SOURCE_URL
  "https://troydhanson.github.io/uthash/")
ascii_chat_add_third_party(
  NAME
  unicode-script-data
  VERSION
  "17.0.0"
  LICENSE
  "Unicode-3.0"
  LICENSE_FILE
  "${ASCIICHAT_SOURCE_DIR}/share/third-party/unicode-LICENSE.txt"
  SOURCE_URL
  "https://www.unicode.org/Public/17.0.0/ucd/Scripts.txt")
ascii_chat_add_third_party(
  NAME
  utf8proc
  VERSION
  "git submodule"
  LICENSE
  "MIT"
  LICENSE_FILE
  "${ASCIICHAT_SOURCE_DIR}/deps/ascii-chat-deps/utf8proc/LICENSE.md"
  SOURCE_URL
  "https://github.com/JuliaStrings/utf8proc")
ascii_chat_add_third_party(
  NAME
  yyjson
  VERSION
  "git submodule"
  LICENSE
  "MIT"
  LICENSE_FILE
  "${ASCIICHAT_SOURCE_DIR}/deps/ascii-chat-deps/yyjson/LICENSE"
  SOURCE_URL
  "https://github.com/ibireme/yyjson")
ascii_chat_add_third_party(
  NAME
  cyaml
  VERSION
  "v0.1.4"
  LICENSE
  "MIT"
  LICENSE_FILE
  "${ASCIICHAT_SOURCE_DIR}/deps/ascii-chat-deps/cyaml/LICENSE"
  SOURCE_URL
  "https://github.com/andrewmd5/cyaml")
ascii_chat_add_third_party(
  NAME
  libfacedetection
  VERSION
  "git submodule"
  LICENSE
  "BSD-3-Clause"
  LICENSE_FILE
  "${ASCIICHAT_SOURCE_DIR}/deps/ascii-chat-deps/libfacedetection/LICENSE"
  SOURCE_URL
  "https://github.com/ShiqiYu/libfacedetection")
ascii_chat_add_third_party(
  NAME
  nghttp3
  VERSION
  "git submodule"
  LICENSE
  "MIT"
  LICENSE_FILE
  "${ASCIICHAT_SOURCE_DIR}/deps/ascii-chat-deps/nghttp3/COPYING"
  SOURCE_URL
  "https://github.com/ngtcp2/nghttp3")
ascii_chat_add_third_party(
  NAME
  ngtcp2
  VERSION
  "git submodule"
  LICENSE
  "MIT"
  LICENSE_FILE
  "${ASCIICHAT_SOURCE_DIR}/deps/ascii-chat-deps/ngtcp2/COPYING"
  SOURCE_URL
  "https://github.com/ngtcp2/ngtcp2")
ascii_chat_add_third_party(
  NAME
  rnnoise
  VERSION
  "git submodule"
  LICENSE
  "BSD-3-Clause"
  LICENSE_FILE
  "${ASCIICHAT_SOURCE_DIR}/deps/ascii-chat-deps/rnnoise/COPYING"
  SOURCE_URL
  "https://github.com/xiph/rnnoise")
ascii_chat_add_third_party(
  NAME
  x265
  VERSION
  "git submodule"
  LICENSE
  "GPL-2.0-or-later"
  LICENSE_FILE
  "${ASCIICHAT_SOURCE_DIR}/deps/ascii-chat-deps/x265/COPYING"
  SOURCE_URL
  "https://bitbucket.org/multicoreware/x265_git")
ascii_chat_add_third_party(
  NAME
  fftw
  VERSION
  "3.3.10"
  LICENSE
  "GPL-2.0-or-later"
  LICENSE_FILE
  "${ASCIICHAT_SOURCE_DIR}/docs/third-party/FFTW-COPYING.txt"
  SOURCE_URL
  "https://www.fftw.org/")

# Licenses for project-managed source dependencies that do not carry a license
# file in this repository are vendored under share/third-party.  Keeping these
# files in the source tree makes source archives and offline package builds
# self-contained.
set(_ASCIICHAT_VENDORED_LICENSES
    "abseil|20240116.2|Apache-2.0|abseil-LICENSE.md|https://github.com/abseil/abseil-cpp"
    "alsa|project-pinned|LGPL-2.1-or-later|alsa-COPYING|https://github.com/alsa-project/alsa-lib"
    "bzip2|project-pinned|bzip2|bzip2-LICENSE|https://sourceware.org/bzip2"
    "ffmpeg|project-pinned|LGPL-2.1-or-later|ffmpeg-COPYING.LGPLv2.1|https://ffmpeg.org"
    "fontconfig|2.14.2|MIT|fontconfig-COPYING|https://www.freedesktop.org/wiki/Software/Fontconfig"
    "freetype|2.13.3|FTL OR GPL-2.0-or-later|freetype-LICENSE.TXT|https://freetype.org"
    "libdatachannel|project-pinned|MPL-2.0|libdatachannel-LICENSE|https://github.com/paullouisageneau/libdatachannel"
    "libuv|1.51.0|MIT|libuv-LICENSE|https://github.com/libuv/libuv"
    "libvterm|0.3.3|MIT|libvterm-LICENSE|https://github.com/neovim/libvterm"
    "libwebsockets|project-pinned|MIT|libwebsockets-LICENSE|https://github.com/warmcat/libwebsockets"
    "mimalloc|project-pinned|MIT|mimalloc-LICENSE|https://github.com/microsoft/mimalloc"
    "miniupnpc|2.2.7|BSD-3-Clause|miniupnpc-LICENSE|https://github.com/miniupnp/miniupnp"
    "nghttp2|project-pinned|MIT|nghttp2-COPYING|https://github.com/nghttp2/nghttp2"
    "openssl|system-or-project-pinned|Apache-2.0|openssl-LICENSE.txt|https://www.openssl.org"
    "opus|1.5.2|BSD-3-Clause|opus-COPYING|https://opus-codec.org"
    "pcre2|10.47|BSD-3-Clause|pcre2-LICENCE.md|https://github.com/PCRE2Project/pcre2"
    "portaudio|19.7.0|MIT|portaudio-LICENSE.txt|https://github.com/PortAudio/portaudio"
    "sqlite3|3.54.1|Public domain|sqlite3-public-domain.txt|https://www.sqlite.org"
    "sqlite3mc|2.7.1|MIT|sqlite3mc-LICENSE|https://github.com/utelle/SQLite3MultipleCiphers"
    "systemd|project-pinned|LGPL-2.1-or-later|systemd-LICENSE.LGPL2.1|https://github.com/systemd/systemd"
    "x264|stable snapshot|GPL-2.0-or-later|x264-COPYING|https://code.videolan.org/videolan/x264"
    "zlib|project-pinned|Zlib|zlib-LICENSE|https://zlib.net"
    "zstd|project-pinned|BSD-3-Clause|zstd-LICENSE|https://github.com/facebook/zstd"
)
if(USE_MUSL)
  list(
    APPEND _ASCIICHAT_VENDORED_LICENSES
    "gmp|6.3.0|GPL-2.0-or-later OR LGPL-3.0-or-later|GPL-2.0.txt|https://gmplib.org"
    "gnutls|3.8.14|LGPL-2.1-or-later|LGPL-2.1.txt|https://www.gnutls.org"
    "libtasn1|4.21.0|LGPL-2.1-or-later|LGPL-2.1.txt|https://www.gnu.org/software/libtasn1"
    "nettle|3.10.2|GPL-2.0-or-later OR LGPL-3.0-or-later|GPL-2.0.txt|https://www.lysator.liu.se/~nisse/nettle"
  )
endif()
foreach(_license_spec IN LISTS _ASCIICHAT_VENDORED_LICENSES)
  string(REPLACE "|" ";" _license_parts "${_license_spec}")
  list(GET _license_parts 0 _license_component)
  list(GET _license_parts 1 _license_version)
  list(GET _license_parts 2 _license_expression)
  list(GET _license_parts 3 _license_file)
  list(GET _license_parts 4 _license_url)
  ascii_chat_add_third_party(
    NAME
    "${_license_component}"
    VERSION
    "${_license_version}"
    LICENSE
    "${_license_expression}"
    LICENSE_FILE
    "${ASCIICHAT_SOURCE_DIR}/share/third-party/${_license_file}"
    SOURCE_URL
    "${_license_url}")
endforeach()

# Keep the runtime/SDK inventory explicit.  Host-only build tools such as
# Recast and mmmbed are not redistributed by the application packages.
set(_ASCIICHAT_REQUIRED_THIRD_PARTY_COMPONENTS
    alsa
    abseil
    bearssl
    bzip2
    cyaml
    ffmpeg
    fontconfig
    freetype
    gotel
    libdatachannel
    libfacedetection
    libplatform
    libuv
    libvterm
    libwebsockets
    mdns
    mimalloc
    miniupnpc
    nghttp2
    nghttp3
    ngtcp2
    openssl
    opus
    pcre2
    portaudio
    rnnoise
    sokol
    sqlite3
    sqlite3mc
    systemd
    tomlc17
    uthash
    utf8proc
    x264
    x265
    yyjson
    zlib
    zstd)
if(USE_MUSL)
  list(APPEND _ASCIICHAT_REQUIRED_THIRD_PARTY_COMPONENTS gmp gnutls libtasn1
       nettle)
endif()
foreach(_required_component IN LISTS _ASCIICHAT_REQUIRED_THIRD_PARTY_COMPONENTS)
  list(FIND _ASCIICHAT_THIRD_PARTY_COMPONENTS "${_required_component}"
       _component_index)
  if(_component_index EQUAL -1)
    message(
      FATAL_ERROR
        "No third-party license entry registered for '${_required_component}'")
  endif()
endforeach()

# vcpkg exposes the license/attribution text for every installed port as a
# `share/<port>/copyright` file.  Include those files automatically so static
# package builds do not require a second hand-maintained dependency list.
if(DEFINED VCPKG_INSTALLED_DIR AND DEFINED VCPKG_TARGET_TRIPLET)
  file(GLOB _vcpkg_copyright_files
       "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share/*/copyright")
  foreach(_copyright_file IN LISTS _vcpkg_copyright_files)
    get_filename_component(_port_share_dir "${_copyright_file}" DIRECTORY)
    get_filename_component(_port_name "${_port_share_dir}" NAME)
    ascii_chat_add_third_party(
      NAME
      "vcpkg-${_port_name}"
      VERSION
      "vcpkg port"
      LICENSE
      "See bundled copyright file"
      LICENSE_FILE
      "${_copyright_file}"
      SOURCE_URL
      "https://github.com/microsoft/vcpkg")
  endforeach()
endif()

configure_file(
  "${ASCIICHAT_SOURCE_DIR}/cmake/THIRD-PARTY-NOTICES.txt.in"
  "${ASCIICHAT_THIRD_PARTY_NOTICE_FILE}"
  @ONLY)
