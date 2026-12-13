# Self-contained pinned face detector, including pretrained model weights.
function(ascii_chat_add_face_detector target)
  get_filename_component(
    root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../.."
    ABSOLUTE)
  include("${root}/cmake/utils/CachedSource.cmake")
  asciichat_cached_source_copy(
    _face_source "${root}/deps/ascii-chat-deps/libfacedetection"
    libfacedetection)
  if(EMSCRIPTEN OR WIN32)
    if(NOT TARGET asciichat-libfacedetection)
      include("${root}/cmake/utils/CachedChildLibrary.cmake")
      asciichat_cached_child_library(
        libfacedetection
        "${root}/cmake/deps/libfacedetection"
        "${_face_source}"
        FACEDETECTION_SOURCE_DIR
        facedetection
        asciichat-libfacedetection
        facedetection
        _face_child_binary)
    endif()
    target_sources(${target} PRIVATE "${root}/lib/video/face_detect.cpp")
    target_include_directories(
      ${target}
      PRIVATE
        "${_face_source}/src" "${root}/deps/ascii-chat-deps" "${root}/include")
    target_link_libraries(${target} PRIVATE asciichat-libfacedetection)
    set_source_files_properties(
      "${root}/lib/video/face_detect.cpp"
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON SKIP_UNITY_BUILD_INCLUSION ON)
    return()
  endif()
  set(sources
      ${_face_source}/src/facedetectcnn.cpp
      ${_face_source}/src/facedetectcnn-model.cpp
      ${_face_source}/src/facedetectcnn-data.cpp)
  target_sources(${target} PRIVATE ${sources} ${root}/lib/video/face_detect.cpp)
  target_include_directories(
    ${target}
    PRIVATE ${_face_source}/src ${root}/deps/ascii-chat-deps ${root}/include)
  # Retain ASan and its C++ runtime ABI, without sanitizer instrumentation in
  # upstream inference loops.
  set(_face_detector_options)
  if(NOT MSVC)
    list(APPEND _face_detector_options -O3
         -fno-sanitize=undefined,float-divide-by-zero)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
      list(APPEND _face_detector_options
           -fno-sanitize=integer,nullability,implicit-conversion)
    endif()
  endif()
  set_source_files_properties(
    ${sources}
    PROPERTIES
      SKIP_PRECOMPILE_HEADERS ON SKIP_UNITY_BUILD_INCLUSION ON COMPILE_OPTIONS
      "${_face_detector_options}")
  if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    # libfacedetection uses exit() in template bodies without including
    # <cstdlib>; provide the standard declaration for GCC's strict lookup.
    set_property(
      SOURCE ${sources}
      APPEND
      PROPERTY COMPILE_OPTIONS "-include" "cstdlib")
  endif()
  set_source_files_properties(
    ${root}/lib/video/face_detect.cpp
    PROPERTIES SKIP_PRECOMPILE_HEADERS ON SKIP_UNITY_BUILD_INCLUSION ON)
endfunction()
