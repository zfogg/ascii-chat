# =============================================================================
# FFmpeg Library Configuration
# =============================================================================
# Find FFmpeg libraries for media file decoding
#
# For iOS builds: Built from source with iOS cross-compilation
# For musl builds: Built from source after its codec dependencies
# For Release builds: Built from source with minimal codec set
# For other builds: Uses system package manager (pkg-config)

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
    get_target_property(_opus_archive asciichat-opus INTERFACE_LINK_LIBRARIES)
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
  add_custom_target(asciichat-ffmpeg-opus DEPENDS "${_opus_pc}/libopus.a")
  set(${output} "${_opus_pc}" PARENT_SCOPE)
endfunction()

function(asciichat_configure_ffmpeg)

  # iOS build: Build from source for iOS cross-compilation
  if(PLATFORM_IOS)
    message(
      STATUS
        "Configuring ${BoldBlue}FFmpeg${ColorReset} from source (iOS cross-compile)..."
    )

    include(ExternalProject)

    if(NOT TARGET asciichat-x265-stage OR NOT TARGET x265::x265)
      message(FATAL_ERROR "iOS FFmpeg requires the cache-backed x265 provider")
    endif()
    string(TOLOWER "${CMAKE_OSX_SYSROOT}" _ffmpeg_sysroot)
    if(BUILD_IOS_SIM OR _ffmpeg_sysroot MATCHES "iphonesimulator")
      set(IOS_SDK_NAME iphonesimulator)
      set(_ffmpeg_min_flag -mios-simulator-version-min)
    else()
      set(IOS_SDK_NAME iphoneos)
      set(_ffmpeg_min_flag -miphoneos-version-min)
    endif()
    execute_process(
      COMMAND xcrun --sdk "${IOS_SDK_NAME}" --show-sdk-path
      OUTPUT_VARIABLE IOS_SDK_PATH OUTPUT_STRIP_TRAILING_WHITESPACE
      COMMAND_ERROR_IS_FATAL ANY)
    set(_ffmpeg_arches "${CMAKE_OSX_ARCHITECTURES}")
    if(NOT _ffmpeg_arches)
      set(_ffmpeg_arches arm64)
    endif()
    list(LENGTH _ffmpeg_arches _ffmpeg_arch_count)
    if(NOT _ffmpeg_arch_count EQUAL 1)
      message(
        FATAL_ERROR "iOS FFmpeg requires one target architecture per cache")
    endif()
    list(GET _ffmpeg_arches 0 _ffmpeg_arch)
    if(CMAKE_OSX_DEPLOYMENT_TARGET)
      set(_ffmpeg_min_version "${CMAKE_OSX_DEPLOYMENT_TARGET}")
    else()
      set(_ffmpeg_min_version 16.0)
    endif()
    get_target_property(_ffmpeg_x265_archive x265-static IMPORTED_LOCATION)
    file(SHA256 "${CMAKE_CURRENT_FUNCTION_LIST_FILE}" _ffmpeg_integration_hash)
    string(
      SHA256 _ffmpeg_identity
      "${FFMPEG_VERSION}|${FFMPEG_HASH}|${IOS_SDK_PATH}|${_ffmpeg_arch}|${_ffmpeg_min_version}|${CMAKE_C_COMPILER}|${CMAKE_C_COMPILER_VERSION}|${CMAKE_C_FLAGS}|${_ffmpeg_x265_archive}|${_ffmpeg_integration_hash}"
    )
    string(SUBSTRING "${_ffmpeg_identity}" 0 16 _ffmpeg_identity)
    set(FFMPEG_PREFIX
        "${DEPENDENCY_CACHE_BUILD_DIR}/ffmpeg/${_ffmpeg_identity}/install")
    set(FFMPEG_BUILD_DIR
        "${DEPENDENCY_CACHE_BUILD_DIR}/ffmpeg/${_ffmpeg_identity}/build")
    set(_ffmpeg_env
        "${CMAKE_COMMAND}" -E env "PKG_CONFIG_PATH="
        "PKG_CONFIG_LIBDIR=${X265_PREFIX}/lib/pkgconfig" --)
    file(MAKE_DIRECTORY "${FFMPEG_PREFIX}/include")

    if(
      NOT
      EXISTS
      "${FFMPEG_PREFIX}/lib/libavformat.a"
      OR
      NOT
      EXISTS
      "${FFMPEG_PREFIX}/lib/libavcodec.a"
      OR
      NOT
      EXISTS
      "${FFMPEG_PREFIX}/lib/libavutil.a"
      OR
      NOT
      EXISTS
      "${FFMPEG_PREFIX}/lib/libswscale.a"
      OR
      NOT
      EXISTS
      "${FFMPEG_PREFIX}/lib/libswresample.a")

      message(
        STATUS "  FFmpeg libraries not found in cache, will build from source")

      externalproject_add(
        asciichat-ffmpeg-ios
        URL https://ffmpeg.org/releases/ffmpeg-${FFMPEG_VERSION}.tar.xz
        URL_HASH SHA256=${FFMPEG_HASH}
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SOURCE_DIR "${DEPENDENCY_CACHE_SRC_DIR}/ffmpeg/${FFMPEG_VERSION}"
        BINARY_DIR "${FFMPEG_BUILD_DIR}/work"
        PREFIX ${FFMPEG_BUILD_DIR}
        STAMP_DIR ${FFMPEG_BUILD_DIR}/stamps
        UPDATE_DISCONNECTED 1
        BUILD_ALWAYS 0
        CONFIGURE_COMMAND
          ${_ffmpeg_env}
          <SOURCE_DIR>/configure
          "--prefix=${FFMPEG_PREFIX}"
          --enable-cross-compile
          --target-os=darwin
          "--arch=${_ffmpeg_arch}"
          "--cc=${CMAKE_C_COMPILER}"
          "--sysroot=${IOS_SDK_PATH}"
          "--extra-cflags=-arch ${_ffmpeg_arch} ${_ffmpeg_min_flag}=${_ffmpeg_min_version}"
          "--extra-ldflags=-arch ${_ffmpeg_arch} ${_ffmpeg_min_flag}=${_ffmpeg_min_version}"
          "--extra-libs=-lc++"
          --pkg-config-flags=--static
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
          --disable-asm
          --disable-inline-asm
          --enable-gpl
          --enable-protocol=file,http,https,rtsp,rtmp,hls
          --enable-demuxer=mov,matroska,avi,gif,image2,mp3,wav,flac,ogg,hls
          --enable-decoder=h264,hevc,vp8,vp9,av1,mpeg4,png,gif,mjpeg,mp3,aac,flac,vorbis,opus,pcm_s16le
          --enable-encoder=hevc_videotoolbox,libx265
          --enable-libx265
          --enable-parser=h264,hevc,vp8,vp9,av1,mpeg4video,aac,mpegaudio
          --enable-swscale
          --enable-swresample
        BUILD_COMMAND ${_ffmpeg_env} make
        INSTALL_COMMAND ${_ffmpeg_env} make install
        DEPENDS asciichat-x265-stage
        BUILD_BYPRODUCTS
          ${FFMPEG_PREFIX}/lib/libavformat.a ${FFMPEG_PREFIX}/lib/libavcodec.a
          ${FFMPEG_PREFIX}/lib/libavutil.a ${FFMPEG_PREFIX}/lib/libswscale.a
          ${FFMPEG_PREFIX}/lib/libswresample.a
        LOG_DOWNLOAD TRUE
        LOG_CONFIGURE TRUE
        LOG_BUILD TRUE
        LOG_INSTALL TRUE
        LOG_OUTPUT_ON_FAILURE TRUE)
    else()
      message(
        STATUS
          "  ${BoldBlue}FFmpeg${ColorReset} libraries found in cache: ${BoldMagenta}${FFMPEG_PREFIX}/lib/libavformat.a${ColorReset}"
      )
      add_custom_target(asciichat-ffmpeg-ios)
    endif()

    set(FFMPEG_FOUND TRUE)
    set(FFMPEG_INCLUDE_DIRS "${FFMPEG_PREFIX}/include")
    # iOS frameworks needed for FFmpeg
    set(FFMPEG_LIBRARIES
        "${FFMPEG_PREFIX}/lib/libavformat.a"
        "${FFMPEG_PREFIX}/lib/libavcodec.a"
        "${FFMPEG_PREFIX}/lib/libavutil.a"
        "${FFMPEG_PREFIX}/lib/libswscale.a"
        "${FFMPEG_PREFIX}/lib/libswresample.a"
        "-framework CoreFoundation"
        "-framework CoreMedia"
        "-framework CoreVideo"
        "-framework VideoToolbox"
        "-framework AudioToolbox"
        "-framework Security"
        "-liconv"
        "-lc++"
        x265::x265)
    add_library(asciichat-ffmpeg INTERFACE IMPORTED GLOBAL)
    set_target_properties(
      asciichat-ffmpeg
      PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES "${FFMPEG_INCLUDE_DIRS}"
        INTERFACE_LINK_LIBRARIES "${FFMPEG_LIBRARIES}")
    add_dependencies(asciichat-ffmpeg asciichat-ffmpeg-ios)

    message(
      STATUS "${BoldGreen}✓${ColorReset} FFmpeg configured (iOS cross-compile):"
    )
    message(STATUS "  - libavformat: ${FFMPEG_PREFIX}/lib/libavformat.a")
    message(STATUS "  - libavcodec: ${FFMPEG_PREFIX}/lib/libavcodec.a")
    message(STATUS "  - libavutil: ${FFMPEG_PREFIX}/lib/libavutil.a")
    message(STATUS "  - libswscale: ${FFMPEG_PREFIX}/lib/libswscale.a")
    message(STATUS "  - libswresample: ${FFMPEG_PREFIX}/lib/libswresample.a")

    return()
  endif()

  # FFmpeg has no upstream CMake build. It waits for the codec and TLS targets.
  if(USE_MUSL)
    include(ExternalProject)
    include("${CMAKE_SOURCE_DIR}/cmake/deps/FFmpegGnuTLS.cmake")
    asciichat_ffmpeg_opus_pkgconfig(_ffmpeg_opus_pkgconfig)
    file(SHA256 "${CMAKE_CURRENT_FUNCTION_LIST_FILE}" _ffmpeg_musl_script_id)
    file(SHA256 "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/X264.cmake"
         _ffmpeg_x264_script_id)
    if(TARGET Opus::opus)
      get_target_property(_ffmpeg_opus_library Opus::opus IMPORTED_LOCATION)
    endif()
    if(TARGET x265::x265)
      get_target_property(_ffmpeg_x265_library x265::x265 IMPORTED_LOCATION)
    endif()
    string(
      SHA256 _ffmpeg_musl_identity
      "${_ffmpeg_musl_script_id}|${_ffmpeg_x264_script_id}|${FFMPEG_VERSION}|${FFMPEG_HASH}|${_ffmpeg_gnutls_identity}|${ASCIICHAT_CLANG_EXECUTABLE}|${CMAKE_C_COMPILER_VERSION}|${MUSL_TARGET}|${MUSL_KERNEL_CFLAGS}|${CMAKE_EXE_LINKER_FLAGS}|${_ffmpeg_opus_library}|${_ffmpeg_x265_library}"
    )
    string(SUBSTRING "${_ffmpeg_musl_identity}" 0 16 _ffmpeg_musl_identity)
    set(FFMPEG_PREFIX
        "${DEPENDENCY_CACHE_BUILD_DIR}/ffmpeg/${_ffmpeg_musl_identity}/install")
    set(_ffmpeg_musl_build
        "${DEPENDENCY_CACHE_BUILD_DIR}/ffmpeg/${_ffmpeg_musl_identity}/build")
    set(FFMPEG_INCLUDE_DIRS "${FFMPEG_PREFIX}/include")
    file(MAKE_DIRECTORY "${FFMPEG_INCLUDE_DIRS}")
    # The defer parser consumes the compilation database before target-level
    # include propagation is available; make FFmpeg headers visible there too.
    add_compile_options("-I${FFMPEG_INCLUDE_DIRS}")
    set(_ffmpeg_libs "-lm")
    if(TARGET x265::x265)
      foreach(_ffmpeg_runtime IN ITEMS ALPINE_LIBCXX_STATIC
              ALPINE_LIBCXXABI_STATIC ALPINE_LIBUNWIND_STATIC)
        if(NOT ${_ffmpeg_runtime})
          message(FATAL_ERROR "musl FFmpeg requires ${_ffmpeg_runtime}")
        endif()
        string(APPEND _ffmpeg_libs " ${${_ffmpeg_runtime}}")
      endforeach()
    endif()
    set(_ffmpeg_ldflags "-L${X264_PREFIX}/lib")
    # Use only the archives built for musl. The private pkg-config flags from
    # the Autotools builds also contain flags for linking their probe programs.
    string(JOIN " " _ffmpeg_tls_libs ${_ffmpeg_gnutls_archives})
    string(APPEND _ffmpeg_libs " ${_ffmpeg_tls_libs}")
    set(_ffmpeg_codec_includes "-I${X264_PREFIX}/include")
    set(_ffmpeg_pkgconfig_dirs "${_ffmpeg_opus_pkgconfig}"
        "${_ffmpeg_gnutls_pkgconfig}" "${X264_PREFIX}/lib/pkgconfig")
    set(_ffmpeg_codec_flags --enable-encoder=libx264 --enable-libx264)
    set(_ffmpeg_codec_link_targets x264::x264 asciichat-opus)
    set(_ffmpeg_dependencies asciichat-ffmpeg-gnutls-ready asciichat-ffmpeg-opus
    )
    if(TARGET asciichat-x264-musl)
      list(APPEND _ffmpeg_dependencies asciichat-x264-musl)
    endif()
    if(TARGET x265::x265)
      string(APPEND _ffmpeg_ldflags " -L${X265_PREFIX}/lib")
      string(APPEND _ffmpeg_codec_includes " -I${X265_PREFIX}/include")
      list(APPEND _ffmpeg_pkgconfig_dirs "${X265_PREFIX}/lib/pkgconfig")
      list(APPEND _ffmpeg_codec_flags --enable-encoder=libx265 --enable-libx265)
      list(APPEND _ffmpeg_codec_link_targets x265::x265)
      list(APPEND _ffmpeg_dependencies asciichat-x265-stage)
    endif()
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64|ARM64")
      string(APPEND _ffmpeg_ldflags " -mno-outline-atomics -nodefaultlibs")
      string(APPEND _ffmpeg_libs " ${MUSL_COMPILER_RT_PATH} -lc")
    endif()
    set(_ffmpeg_archives)
    foreach(_lib avformat avcodec avutil swscale swresample)
      list(APPEND _ffmpeg_archives "${FFMPEG_PREFIX}/lib/lib${_lib}.a")
    endforeach()
    set(_ffmpeg_musl_cached TRUE)
    foreach(
      _ffmpeg_output IN ITEMS ${_ffmpeg_archives} "${FFMPEG_PREFIX}/.ready"
      "${FFMPEG_PREFIX}/include/libavcodec/avcodec.h")
      if(NOT EXISTS "${_ffmpeg_output}")
        set(_ffmpeg_musl_cached FALSE)
      endif()
    endforeach()
    list(JOIN _ffmpeg_pkgconfig_dirs ":" _ffmpeg_pkgconfig)
    set(_ffmpeg_env
        "${CMAKE_COMMAND}" -E env "PKG_CONFIG_PATH="
        "PKG_CONFIG_LIBDIR=${_ffmpeg_pkgconfig}" --)
    if(_ffmpeg_musl_cached)
      add_custom_target(asciichat-ffmpeg-musl)
    else()
      externalproject_add(
        asciichat-ffmpeg-musl
        URL "https://ffmpeg.org/releases/ffmpeg-${FFMPEG_VERSION}.tar.xz"
        URL_HASH "SHA256=${FFMPEG_HASH}"
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SOURCE_DIR "${DEPENDENCY_CACHE_SRC_DIR}/ffmpeg"
        PREFIX "${_ffmpeg_musl_build}"
        CONFIGURE_COMMAND
          ${_ffmpeg_env}
          <SOURCE_DIR>/configure
          --prefix=${FFMPEG_PREFIX}
          --cc=${ASCIICHAT_CLANG_EXECUTABLE}
          "--extra-cflags=${MUSL_KERNEL_CFLAGS} ${ASCIICHAT_MUSL_TARGET_FLAG} -Dfcntl64=fcntl ${_ffmpeg_codec_includes}"
          "--extra-ldflags=${_ffmpeg_ldflags}"
          "--extra-libs=${_ffmpeg_libs}"
          --enable-static
          --disable-shared
          --enable-pic
          --disable-programs
          --disable-doc
          --disable-debug
          --disable-runtime-cpudetect
          --disable-autodetect
          --disable-x86asm
          --disable-inline-asm
          --enable-gpl
          --enable-gnutls
          --enable-libopus
          --enable-encoder=libopus
          --enable-protocol=file,https
          --enable-demuxer=mov,matroska,avi,gif,image2
          --enable-decoder=h264,hevc,vp8,vp9,av1,mpeg4,png,gif,mjpeg
          ${_ffmpeg_codec_flags}
          --enable-parser=h264,hevc,vp8,vp9,av1,mpeg4video
          --enable-swscale
          --enable-swresample
        BUILD_COMMAND ${_ffmpeg_env} make -j1
        INSTALL_COMMAND ${_ffmpeg_env} make install
        COMMAND "${CMAKE_COMMAND}" -E touch "${FFMPEG_PREFIX}/.ready"
        INSTALL_BYPRODUCTS ${_ffmpeg_archives}
        DEPENDS ${_ffmpeg_dependencies}
        LOG_CONFIGURE TRUE
        LOG_BUILD TRUE
        LOG_INSTALL TRUE
        LOG_OUTPUT_ON_FAILURE TRUE)
    endif()
    add_library(asciichat-ffmpeg INTERFACE IMPORTED GLOBAL)
    set_target_properties(
      asciichat-ffmpeg
      PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES "${FFMPEG_INCLUDE_DIRS}"
        # FFmpeg's static archives have mutual dependencies.  A rescan group
        # is required for the musl release link to resolve all av* symbols.
        INTERFACE_LINK_LIBRARIES
        "-Wl,--start-group;${_ffmpeg_archives};${_ffmpeg_codec_link_targets};${_ffmpeg_gnutls_archives};-Wl,--end-group"
    )
    add_dependencies(asciichat-ffmpeg asciichat-ffmpeg-musl)
    set(FFMPEG_LIBRARIES asciichat-ffmpeg)
    set(FFMPEG_FOUND TRUE)
    return()
  endif()

  # =============================================================================
  # Windows: Use vcpkg-provided FFmpeg
  # =============================================================================
  if(WIN32)
    # The vcpkg FFmpeg port does not ship an FFMPEGConfig.cmake package. Find
    # its headers and libraries directly and expose the canonical project
    # target instead of asking CMake's package search to invent a config.
    find_path(
      FFMPEG_INCLUDE_DIR
      NAMES libavformat/avformat.h
      PATHS "${VCPKG_INCLUDE_PATH}"
      REQUIRED)
    set(_ffmpeg_windows_libs)
    foreach(_ffmpeg_lib avformat avcodec avutil swscale swresample)
      find_library(
        _ffmpeg_${_ffmpeg_lib}_library
        NAMES ${_ffmpeg_lib}
        PATHS "${VCPKG_LIB_PATH}"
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
        asciichat-opus
        asciichat-zlib
        bcrypt
        mfplat
        mfuuid
        ole32
        user32
        ws2_32)
    endif()
    if(NOT TARGET asciichat-ffmpeg)
      add_library(asciichat-ffmpeg INTERFACE IMPORTED GLOBAL)
      set_target_properties(
        asciichat-ffmpeg
        PROPERTIES
          INTERFACE_INCLUDE_DIRECTORIES "${FFMPEG_INCLUDE_DIR}"
          # vcpkg's static FFmpeg enables the Windows Schannel backend.
          # Keep its system closure on the imported target.
          INTERFACE_LINK_LIBRARIES "${_ffmpeg_windows_libs};secur32;strmiids")
    endif()
    set(FFMPEG_INCLUDE_DIRS "${FFMPEG_INCLUDE_DIR}")
    set(FFMPEG_LIBRARIES asciichat-ffmpeg)
    set(FFMPEG_FOUND TRUE)
    return()
  endif()

  # =============================================================================
  # Release builds: Build FFmpeg from source when BUILD_SHARED_LIBS is OFF
  # =============================================================================
  # For portable Release builds (non-musl), compile FFmpeg from source with only
  # built-in codecs (no external codec dependencies like svt-av1, dav1d, x264,
  # x265, etc.)
  # Musl builds always compile everything from source via MuslDependencies.cmake
  # =============================================================================
  if(
    NOT
    USE_MUSL
    AND
    CMAKE_BUILD_TYPE
    STREQUAL
    "Release"
    AND
    NOT
    BUILD_SHARED_LIBS
    AND
    NOT
    ASCIICHAT_USE_SYSTEM_FFMPEG)
    include(ProcessorCount)
    processorcount(NPROC)
    if(NPROC EQUAL 0)
      set(NPROC 4)
    endif()

    set(_ffmpeg_cache_name ffmpeg-opus)
    if(APPLE)
      set(_ffmpeg_cache_name ffmpeg-securetransport-opus)
    endif()
    set(FFMPEG_PREFIX
        "${DEPENDENCY_CACHE_BUILD_DIR}/ffmpeg/${_ffmpeg_cache_name}/install")
    set(FFMPEG_BUILD_DIR
        "${DEPENDENCY_CACHE_BUILD_DIR}/ffmpeg/${_ffmpeg_cache_name}/build")
    set(FFMPEG_SOURCE_DIR
        "${DEPENDENCY_CACHE_SRC_DIR}/ffmpeg/ffmpeg-${FFMPEG_VERSION}")

    # Build FFmpeg if not cached
    if(
      NOT
      EXISTS
      "${FFMPEG_PREFIX}/lib/libavformat.a"
      OR
      NOT
      EXISTS
      "${FFMPEG_PREFIX}/lib/libavcodec.a"
      OR
      NOT
      EXISTS
      "${FFMPEG_PREFIX}/lib/libavutil.a"
      OR
      NOT
      EXISTS
      "${FFMPEG_PREFIX}/lib/libswscale.a"
      OR
      NOT
      EXISTS
      "${FFMPEG_PREFIX}/lib/libswresample.a")

      message(
        STATUS
          "${BoldYellow}FFmpeg${ColorReset} not found in cache, building from source..."
      )
      message(STATUS "  This takes about 1 minute on first build...")

      file(MAKE_DIRECTORY "${FFMPEG_BUILD_DIR}")
      file(MAKE_DIRECTORY "${DEPENDENCY_CACHE_SRC_DIR}/ffmpeg")

      # Download FFmpeg source
      set(FFMPEG_TARBALL "${FFMPEG_BUILD_DIR}/ffmpeg-${FFMPEG_VERSION}.tar.xz")
      if(NOT EXISTS "${FFMPEG_TARBALL}")
        message(STATUS "  Downloading FFmpeg ${FFMPEG_VERSION}...")
        set(FFMPEG_DOWNLOAD "${FFMPEG_TARBALL}.download")
        set(FFMPEG_DOWNLOAD_ERROR "download did not complete")
        foreach(FFMPEG_ATTEMPT RANGE 1 3)
          if(FFMPEG_ATTEMPT EQUAL 2)
            set(FFMPEG_DOWNLOAD_URL
                "https://mirrors.omnios.org/ffmpeg/ffmpeg-${FFMPEG_VERSION}.tar.xz"
            )
          else()
            set(FFMPEG_DOWNLOAD_URL
                "https://ffmpeg.org/releases/ffmpeg-${FFMPEG_VERSION}.tar.xz")
          endif()
          file(
            DOWNLOAD
            "${FFMPEG_DOWNLOAD_URL}"
            "${FFMPEG_DOWNLOAD}"
            TIMEOUT
            180
            INACTIVITY_TIMEOUT
            30
            STATUS
            DOWNLOAD_STATUS)
          list(GET DOWNLOAD_STATUS 0 STATUS_CODE)
          if(STATUS_CODE EQUAL 0)
            file(SHA256 "${FFMPEG_DOWNLOAD}" FFMPEG_ACTUAL_HASH)
            if(FFMPEG_ACTUAL_HASH STREQUAL FFMPEG_HASH)
              file(RENAME "${FFMPEG_DOWNLOAD}" "${FFMPEG_TARBALL}")
              break()
            endif()
            set(FFMPEG_DOWNLOAD_ERROR "SHA256 mismatch")
          else()
            list(GET DOWNLOAD_STATUS 1 FFMPEG_DOWNLOAD_ERROR)
          endif()
          file(REMOVE "${FFMPEG_DOWNLOAD}")
          message(
            WARNING
              "FFmpeg download attempt ${FFMPEG_ATTEMPT} failed: ${FFMPEG_DOWNLOAD_ERROR}"
          )
        endforeach()
        if(NOT EXISTS "${FFMPEG_TARBALL}")
          message(
            FATAL_ERROR
              "Failed to download FFmpeg after 3 attempts: ${FFMPEG_DOWNLOAD_ERROR}"
          )
        endif()
      endif()

      # Extract tarball
      if(NOT EXISTS "${FFMPEG_SOURCE_DIR}/configure")
        message(STATUS "  Extracting FFmpeg...")
        execute_process(
          COMMAND ${CMAKE_COMMAND} -E tar xJf "${FFMPEG_TARBALL}"
          WORKING_DIRECTORY "${DEPENDENCY_CACHE_SRC_DIR}/ffmpeg"
          RESULT_VARIABLE EXTRACT_RESULT)
        if(NOT EXTRACT_RESULT EQUAL 0)
          message(FATAL_ERROR "Failed to extract FFmpeg tarball")
        endif()
      endif()

      # Configure FFmpeg with minimal build (only built-in codecs, no external
      # deps)
      message(STATUS "  Configuring FFmpeg...")

      # Determine architecture-specific flags
      if(EMSCRIPTEN)
        # Browser targets only decode media; avoid requiring host NASM and
        # native H.264/H.265 encoder packages in the Emscripten sysroot.
        set(FFMPEG_ARCH_FLAGS --disable-asm --disable-x86asm)
        set(FFMPEG_CODEC_FLAGS --enable-encoder=png,mjpeg,pcm_s16le)
        set(FFMPEG_COMPRESSION_FLAGS --enable-zlib)
        message(
          STATUS "  Emscripten: disabling native asm and external encoders")
      elseif(CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64")
        # x86_64: Disable asm to avoid nasm/yasm dependency
        set(FFMPEG_ARCH_FLAGS --disable-asm)
        set(FFMPEG_CODEC_FLAGS --enable-encoder=libx264,libx265 --enable-libx264
            --enable-libx265)
        set(FFMPEG_COMPRESSION_FLAGS --enable-zlib --enable-bzlib)
        message(STATUS "  Architecture: x86_64 (disabling asm)")
      else()
        set(FFMPEG_ARCH_FLAGS "")
        set(FFMPEG_CODEC_FLAGS --enable-encoder=libx264,libx265 --enable-libx264
            --enable-libx265)
        set(FFMPEG_COMPRESSION_FLAGS --enable-zlib --enable-bzlib)
        message(STATUS "  Architecture: ${CMAKE_SYSTEM_PROCESSOR}")
      endif()

      # Platform-specific hardware acceleration flags
      if(APPLE)
        set(FFMPEG_HWACCEL_FLAGS --enable-videotoolbox --enable-audiotoolbox)
        set(FFMPEG_TLS_FLAGS --enable-securetransport --enable-protocol=https)
      else()
        set(FFMPEG_HWACCEL_FLAGS --disable-videotoolbox --disable-audiotoolbox)
      endif()

      # Pass through optimization flags for FFmpeg
      # Note: FFmpeg has issues with ThinLTO on macOS (stack probing conflicts),
      # so we use standard optimizations instead. The main binary still uses
      # LTO.
      set(FFMPEG_CFLAGS "-fPIC -O3")
      if(NOT EMSCRIPTEN)
        asciichat_ffmpeg_opus_pkgconfig(_ffmpeg_opus_pkgconfig)
        set(_ffmpeg_opus_env
            "${CMAKE_COMMAND}" -E env
            "PKG_CONFIG_PATH=${_ffmpeg_opus_pkgconfig}:$ENV{PKG_CONFIG_PATH}" --
        )
        list(
          APPEND FFMPEG_CODEC_FLAGS --enable-libopus --enable-encoder=libopus)
        set(_ffmpeg_opus_dependency asciichat-ffmpeg-opus)
      endif()

      externalproject_add(
        asciichat-ffmpeg-release
        SOURCE_DIR "${FFMPEG_SOURCE_DIR}"
        CONFIGURE_COMMAND
          ${_ffmpeg_opus_env}
          "${FFMPEG_SOURCE_DIR}/configure"
          --prefix=${FFMPEG_PREFIX}
          --enable-static
          --disable-shared
          --enable-pic
          --extra-cflags=${FFMPEG_CFLAGS}
          --disable-programs
          --disable-doc
          --disable-htmlpages
          --disable-manpages
          --disable-podpages
          --disable-txtpages
          --disable-debug
          --disable-autodetect
          --enable-gpl
          ${FFMPEG_HWACCEL_FLAGS}
          ${FFMPEG_TLS_FLAGS}
          --enable-protocol=file
          --enable-demuxer=mov,matroska,avi,gif,image2,mp3,wav,flac,ogg
          --enable-decoder=h264,hevc,vp8,vp9,av1,mpeg4,png,gif,mjpeg,mp3,aac,flac,vorbis,opus,pcm_s16le
          ${FFMPEG_CODEC_FLAGS}
          --enable-parser=h264,hevc,vp8,vp9,av1,mpeg4video,aac,mpegaudio
          --enable-swscale
          --enable-swresample
          ${FFMPEG_COMPRESSION_FLAGS}
          ${FFMPEG_ARCH_FLAGS}
        BUILD_COMMAND make -j${NPROC}
        INSTALL_COMMAND make install
        DEPENDS ${_ffmpeg_opus_dependency}
        BUILD_BYPRODUCTS
          ${FFMPEG_PREFIX}/lib/libavformat.a ${FFMPEG_PREFIX}/lib/libavcodec.a
          ${FFMPEG_PREFIX}/lib/libavutil.a ${FFMPEG_PREFIX}/lib/libswscale.a
          ${FFMPEG_PREFIX}/lib/libswresample.a
        LOG_CONFIGURE TRUE
        LOG_BUILD TRUE
        LOG_INSTALL TRUE
        LOG_OUTPUT_ON_FAILURE TRUE)
      message(
        STATUS
          "  ${BoldGreen}FFmpeg${ColorReset} build scheduled through ExternalProject"
      )
    else()
      message(
        STATUS
          "${BoldGreen}FFmpeg${ColorReset} found in cache: ${FFMPEG_PREFIX}/lib/libavformat.a"
      )
    endif()

    # Set FFmpeg variables
    set(FFMPEG_FOUND TRUE)
    set(FFMPEG_INCLUDE_DIRS "${FFMPEG_PREFIX}/include")

    # Static FFmpeg libraries + platform-specific dependencies
    set(FFMPEG_LIBRARIES
        "${FFMPEG_PREFIX}/lib/libavformat.a" "${FFMPEG_PREFIX}/lib/libavcodec.a"
        "${FFMPEG_PREFIX}/lib/libswscale.a"
        "${FFMPEG_PREFIX}/lib/libswresample.a"
        "${FFMPEG_PREFIX}/lib/libavutil.a")

    # FFmpeg needs the same encoder libraries as the application.
    if(ASCIICHAT_MACOS_STATIC_SDK)
      set(_asciichat_ffmpeg_sdk_archives ${FFMPEG_LIBRARIES})
      list(APPEND FFMPEG_LIBRARIES asciichat-x264 asciichat-x265)
    else()
      find_package(PkgConfig QUIET)
      if(PKG_CONFIG_FOUND)
        pkg_check_modules(X264_PKG x264)
        pkg_check_modules(X265_PKG x265)
        list(APPEND FFMPEG_LIBRARIES ${X264_PKG_LDFLAGS} ${X265_PKG_LDFLAGS})
      endif()
    endif()
    if(NOT EMSCRIPTEN)
      list(APPEND FFMPEG_LIBRARIES asciichat-opus)
    endif()

    # Add macOS frameworks only on macOS
    # Compression libraries needed on all platforms (FFmpeg uses --enable-zlib
    # --enable-bzlib)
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

    message(
      STATUS
        "${BoldGreen}✓${ColorReset} FFmpeg configured (static from source):")
    message(STATUS "  - libavformat: ${FFMPEG_PREFIX}/lib/libavformat.a")
    message(STATUS "  - libavcodec: ${FFMPEG_PREFIX}/lib/libavcodec.a")
    message(STATUS "  - libavutil: ${FFMPEG_PREFIX}/lib/libavutil.a")
    message(STATUS "  - libswscale: ${FFMPEG_PREFIX}/lib/libswscale.a")
    message(STATUS "  - libswresample: ${FFMPEG_PREFIX}/lib/libswresample.a")
  endif()

  # =============================================================================
  # Debug builds: Use system FFmpeg for fast development iteration
  # =============================================================================
  # Debug builds skip the built FFmpeg and use the system version via pkg-config
  # This allows much faster compilation during development without the overhead
  # of building FFmpeg from source. If system FFmpeg is not available, we'll
  # fall
  # back to pkg-config search below.
  if(NOT USE_MUSL AND CMAKE_BUILD_TYPE STREQUAL "Debug" AND NOT FFMPEG_FOUND)
    message(
      STATUS
        "Debug build: ${BoldBlue}FFmpeg${ColorReset} will use system libraries (fast development iteration)"
    )
  endif()

  # =============================================================================
  # Fallback: Use pkg-config (dynamic linking)
  # =============================================================================
  # Check if we need to run pkg-config: either not found yet, or found but no
  # libraries set
  if(NOT FFMPEG_FOUND OR NOT FFMPEG_LIBRARIES)
    message(STATUS "FFmpeg: Searching via pkg-config...")
    # Prefer a locally installed upstream FFmpeg (for example
    # /usr/local/ffmpeg-9.0.2) over an older distro package.  Keep the normal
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
    # Find pkg-config (required for finding FFmpeg)
    find_package(PkgConfig QUIET)

    if(NOT PkgConfig_FOUND)
      message(
        FATAL_ERROR
          "pkg-config is required to locate FFmpeg when no bundled FFmpeg is configured"
      )
    endif()

    # Find FFmpeg components
    pkg_check_modules(
      FFMPEG
      IMPORTED_TARGET
        libavformat "libavcodec>=59.63.100" libavutil libswscale libswresample)

    if(NOT FFMPEG_FOUND)
      message(
        FATAL_ERROR
          "FFmpeg development libraries with libavcodec >= 59.63.100 are required"
      )
      message(STATUS "Install FFmpeg development libraries:")
      message(
        STATUS
          "  Debian/Ubuntu: sudo apt-get install libavformat-dev libavcodec-dev libavutil-dev libswscale-dev libswresample-dev"
      )
      message(STATUS "  Fedora/RHEL: sudo dnf install ffmpeg-devel")
      message(STATUS "  Arch Linux: sudo pacman -S ffmpeg")
      message(STATUS "  macOS: brew install ffmpeg")
      set(FFMPEG_FOUND FALSE)
      return()
    endif()

    # pkg_check_modules sets FFMPEG_LIBRARIES (library names),
    # FFMPEG_LIBRARY_DIRS (paths), and FFMPEG_LDFLAGS (full flags)
    # We use FFMPEG_LINK_LIBRARIES which pkg-config creates from the above and
    # is the proper way to link
    # If not available, fall back to FFMPEG_LDFLAGS which includes all necessary
    # -L and -l flags
    if(TARGET PkgConfig::FFMPEG)
      set(FFMPEG_LIBRARIES PkgConfig::FFMPEG)
    elseif(FFMPEG_LINK_LIBRARIES)
      set(FFMPEG_LIBRARIES ${FFMPEG_LINK_LIBRARIES})
    else()
      # Fallback to full linker flags (includes both -L and -l flags)
      set(FFMPEG_LIBRARIES ${FFMPEG_LDFLAGS})
    endif()

    # Store library directories for later use if needed
    set(FFMPEG_LIBRARY_DIRS ${FFMPEG_LIBRARY_DIRS})

    message(STATUS "${BoldGreen}✓${ColorReset} FFmpeg found:")
    message(STATUS "  - libavformat: ${FFMPEG_libavformat_VERSION}")
    message(STATUS "  - libavcodec: ${FFMPEG_libavcodec_VERSION}")
    message(STATUS "  - libavutil: ${FFMPEG_libavutil_VERSION}")
    message(STATUS "  - libswscale: ${FFMPEG_libswscale_VERSION}")
    message(STATUS "  - libswresample: ${FFMPEG_libswresample_VERSION}")
    message(STATUS "  - FFMPEG_LINK_LIBRARIES: ${FFMPEG_LINK_LIBRARIES}")
  endif()

  if(FFMPEG_FOUND AND NOT TARGET asciichat-ffmpeg)
    add_library(asciichat-ffmpeg INTERFACE)
    target_link_libraries(asciichat-ffmpeg INTERFACE ${FFMPEG_LIBRARIES})
    if(_asciichat_ffmpeg_sdk_archives)
      set_property(
        TARGET asciichat-ffmpeg
        PROPERTY
          INTERFACE_ASCIICHAT_SDK_ARCHIVES "${_asciichat_ffmpeg_sdk_archives}")
    endif()
    if(FFMPEG_INCLUDE_DIRS)
      target_include_directories(
        asciichat-ffmpeg
        INTERFACE ${FFMPEG_INCLUDE_DIRS})
    endif()
    if(FFMPEG_LIBRARY_DIRS)
      target_link_directories(asciichat-ffmpeg INTERFACE ${FFMPEG_LIBRARY_DIRS})
    endif()
  endif()
  if(TARGET asciichat-ffmpeg-release AND TARGET asciichat-ffmpeg)
    add_dependencies(asciichat-ffmpeg asciichat-ffmpeg-release)
  endif()
endfunction()

asciichat_configure_ffmpeg()
