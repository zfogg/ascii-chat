if(EMSCRIPTEN)
  add_library(webrtc-aec3 INTERFACE)
  return()
endif()

include(${CMAKE_CURRENT_LIST_DIR}/../utils/SourceDependency.cmake)
function(asciichat_build_aec3)
  asciichat_dependency_defaults()
  # The dependency patch and its child targets need the target architecture,
  # including Windows cross builds where the host processor is misleading.
  set(ASCIICHAT_TARGET_ARM64 OFF)
  if(
    CMAKE_SYSTEM_PROCESSOR
    MATCHES
    "^(ARM64|arm64|aarch64|AARCH64)$"
    OR
    VCPKG_TARGET_TRIPLET
    MATCHES
    "^arm64-"
    OR
    CMAKE_C_COMPILER_TARGET
    MATCHES
    "^(aarch64|arm64)"
    OR
    CMAKE_OSX_ARCHITECTURES
    STREQUAL
    "arm64")
    set(ASCIICHAT_TARGET_ARM64 ON)
  endif()
  # AEC3 exposes component libraries embedded in the public library. Keep
  # the caller's dependency mode for Debug/Dev; static release-like targets
  # already select BUILD_SHARED_LIBS=OFF at the preset level.
  set(CMAKE_CXX_STANDARD 17)
  dependency_cache_declare(
    webrtc_aec3
    BINARY_DIR
    "${DEPENDENCY_CACHE_BUILD_DIR}/webrtc-aec3"
    URL
    https://github.com/zhixingheyixsh/webrtc_AEC3/archive/c1dbdb9924f59d9b3c09189673286665d55f6a5e.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP
    TRUE)
  # Populate without adding the project. Its CMake files must be patched first.
  fetchcontent_getproperties(webrtc_aec3)
  if(TARGET AudioProcess OR TARGET aec3 OR TARGET api OR TARGET base)
    message(
      FATAL_ERROR
        "AEC3 targets already exist; ascii-chat must patch AEC3 before it is added"
    )
  endif()
  if(NOT webrtc_aec3_POPULATED)
    cmake_policy(PUSH)
    if(POLICY CMP0169)
      cmake_policy(SET CMP0169 OLD)
    endif()
    dependency_cache_populate(webrtc_aec3)
    cmake_policy(POP)
  endif()
  set(WEBRTC_AEC3_SOURCE_DIR "${webrtc_aec3_SOURCE_DIR}")
  include(
    "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/patches/patch-webrtc-aec3-cmake.cmake")
  if(MSVC)
    # Older cached AEC3 source trees may already contain the upstream
    # GNU-only flag edits from an earlier configure. Remove those source
    # edits before adding the subproject so cl.exe sees only native flags.
    file(READ "${WEBRTC_AEC3_SOURCE_DIR}/CMakeLists.txt" _aec3_cmake)
    set(_aec3_cmake_original "${_aec3_cmake}")
    string(
      REPLACE "set(CMAKE_CXX_FLAGS \"\${CMAKE_CXX_FLAGS} -fvisibility=hidden\")"
      "" _aec3_cmake "${_aec3_cmake}")
    string(REPLACE "set(CMAKE_CXX_FLAGS \"\${CMAKE_CXX_FLAGS} -std=c++17\")" ""
           _aec3_cmake "${_aec3_cmake}")
    string(REPLACE "add_compile_options(-w)  # Suppress all warnings" ""
           _aec3_cmake "${_aec3_cmake}")
    if(NOT _aec3_cmake STREQUAL _aec3_cmake_original)
      file(WRITE "${WEBRTC_AEC3_SOURCE_DIR}/CMakeLists.txt" "${_aec3_cmake}")
    endif()
  endif()
  if(WIN32)
    # The fetched project enables global PIC, which CMake translates to
    # ELF's -fPIC even for clang-cl/GNU-style Clang targeting Windows.
    file(READ "${WEBRTC_AEC3_SOURCE_DIR}/CMakeLists.txt" _aec3_cmake)
    set(_aec3_cmake_original "${_aec3_cmake}")
    string(
      REPLACE "set(CMAKE_POSITION_INDEPENDENT_CODE ON)"
      "set(CMAKE_POSITION_INDEPENDENT_CODE OFF)" _aec3_cmake "${_aec3_cmake}")
    string(
      REPLACE
      "set(CMAKE_CXX_FLAGS \"\${CMAKE_CXX_FLAGS} -fvisibility=hidden -fPIC -pthread -std=c++17\")"
      "set(CMAKE_CXX_FLAGS \"\${CMAKE_CXX_FLAGS} -fvisibility=hidden -pthread -std=c++17\")"
      _aec3_cmake "${_aec3_cmake}")
    if(NOT _aec3_cmake STREQUAL _aec3_cmake_original)
      file(WRITE "${WEBRTC_AEC3_SOURCE_DIR}/CMakeLists.txt" "${_aec3_cmake}")
    endif()
    set(CMAKE_POSITION_INDEPENDENT_CODE OFF)
  endif()
  if(WIN32 AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    # MinGW GCC does not implement MSVC's __try/__except syntax used by
    # WebRTC's legacy debugger thread-name fallback. Use the native
    # Windows 10 thread-description API when it is available instead;
    # resolve it dynamically so older Windows SDKs remain buildable.
    set(_aec3_thread_types
        "${WEBRTC_AEC3_SOURCE_DIR}/base/rtc_base/platform_thread_types.cc")
    file(READ "${_aec3_thread_types}" _aec3_thread_types_source)
    string(FIND "${_aec3_thread_types_source}"
           "ascii-chat MinGW thread description" _aec3_mingw_patch)
    if(_aec3_mingw_patch EQUAL -1)
      string(
        REPLACE
        [=[#pragma warning(push)
#pragma warning(disable : 6320 6322)
  __try {
    ::RaiseException(0x406D1388, 0, sizeof(threadname_info) / sizeof(ULONG_PTR),
                     reinterpret_cast<ULONG_PTR*>(&threadname_info));
  } __except (EXCEPTION_EXECUTE_HANDLER) {  // NOLINT
  }
#pragma warning(pop)]=]
        [=[// ascii-chat MinGW thread description: GCC has no MSVC SEH syntax.
#if defined(__GNUC__)
  wchar_t wide_name[256] = {};
  if (::MultiByteToWideChar(CP_UTF8, 0, name, -1, wide_name,
                            static_cast<int>(sizeof(wide_name) / sizeof(wide_name[0]))) > 0) {
    using set_thread_description_fn = HRESULT(WINAPI *)(HANDLE, PCWSTR);
    auto set_thread_description = reinterpret_cast<set_thread_description_fn>(
        ::GetProcAddress(::GetModuleHandleW(L"kernel32.dll"), "SetThreadDescription"));
    if (set_thread_description)
      (void)set_thread_description(::GetCurrentThread(), wide_name);
  }
#else
#pragma warning(push)
#pragma warning(disable : 6320 6322)
  __try {
    ::RaiseException(0x406D1388, 0, sizeof(threadname_info) / sizeof(ULONG_PTR),
                     reinterpret_cast<ULONG_PTR*>(&threadname_info));
  } __except (EXCEPTION_EXECUTE_HANDLER) {  // NOLINT
  }
#pragma warning(pop)
#endif]=]
        _aec3_thread_types_source "${_aec3_thread_types_source}")
      file(WRITE "${_aec3_thread_types}" "${_aec3_thread_types_source}")
    endif()
  endif()
  # Give the upstream targets an independent, persistent build graph. Sharing
  # only an add_subdirectory binary path still makes each parent Ninja graph
  # compile the sources again.
  set(_aec3_project "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/webrtc-aec3")
  file(SHA256 "${_aec3_project}/CMakeLists.txt" _aec3_project_hash)
  if(WIN32 AND NOT MINGW)
    foreach(_language C CXX)
      if(NOT "${CMAKE_${_language}_FLAGS}" MATCHES
         "(^|[ \t])[-/]D_CRT_SECURE_NO_WARNINGS([= \t]|$)")
        string(APPEND CMAKE_${_language}_FLAGS " -D_CRT_SECURE_NO_WARNINGS")
      endif()
    endforeach()
  endif()
  set(WEBRTC_AEC3_SANITIZE_ADDRESS OFF)
  if(WIN32 AND "-fsanitize=address" IN_LIST ASCIICHAT_SANITIZER_COMPILE_FLAGS)
    set(WEBRTC_AEC3_SANITIZE_ADDRESS ON)
  endif()
  set(_aec3_identity
      "${_aec3_project_hash}|${WEBRTC_AEC3_SOURCE_DIR}|${CMAKE_GENERATOR}|${CMAKE_GENERATOR_PLATFORM}|${CMAKE_GENERATOR_TOOLSET}|${CMAKE_SYSTEM_NAME}|${CMAKE_SYSTEM_PROCESSOR}|${CMAKE_C_COMPILER}|${CMAKE_C_COMPILER_VERSION}|${CMAKE_CXX_COMPILER}|${CMAKE_CXX_COMPILER_VERSION}|${CMAKE_C_COMPILER_TARGET}|${CMAKE_CXX_COMPILER_TARGET}|${CMAKE_TOOLCHAIN_FILE}|${CMAKE_SYSROOT}|${CMAKE_LINKER_TYPE}|${CMAKE_OSX_ARCHITECTURES}|${CMAKE_OSX_SYSROOT}|${CMAKE_OSX_DEPLOYMENT_TARGET}|${CMAKE_AR}|${CMAKE_RANLIB}|${CMAKE_BUILD_TYPE}|${CMAKE_C_FLAGS}|${CMAKE_CXX_FLAGS}|${CMAKE_CXX_FLAGS_DEBUG}|${CMAKE_CXX_FLAGS_RELEASE}|${CMAKE_MSVC_RUNTIME_LIBRARY}|${VCPKG_TARGET_TRIPLET}|${VCPKG_HOST_TRIPLET}|${ASCIICHAT_ENABLE_SANITIZERS}|${USE_MUSL}|${MUSL_TARGET}|${ASCIICHAT_MUSL_TOOLCHAIN_ID}|${ASCIICHAT_TARGET_ARM64}|${ENABLE_SIMD_NEON}|${WEBRTC_AEC3_SANITIZE_ADDRESS}"
  )
  string(SHA256 _aec3_identity "${_aec3_identity}")
  string(SUBSTRING "${_aec3_identity}" 0 16 _aec3_identity)
  set(_aec3_cache "${DEPENDENCY_CACHE_BUILD_DIR}/webrtc-aec3/${_aec3_identity}")
  set(_aec3_binary "${_aec3_cache}/build")
  set(_aec3_init "${_aec3_cache}/initial.cmake")
  file(MAKE_DIRECTORY "${_aec3_cache}")
  set(_aec3_cache_text "")
  include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../toolchains/MuslFlags.cmake")
  asciichat_musl_cmake_args(_aec3_linker_and_musl_vars)
  set(_aec3_forward_vars
      CMAKE_C_COMPILER
      CMAKE_CXX_COMPILER
      CMAKE_C_COMPILER_TARGET
      CMAKE_CXX_COMPILER_TARGET
      CMAKE_TOOLCHAIN_FILE
      CMAKE_SYSROOT
      CMAKE_OSX_ARCHITECTURES
      CMAKE_OSX_SYSROOT
      CMAKE_OSX_DEPLOYMENT_TARGET
      CMAKE_AR
      CMAKE_RANLIB
      CMAKE_BUILD_TYPE
      CMAKE_C_FLAGS
      CMAKE_CXX_FLAGS
      CMAKE_C_FLAGS_DEBUG
      CMAKE_CXX_FLAGS_DEBUG
      CMAKE_C_FLAGS_RELEASE
      CMAKE_CXX_FLAGS_RELEASE
      CMAKE_C_FLAGS_RELWITHDEBINFO
      CMAKE_CXX_FLAGS_RELWITHDEBINFO
      CMAKE_MSVC_RUNTIME_LIBRARY
      CMAKE_MAKE_PROGRAM
      DEPENDENCY_CACHE_ROOT
      DEPENDENCY_CACHE_SRC_DIR
      DEPENDENCY_CACHE_BUILD_DIR
      VCPKG_TARGET_TRIPLET
      VCPKG_HOST_TRIPLET
      ASCIICHAT_ENABLE_SANITIZERS
      ${_aec3_linker_and_musl_vars}
      ASCIICHAT_TARGET_ARM64
      ENABLE_SIMD_NEON
      WEBRTC_AEC3_SANITIZE_ADDRESS
      WEBRTC_AEC3_SOURCE_DIR)
  list(REMOVE_DUPLICATES _aec3_forward_vars)
  foreach(_variable IN LISTS _aec3_forward_vars)
    if(DEFINED ${_variable} AND NOT "${${_variable}}" STREQUAL "")
      string(
        APPEND _aec3_cache_text
        "set(${_variable} [==[${${_variable}}]==] CACHE STRING \"\" FORCE)\n")
    endif()
  endforeach()
  if(CMAKE_CROSSCOMPILING AND NOT CMAKE_TOOLCHAIN_FILE)
    string(
      APPEND _aec3_cache_text
      "set(CMAKE_SYSTEM_NAME [==[${CMAKE_SYSTEM_NAME}]==] CACHE STRING \"\" FORCE)\n"
      "set(CMAKE_SYSTEM_PROCESSOR [==[${CMAKE_SYSTEM_PROCESSOR}]==] CACHE STRING \"\" FORCE)\n"
    )
  endif()
  if(EXISTS "${_aec3_init}")
    file(READ "${_aec3_init}" _aec3_old_cache_text)
  else()
    set(_aec3_old_cache_text "")
  endif()
  if(NOT _aec3_cache_text STREQUAL _aec3_old_cache_text)
    file(WRITE "${_aec3_init}" "${_aec3_cache_text}")
  endif()
  set(_aec3_archives)
  foreach(_target IN ITEMS AudioProcess aec3 api base)
    set(_archive
        "${_aec3_binary}/lib/${CMAKE_STATIC_LIBRARY_PREFIX}${_target}${CMAKE_STATIC_LIBRARY_SUFFIX}"
    )
    list(APPEND _aec3_archives "${_archive}")
    add_library(${_target} STATIC IMPORTED GLOBAL)
    set_target_properties(${_target} PROPERTIES IMPORTED_LOCATION "${_archive}")
  endforeach()
  add_custom_target(
    webrtc-aec3-build
    COMMAND
      "${CMAKE_COMMAND}"
      "-DCACHED_DEPENDENCY_SOURCE=${_aec3_project}"
      "-DCACHED_DEPENDENCY_BUILD=${_aec3_binary}"
      "-DCACHED_DEPENDENCY_GENERATOR=${CMAKE_GENERATOR}"
      "-DCACHED_DEPENDENCY_GENERATOR_PLATFORM=${CMAKE_GENERATOR_PLATFORM}"
      "-DCACHED_DEPENDENCY_GENERATOR_TOOLSET=${CMAKE_GENERATOR_TOOLSET}"
      "-DCACHED_DEPENDENCY_INIT=${_aec3_init}"
      "-DCACHED_DEPENDENCY_TARGET=webrtc-aec3-cache"
      "-DCACHED_DEPENDENCY_CONFIG=${CMAKE_BUILD_TYPE}"
      -P
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../utils/BuildCachedDependency.cmake"
    BYPRODUCTS ${_aec3_archives}
    COMMENT "Checking cached WebRTC audio processing build"
    VERBATIM)
  foreach(_target IN ITEMS AudioProcess aec3 api base)
    add_dependencies(${_target} webrtc-aec3-build)
  endforeach()
  target_include_directories(
    AudioProcess
    INTERFACE
      "${WEBRTC_AEC3_SOURCE_DIR}" "${WEBRTC_AEC3_SOURCE_DIR}/base"
      "${WEBRTC_AEC3_SOURCE_DIR}/base/abseil" "${WEBRTC_AEC3_SOURCE_DIR}/api"
      "${WEBRTC_AEC3_SOURCE_DIR}/audio_processing/include")
  if(WIN32)
    target_compile_definitions(
      AudioProcess
      INTERFACE WEBRTC_WIN NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(base INTERFACE winmm)
  else()
    target_compile_definitions(AudioProcess INTERFACE WEBRTC_POSIX)
  endif()
  target_link_libraries(AudioProcess INTERFACE aec3 api base)
  target_link_libraries(api INTERFACE aec3)
  target_link_libraries(aec3 INTERFACE api AudioProcess)
  set_target_properties(
    AudioProcess aec3 api
    PROPERTIES LINK_INTERFACE_MULTIPLICITY 3)
  set(WEBRTC_AEC3_SOURCE_DIR "${WEBRTC_AEC3_SOURCE_DIR}" PARENT_SCOPE)

endfunction()
asciichat_build_aec3()
if(NOT TARGET webrtc-aec3)
  add_library(webrtc-aec3 INTERFACE)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # These archives reference one another. Rescan the group until all
    # symbols resolve, including when the consumer is a shared library.
    target_link_libraries(
      webrtc-aec3
      INTERFACE "$<LINK_GROUP:RESCAN,AudioProcess,aec3,api,base>" abseil)
  else()
    target_link_libraries(
      webrtc-aec3
      INTERFACE AudioProcess aec3 api base abseil)
  endif()
  target_include_directories(
    webrtc-aec3
    INTERFACE
      "${WEBRTC_AEC3_SOURCE_DIR}" "${WEBRTC_AEC3_SOURCE_DIR}/base"
      "${WEBRTC_AEC3_SOURCE_DIR}/base/abseil" "${WEBRTC_AEC3_SOURCE_DIR}/api"
      "${WEBRTC_AEC3_SOURCE_DIR}/audio_processing/include")
endif()
