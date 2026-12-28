# =============================================================================
# FFmpeg Library Configuration
# =============================================================================
# Find FFmpeg libraries for media file decoding and encoding.
#
# Platform-specific dependency management:
#   - Windows: Uses vcpkg-provided FFmpeg
#   - iOS: Built from source with iOS cross-compilation
#   - musl: Built from source after its codec and GnuTLS dependencies
#   - Static Release (non-musl, non-Windows, ASCIICHAT_USE_SYSTEM_FFMPEG=OFF):
#       Built from source with minimal codec set
#   - Other builds: Uses system package manager (pkg-config)
# =============================================================================

include("${CMAKE_CURRENT_LIST_DIR}/../utils/ExternalDep.cmake")

set(FFMPEG_VERSION "7.1.3")
set(FFMPEG_HASH
    "f0bf043299db9e3caacb435a712fc541fbb07df613c4b893e8b77e67baf3adbe")
option(
  ASCIICHAT_USE_SYSTEM_FFMPEG
  "Use system FFmpeg when all required pkg-config modules are available" ON)

# FFmpeg's configure script needs pkg-config metadata for the same library
# the application already links. The upstream opus.pc can point at an install
# prefix even when ascii-chat builds Opus in its own build tree.
function(asciichat_ffmpeg_opus_pkgconfig output)
  if(TARGET Opus::opus)
    # A cache-backed imported target's SOURCE_DIR is the parent project, not
    # the Opus checkout. Use its public include interface instead.
    get_target_property(_opus_include Opus::opus INTERFACE_INCLUDE_DIRECTORIES)
    set(_opus_archive "$<TARGET_FILE:Opus::opus>")
    set(_opus_original_pc "")
    set(_opus_dependency Opus::opus)
  else()
    set(_opus_include "${_opus_header_include_dir}")
    get_target_property(_opus_archive opus INTERFACE_LINK_LIBRARIES)
    if(TARGET "${_opus_archive}")
      get_target_property(_opus_archive "${_opus_archive}"
                          INTERFACE_LINK_LIBRARIES)
    endif()
    list(GET _opus_archive 0 _opus_archive)
    set(_opus_dependency "${_opus_archive}")
    get_filename_component(_opus_lib_dir "${_opus_archive}" DIRECTORY)
    set(_opus_original_pc "${_opus_lib_dir}/pkgconfig/opus.pc")
  endif()
  set(_opus_version "Version: 0")
  if(EXISTS "${_opus_original_pc}")
    file(STRINGS "${_opus_original_pc}" _opus_version REGEX "^Version:")
  endif()
  set(_opus_pc "${DEPENDENCY_CACHE_BUILD_DIR}/ffmpeg/opus-pkgconfig/$<CONFIG>")
  file(
    GENERATE
    OUTPUT "${_opus_pc}/opus.pc"
    CONTENT
      "Name: Opus\nDescription: Opus library selected by ascii-chat\n${_opus_version}\nLibs: -L\"${_opus_pc}\" -lopus -lm\nCflags: -I\"${_opus_include}\"\n"
  )
  # FFmpeg separates -l options from linker flags and places only the former
  # after its test object. Limit -lopus to the archive selected by CMake.
  add_custom_command(
    OUTPUT "${_opus_pc}/libopus.a"
    COMMAND
      "${CMAKE_COMMAND}" -E create_symlink "${_opus_archive}"
      "${_opus_pc}/libopus.a"
    DEPENDS ${_opus_dependency}
    VERBATIM)
  add_custom_target(ffmpeg-opus DEPENDS "${_opus_pc}/libopus.a")
  set(${output} "${_opus_pc}" PARENT_SCOPE)
endfunction()

function(asciichat_configure_ffmpeg)
  set(FFMPEG_FOUND FALSE)
  set(FFMPEG_INCLUDE_DIRS)
  set(FFMPEG_LIBRARY_DIRS)
  set(FFMPEG_LIBRARIES)
  set(_asciichat_ffmpeg_sdk_archives)

  # ===========================================================================
  # Windows: Use vcpkg-provided FFmpeg
  # ===========================================================================
  if(WIN32)
    # The vcpkg FFmpeg port does not ship an FFMPEGConfig.cmake package. Find
    # its headers and libraries directly and expose the canonical project
    # target instead of asking CMake's package search to invent a config.
    find_path(
      FFMPEG_INCLUDE_DIR
      NAMES libavformat/avformat.h
      PATHS "${VCPKG_INCLUDE_PATH}"
      REQUIRED)
    set(_ffmpeg_lib_search_paths "${VCPKG_LIB_PATH}")
    if(VCPKG_LIB_SEARCH_PATHS)
      set(_ffmpeg_lib_search_paths ${VCPKG_LIB_SEARCH_PATHS})
    endif()
    set(_ffmpeg_windows_libs)
    foreach(_ffmpeg_lib avformat avcodec avutil swscale swresample)
      find_library(
        _ffmpeg_${_ffmpeg_lib}_library
        NAMES ${_ffmpeg_lib}
        PATHS ${_ffmpeg_lib_search_paths} NO_DEFAULT_PATH
        REQUIRED)
      list(APPEND _ffmpeg_windows_libs "${_ffmpeg_${_ffmpeg_lib}_library}")
    endforeach()
    if(VCPKG_TARGET_TRIPLET MATCHES "-static")
      find_library(
        _ffmpeg_x264_library
        NAMES x264 libx264
        PATHS "${VCPKG_LIB_PATH}"
        REQUIRED)
      find_library(
        _ffmpeg_x265_library
        NAMES x265 libx265 x265-static
        PATHS "${VCPKG_LIB_PATH}"
        REQUIRED)
      list(
        APPEND
        _ffmpeg_windows_libs
        "${_ffmpeg_x264_library}"
        "${_ffmpeg_x265_library}"
        opus
        zlib
        bcrypt
        mfplat
        mfuuid
        ole32
        user32
        ws2_32)
    endif()
    set(FFMPEG_INCLUDE_DIRS "${FFMPEG_INCLUDE_DIR}")
    # vcpkg's static FFmpeg enables the Windows Schannel backend.
    # Keep its system closure on the canonical target.
    set(FFMPEG_LIBRARIES ${_ffmpeg_windows_libs} secur32 strmiids)
    set(FFMPEG_FOUND TRUE)

    # ===========================================================================
    # Source-built FFmpeg (iOS, musl, and non-musl static Release)
    # ===========================================================================
  elseif(
    PLATFORM_IOS OR USE_MUSL OR
    (CMAKE_BUILD_TYPE STREQUAL "Release"
        AND NOT BUILD_SHARED_LIBS
        AND NOT ASCIICHAT_USE_SYSTEM_FFMPEG))
    file(SHA256 "${CMAKE_CURRENT_FUNCTION_LIST_FILE}" _ffmpeg_script_id)

    # Shared base configure flags across all source-built FFmpeg variants.
    set(_ffmpeg_configure_args
        "--prefix=<PREFIX>"
        --enable-static
        --disable-shared
        --enable-pic
        --disable-programs
        --disable-doc
        --disable-htmlpages
        --disable-manpages
        --disable-podpages
        --disable-txtpages
        --disable-debug
        --disable-autodetect
        --enable-gpl
        --enable-swscale
        --enable-swresample)

    set(_ffmpeg_project_args NO_DEFAULT_AUTOTOOLS_ARGS)
    set(_ffmpeg_cache_inputs "${_ffmpeg_script_id}")
    set(_ffmpeg_dependencies)
    set(_ffmpeg_pkgconfig_dirs)

    if(PLATFORM_IOS)
      message(
        STATUS
          "Configuring ${BoldBlue}FFmpeg${ColorReset} from source (iOS cross-compile)..."
      )
      if(NOT TARGET x265-stage OR NOT TARGET x265::x265)
        message(
          FATAL_ERROR "iOS FFmpeg requires the cache-backed x265 provider")
      endif()

      asciichat_ios_prepare_env(_ff_ios SINGLE_ARCH)
      get_target_property(_ffmpeg_x265_archive x265::x265 IMPORTED_LOCATION)
      list(APPEND _ffmpeg_cache_inputs "${_ffmpeg_x265_archive}"
           "${CMAKE_C_FLAGS}")

      include(ProcessorCount)
      processorcount(_ffmpeg_nproc)
      if(_ffmpeg_nproc EQUAL 0)
        set(_ffmpeg_nproc 4)
      endif()

      list(
        APPEND
        _ffmpeg_project_args
        SINGLE_ARCH
        ISOLATE_PKG_CONFIG
        PASS_ENV_TO_BUILD
        BUILD_COMMAND
        make
        "-j${_ffmpeg_nproc}")
      list(APPEND _ffmpeg_pkgconfig_dirs "${X265_PREFIX}/lib/pkgconfig")
      list(APPEND _ffmpeg_dependencies x265-stage)

      set(_ff_ios_min_flags
          "-arch ${_ff_ios_ARCH} ${_ff_ios_MIN_VERSION_FLAG}=${_ff_ios_MIN_VERSION}"
      )
      list(
        APPEND
        _ffmpeg_configure_args
        --enable-cross-compile
        --target-os=darwin
        "--arch=${_ff_ios_ARCH}"
        "--cc=${CMAKE_C_COMPILER}"
        "--sysroot=${_ff_ios_SDK_PATH}"
        "--extra-cflags=${_ff_ios_min_flags}"
        "--extra-ldflags=${_ff_ios_min_flags}"
        "--extra-libs=-lc++"
        --pkg-config-flags=--static
        --disable-asm
        --disable-inline-asm
        --enable-protocol=file,http,https,rtsp,rtmp,hls
        --enable-demuxer=mov,matroska,avi,gif,image2,mp3,wav,flac,ogg,hls
        --enable-decoder=h264,hevc,vp8,vp9,av1,mpeg4,png,gif,mjpeg,mp3,aac,flac,vorbis,opus,pcm_s16le
        --enable-encoder=hevc_videotoolbox,libx265
        --enable-libx265
        --enable-parser=h264,hevc,vp8,vp9,av1,mpeg4video,aac,mpegaudio)

    elseif(USE_MUSL)
      # FFmpeg has no upstream CMake build. It waits for the codec and TLS
      # targets.
      include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/FFmpegGnuTLS.cmake")
      asciichat_ffmpeg_opus_pkgconfig(_ffmpeg_opus_pkgconfig)
      file(SHA256 "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/X264.cmake"
           _ffmpeg_x264_script_id)
      set(_ffmpeg_opus_library "")
      if(TARGET Opus::opus)
        get_target_property(_ffmpeg_opus_library Opus::opus IMPORTED_LOCATION)
      endif()
      set(_ffmpeg_x265_library "")
      if(TARGET x265::x265)
        get_target_property(_ffmpeg_x265_library x265::x265 IMPORTED_LOCATION)
      endif()
      list(
        APPEND _ffmpeg_cache_inputs "${_ffmpeg_x264_script_id}"
        "${_ffmpeg_gnutls_identity}" "${_ffmpeg_opus_library}"
        "${_ffmpeg_x265_library}")

      set(_ffmpeg_include_dirs "${X264_PREFIX}/include")
      set(_ffmpeg_lib_dirs "${X264_PREFIX}/lib")
      list(APPEND _ffmpeg_pkgconfig_dirs "${_ffmpeg_opus_pkgconfig}"
           "${_ffmpeg_gnutls_pkgconfig}" "${X264_PREFIX}/lib/pkgconfig")
      set(_ffmpeg_codec_flags --enable-encoder=libx264 --enable-libx264)
      set(_ffmpeg_codec_link_targets x264::x264 opus)
      list(APPEND _ffmpeg_dependencies ffmpeg-gnutls-ready ffmpeg-opus)
      if(TARGET x264-build)
        list(APPEND _ffmpeg_dependencies x264-build)
      endif()
      # Use only the archives built for musl. The private pkg-config flags from
      # the Autotools builds also contain flags for linking their probe
      # programs.
      set(_ffmpeg_extra_libs -lm ${_ffmpeg_gnutls_archives})
      set(_ffmpeg_lang C)
      if(TARGET x265::x265)
        list(APPEND _ffmpeg_include_dirs "${X265_PREFIX}/include")
        list(APPEND _ffmpeg_lib_dirs "${X265_PREFIX}/lib")
        list(APPEND _ffmpeg_pkgconfig_dirs "${X265_PREFIX}/lib/pkgconfig")
        list(APPEND _ffmpeg_codec_flags --enable-encoder=libx265
             --enable-libx265)
        list(APPEND _ffmpeg_codec_link_targets x265::x265)
        list(APPEND _ffmpeg_dependencies x265-stage)
        set(_ffmpeg_lang CXX)
        foreach(_ffmpeg_runtime IN ITEMS ALPINE_LIBCXX_STATIC
                ALPINE_LIBCXXABI_STATIC ALPINE_LIBUNWIND_STATIC)
          if(NOT ${_ffmpeg_runtime})
            message(FATAL_ERROR "musl FFmpeg requires ${_ffmpeg_runtime}")
          endif()
          list(APPEND _ffmpeg_extra_libs "${${_ffmpeg_runtime}}")
        endforeach()
      endif()

      list(
        APPEND
        _ffmpeg_project_args
        ISOLATE_PKG_CONFIG
        PASS_ENV_TO_BUILD
        LANGUAGE
        "${_ffmpeg_lang}"
        INCLUDE_DIRS
        ${_ffmpeg_include_dirs}
        LIB_DIRS
        ${_ffmpeg_lib_dirs}
        EXTRA_CFLAGS
        -Dfcntl64=fcntl
        EXTRA_LIBS
        ${_ffmpeg_extra_libs}
        BUILD_COMMAND
        make
        -j1)

      list(
        APPEND
        _ffmpeg_configure_args
        "--cc=<CC>"
        "--extra-cflags=<CFLAGS>"
        "--extra-ldflags=<LDFLAGS>"
        "--extra-libs=<LIBS>"
        --disable-runtime-cpudetect
        --disable-x86asm
        --disable-inline-asm
        --enable-gnutls
        --enable-libopus
        --enable-encoder=libopus
        --enable-protocol=file,https
        --enable-demuxer=mov,matroska,avi,gif,image2
        --enable-decoder=h264,hevc,vp8,vp9,av1,mpeg4,png,gif,mjpeg
        ${_ffmpeg_codec_flags}
        --enable-parser=h264,hevc,vp8,vp9,av1,mpeg4video)

    else()
      set(_ffmpeg_arch_flags)
      if(EMSCRIPTEN)
        # Browser targets only decode media; avoid requiring host NASM and
        # native H.264/H.265 encoder packages in the Emscripten sysroot.
        set(_ffmpeg_arch_flags --disable-asm --disable-x86asm)
        set(_ffmpeg_codec_flags --enable-encoder=png,mjpeg,pcm_s16le)
        set(_ffmpeg_compression_flags --enable-zlib)
      elseif(CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64")
        # x86_64: Disable asm to avoid nasm/yasm dependency.
        set(_ffmpeg_arch_flags --disable-asm)
        set(_ffmpeg_codec_flags --enable-encoder=libx264,libx265
            --enable-libx264 --enable-libx265)
        set(_ffmpeg_compression_flags --enable-zlib --enable-bzlib)
      else()
        set(_ffmpeg_codec_flags --enable-encoder=libx264,libx265
            --enable-libx264 --enable-libx265)
        set(_ffmpeg_compression_flags --enable-zlib --enable-bzlib)
      endif()

      set(_ffmpeg_tls_flags)
      if(APPLE)
        set(_ffmpeg_hwaccel_flags --enable-videotoolbox --enable-audiotoolbox)
        set(_ffmpeg_tls_flags --enable-securetransport --enable-protocol=https)
      else()
        set(_ffmpeg_hwaccel_flags --disable-videotoolbox --disable-audiotoolbox)
      endif()

      if(NOT EMSCRIPTEN)
        asciichat_ffmpeg_opus_pkgconfig(_ffmpeg_opus_pkgconfig)
        list(APPEND _ffmpeg_pkgconfig_dirs "${_ffmpeg_opus_pkgconfig}")
        list(APPEND _ffmpeg_codec_flags --enable-libopus
             --enable-encoder=libopus)
        list(APPEND _ffmpeg_dependencies ffmpeg-opus)

        include(ProcessorCount)
        processorcount(_ffmpeg_nproc)
        if(_ffmpeg_nproc EQUAL 0)
          set(_ffmpeg_nproc 4)
        endif()
        list(
          APPEND _ffmpeg_project_args BUILD_COMMAND make "-j${_ffmpeg_nproc}")
      endif()

      # Note: FFmpeg has issues with ThinLTO on macOS (stack probing conflicts),
      # so use standard optimizations here. The main binary still uses LTO.
      list(APPEND _ffmpeg_project_args EXTRA_CFLAGS -fPIC -O3)

      list(
        APPEND
        _ffmpeg_configure_args
        "--extra-cflags=<CFLAGS>"
        ${_ffmpeg_hwaccel_flags}
        ${_ffmpeg_tls_flags}
        --enable-protocol=file
        --enable-demuxer=mov,matroska,avi,gif,image2,mp3,wav,flac,ogg
        --enable-decoder=h264,hevc,vp8,vp9,av1,mpeg4,png,gif,mjpeg,mp3,aac,flac,vorbis,opus,pcm_s16le
        ${_ffmpeg_codec_flags}
        --enable-parser=h264,hevc,vp8,vp9,av1,mpeg4video,aac,mpegaudio
        ${_ffmpeg_compression_flags}
        ${_ffmpeg_arch_flags})
    endif()

    if(_ffmpeg_pkgconfig_dirs)
      list(
        APPEND _ffmpeg_project_args PKG_CONFIG_DIRS ${_ffmpeg_pkgconfig_dirs})
    endif()
    if(_ffmpeg_dependencies)
      list(APPEND _ffmpeg_project_args DEPENDS ${_ffmpeg_dependencies})
    endif()

    asciichat_external_autotools_project(
      ffmpeg
      URL
      "https://ffmpeg.org/releases/ffmpeg-${FFMPEG_VERSION}.tar.xz"
      URL_HASH
      "SHA256=${FFMPEG_HASH}"
      PREFIX_VAR
      FFMPEG_PREFIX
      CACHE_INPUTS
      ${_ffmpeg_cache_inputs}
      ${_ffmpeg_project_args}
      CONFIGURE_ARGS
      ${_ffmpeg_configure_args}
      ARCHIVES
      libavformat.a
      libavcodec.a
      libavutil.a
      libswscale.a
      libswresample.a
      READY_FILES
      include/libavcodec/avcodec.h)

    set(FFMPEG_FOUND TRUE)
    set(FFMPEG_INCLUDE_DIRS "${FFMPEG_PREFIX}/include")

    set(_ffmpeg_archives
        "${FFMPEG_PREFIX}/lib/libavformat.a" "${FFMPEG_PREFIX}/lib/libavcodec.a"
        "${FFMPEG_PREFIX}/lib/libswscale.a"
        "${FFMPEG_PREFIX}/lib/libswresample.a"
        "${FFMPEG_PREFIX}/lib/libavutil.a")

    if(PLATFORM_IOS)
      set(FFMPEG_LIBRARIES
          ${_ffmpeg_archives}
          "-framework CoreFoundation"
          "-framework CoreMedia"
          "-framework CoreVideo"
          "-framework VideoToolbox"
          "-framework AudioToolbox"
          "-framework Security"
          "-liconv"
          "-lc++"
          x265::x265)
      set(_ffmpeg_mode_label "iOS cross-compile")
    elseif(USE_MUSL)
      # The defer parser consumes the compilation database before target-level
      # include propagation is available; make FFmpeg headers visible there too.
      add_compile_options("-I${FFMPEG_INCLUDE_DIRS}")
      # FFmpeg's static archives have mutual dependencies. A rescan group is
      # required for the musl release link to resolve all av* symbols.
      set(FFMPEG_LIBRARIES
          -Wl,--start-group ${_ffmpeg_archives} ${_ffmpeg_codec_link_targets}
          ${_ffmpeg_gnutls_archives} -Wl,--end-group)
      set(_ffmpeg_mode_label "musl")
    else()
      set(FFMPEG_LIBRARIES ${_ffmpeg_archives})
      # FFmpeg needs the same encoder libraries as the application.
      if(ASCIICHAT_MACOS_STATIC_SDK)
        set(_asciichat_ffmpeg_sdk_archives ${_ffmpeg_archives})
        list(APPEND FFMPEG_LIBRARIES x264 x265)
      else()
        find_package(PkgConfig QUIET)
        if(PKG_CONFIG_FOUND)
          pkg_check_modules(X264_PKG x264)
          pkg_check_modules(X265_PKG x265)
          list(APPEND FFMPEG_LIBRARIES ${X264_PKG_LDFLAGS} ${X265_PKG_LDFLAGS})
        endif()
      endif()
      if(NOT EMSCRIPTEN)
        list(APPEND FFMPEG_LIBRARIES opus)
      endif()
      # Compression libraries needed on all platforms (FFmpeg uses --enable-zlib
      # --enable-bzlib on native builds and --enable-zlib on Emscripten).
      list(APPEND FFMPEG_LIBRARIES "-lbz2" "-lz")
      if(APPLE)
        list(
          APPEND
          FFMPEG_LIBRARIES
          "-framework AudioToolbox"
          "-framework CoreMedia"
          "-framework CoreVideo"
          "-framework VideoToolbox"
          "-framework Security"
          "-framework CoreFoundation"
          "-framework CoreServices"
          "-liconv")
      endif()
      set(_ffmpeg_mode_label "static from source")
    endif()

    message(
      STATUS
        "${BoldGreen}✓${ColorReset} FFmpeg configured (${_ffmpeg_mode_label}): ${FFMPEG_PREFIX}/lib"
    )

    # ===========================================================================
    # Fallback: Use system pkg-config (dynamic linking)
    # ===========================================================================
  else()
    if(CMAKE_BUILD_TYPE STREQUAL "Debug")
      message(
        STATUS
          "Debug build: ${BoldBlue}FFmpeg${ColorReset} will use system libraries (fast development iteration)"
      )
    endif()
    message(STATUS "FFmpeg: Searching via pkg-config...")
    # Prefer a locally installed upstream FFmpeg (for example
    # /usr/local/ffmpeg-9.0.2) over an older distro package. Keep the normal
    # pkg-config search as the fallback so system installations elsewhere are
    # still supported without requiring PKG_CONFIG_PATH.
    file(GLOB _asciichat_local_ffmpeg_pc_dirs LIST_DIRECTORIES true
         "/usr/local/ffmpeg-*/lib*/pkgconfig")
    list(SORT _asciichat_local_ffmpeg_pc_dirs COMPARE NATURAL ORDER DESCENDING)
    foreach(_asciichat_ffmpeg_pc_dir IN LISTS _asciichat_local_ffmpeg_pc_dirs)
      if(EXISTS "${_asciichat_ffmpeg_pc_dir}/libavformat.pc")
        if(DEFINED ENV{PKG_CONFIG_PATH}
           AND NOT "$ENV{PKG_CONFIG_PATH}" STREQUAL "")
          set(ENV{PKG_CONFIG_PATH}
              "${_asciichat_ffmpeg_pc_dir}:$ENV{PKG_CONFIG_PATH}")
        else()
          set(ENV{PKG_CONFIG_PATH} "${_asciichat_ffmpeg_pc_dir}")
        endif()
        message(
          STATUS
            "FFmpeg: preferring local pkg-config directory ${_asciichat_ffmpeg_pc_dir}"
        )
        break()
      endif()
    endforeach()

    find_package(PkgConfig QUIET)
    if(NOT PkgConfig_FOUND)
      message(
        FATAL_ERROR
          "pkg-config is required to locate FFmpeg when no bundled FFmpeg is configured"
      )
    endif()

    pkg_check_modules(
      FFMPEG
      IMPORTED_TARGET
      GLOBAL
        libavformat "libavcodec>=59.63.100" libavutil libswscale libswresample)

    if(NOT FFMPEG_FOUND)
      message(STATUS "Install FFmpeg development libraries:")
      message(
        STATUS
          "  Debian/Ubuntu: sudo apt-get install libavformat-dev libavcodec-dev libavutil-dev libswscale-dev libswresample-dev"
      )
      message(STATUS "  Fedora/RHEL: sudo dnf install ffmpeg-devel")
      message(STATUS "  Arch Linux: sudo pacman -S ffmpeg")
      message(STATUS "  macOS: brew install ffmpeg")
      message(
        FATAL_ERROR
          "FFmpeg development libraries with libavcodec >= 59.63.100 are required"
      )
    endif()

    if(TARGET PkgConfig::FFMPEG)
      set(FFMPEG_LIBRARIES PkgConfig::FFMPEG)
    elseif(FFMPEG_LINK_LIBRARIES)
      set(FFMPEG_LIBRARIES ${FFMPEG_LINK_LIBRARIES})
    else()
      set(FFMPEG_LIBRARIES ${FFMPEG_LDFLAGS})
    endif()

    message(STATUS "${BoldGreen}✓${ColorReset} FFmpeg found:")
    message(STATUS "  - libavformat: ${FFMPEG_libavformat_VERSION}")
    message(STATUS "  - libavcodec: ${FFMPEG_libavcodec_VERSION}")
    message(STATUS "  - libavutil: ${FFMPEG_libavutil_VERSION}")
    message(STATUS "  - libswscale: ${FFMPEG_libswscale_VERSION}")
    message(STATUS "  - libswresample: ${FFMPEG_libswresample_VERSION}")
    message(STATUS "  - FFMPEG_LINK_LIBRARIES: ${FFMPEG_LINK_LIBRARIES}")
  endif()

  if(FFMPEG_FOUND AND NOT TARGET ffmpeg)
    add_library(ffmpeg INTERFACE IMPORTED GLOBAL)
    if(FFMPEG_INCLUDE_DIRS)
      set_property(
        TARGET ffmpeg
        PROPERTY INTERFACE_INCLUDE_DIRECTORIES "${FFMPEG_INCLUDE_DIRS}")
    endif()
    if(FFMPEG_LIBRARIES)
      set_property(
        TARGET ffmpeg
        PROPERTY INTERFACE_LINK_LIBRARIES "${FFMPEG_LIBRARIES}")
    endif()
    if(FFMPEG_LIBRARY_DIRS)
      set_property(
        TARGET ffmpeg
        PROPERTY INTERFACE_LINK_DIRECTORIES "${FFMPEG_LIBRARY_DIRS}")
    endif()
    if(_asciichat_ffmpeg_sdk_archives)
      set_property(
        TARGET ffmpeg
        PROPERTY
          INTERFACE_ASCIICHAT_SDK_ARCHIVES "${_asciichat_ffmpeg_sdk_archives}")
    endif()
  endif()
  if(TARGET ffmpeg-build AND TARGET ffmpeg)
    add_dependencies(ffmpeg ffmpeg-build)
  endif()
endfunction()

asciichat_configure_ffmpeg()
