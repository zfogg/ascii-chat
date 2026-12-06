# lib/audio - Audio processing

if(PLATFORM_IOS)
  set(AUDIO_SRCS
      ${CMAKE_CURRENT_SOURCE_DIR}/audio.c
      ${CMAKE_CURRENT_SOURCE_DIR}/test_pattern.c
      ${CMAKE_CURRENT_SOURCE_DIR}/recording.c
      ${CMAKE_CURRENT_SOURCE_DIR}/analysis.c
      ${CMAKE_CURRENT_SOURCE_DIR}/processor.c
      ${CMAKE_CURRENT_SOURCE_DIR}/format.c
      ${CMAKE_CURRENT_SOURCE_DIR}/effects.c
      ${CMAKE_CURRENT_SOURCE_DIR}/spectral.c
      ${CMAKE_CURRENT_SOURCE_DIR}/visualization.c
      ${CMAKE_CURRENT_SOURCE_DIR}/mixer.c
      ${CMAKE_CURRENT_SOURCE_DIR}/wav_writer.c
      ${CMAKE_CURRENT_SOURCE_DIR}/opus.c
      ${CMAKE_CURRENT_SOURCE_DIR}/client_pipeline.cpp)
  list(APPEND AUDIO_SRCS ${CMAKE_CURRENT_SOURCE_DIR}/ios_portaudio.m)
else()
  set(AUDIO_SRCS
      ${CMAKE_CURRENT_SOURCE_DIR}/test_pattern.c
      ${CMAKE_CURRENT_SOURCE_DIR}/processor.c
      ${CMAKE_CURRENT_SOURCE_DIR}/format.c
      ${CMAKE_CURRENT_SOURCE_DIR}/effects.c
      ${CMAKE_CURRENT_SOURCE_DIR}/spectral.c
      ${CMAKE_CURRENT_SOURCE_DIR}/audio.c
      ${CMAKE_CURRENT_SOURCE_DIR}/recording.c
      ${CMAKE_CURRENT_SOURCE_DIR}/visualization.c
      ${CMAKE_CURRENT_SOURCE_DIR}/mixer.c
      ${CMAKE_CURRENT_SOURCE_DIR}/wav_writer.c
      ${CMAKE_CURRENT_SOURCE_DIR}/opus.c
      ${CMAKE_CURRENT_SOURCE_DIR}/analysis.c
      ${CMAKE_CURRENT_SOURCE_DIR}/client_pipeline.cpp)
endif()

set(AUDIO_SRCS ${AUDIO_SRCS} PARENT_SCOPE)

if(
  PLATFORM_IOS
  AND
  TARGET
  AudioProcess
  AND
  CMAKE_OSX_ARCHITECTURES
  MATCHES
  "^(x86_64|i386)$")
  get_target_property(_aec3_audio_dir AudioProcess SOURCE_DIR)
  get_target_property(_aec3_audio_sources AudioProcess SOURCES)
  foreach(_source IN ITEMS resampler/sinc_resampler_sse.cc
          utility/ooura_fft_sse2.cc)
    get_filename_component(_name "${_source}" NAME_WE)
    if(NOT _aec3_audio_sources MATCHES "${_name}[.]cc")
      target_sources(AudioProcess PRIVATE "${_aec3_audio_dir}/${_source}")
    endif()
  endforeach()
endif()

# Preserve non-finite input checks even in Release configurations using fast
# math.
set_source_files_properties(
  ${CMAKE_CURRENT_SOURCE_DIR}/processor.c ${CMAKE_CURRENT_SOURCE_DIR}/spectral.c
  ${CMAKE_CURRENT_SOURCE_DIR}/format.c
  PROPERTIES COMPILE_OPTIONS "-fno-fast-math")
