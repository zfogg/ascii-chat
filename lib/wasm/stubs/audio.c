/**
 * @file
 * @ingroup wasm_platform
 * @brief Audio stubs for WASM (audio not supported in browser environment)
 */

/**
 * @weakgroup wasm_platform
 * @{
 */

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/audio/analysis.h>
#include <ascii-chat/audio/audio.h>
#include <stdbool.h>

void audio_ring_buffer_clear(audio_ring_buffer_t *) {
  // No-op - audio ring buffer not used in WASM
}

asciichat_error_t audio_init(audio_context_t *) {
  return ASCIICHAT_OK; // No-op in WASM
}

bool audio_should_enable_microphone(audio_capture_source_t, bool) {
  return false; // No microphone access in WASM mirror mode
}

void audio_destroy(audio_context_t *) {
  // No-op - no audio to destroy
}

asciichat_error_t audio_start_duplex(audio_context_t *) {
  return SET_ERRNO(ERROR_AUDIO, "Audio duplex not supported in WASM");
}

void audio_flush_playback_buffers(audio_context_t *) {
  // No-op - no audio to flush
}

int audio_analysis_init(void) { return ASCIICHAT_OK; }

asciichat_error_t audio_stop_duplex(audio_context_t *) { return ASCIICHAT_OK; }

void audio_terminate_portaudio_final(void) {}

/** @} */
