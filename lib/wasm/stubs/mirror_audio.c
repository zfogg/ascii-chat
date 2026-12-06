/**
 * @file
 * @ingroup wasm_platform
 */

/**
 * @weakgroup wasm_platform
 * @{
 */

#include <ascii-chat/audio/analysis.h>
#include <ascii-chat/audio/audio.h>
#include <ascii-chat/audio/client_pipeline.h>
#include <ascii-chat/audio/wav_writer.h>

void audio_analysis_destroy(void) {}

void audio_analysis_print_report(void) {}

void audio_analysis_track_received_packet(size_t) {}

void audio_analysis_track_sent_packet(size_t) {}

void audio_analysis_track_sent_sample(float) {}

void audio_analysis_track_received_sample(float) {}

size_t audio_ring_buffer_available_read(audio_ring_buffer_t *) { return 0; }

void audio_set_pipeline(audio_context_t *, void *) {}

asciichat_error_t audio_write_samples(audio_context_t *, const float *, int) {
  return SET_ERRNO(ERROR_NOT_SUPPORTED,
                   "Native audio output unavailable in the browser mirror");
}

asciichat_error_t audio_read_samples(audio_context_t *, float *, int) {
  return SET_ERRNO(ERROR_NOT_SUPPORTED,
                   "Native audio input unavailable in the browser mirror");
}

client_audio_pipeline_t *
client_audio_pipeline_create(const client_audio_pipeline_config_t *) {
  SET_ERRNO(ERROR_NOT_SUPPORTED,
            "Native audio pipeline unavailable in the browser mirror");
  return NULL;
}

client_audio_pipeline_config_t client_audio_pipeline_default_config(void) {
  return (client_audio_pipeline_config_t){0};
}

void client_audio_pipeline_destroy(client_audio_pipeline_t *) {}

int client_audio_pipeline_capture(client_audio_pipeline_t *, const float *, int,
                                  uint8_t *, int) {
  SET_ERRNO(ERROR_NOT_SUPPORTED,
            "Native audio capture unavailable in the browser mirror");
  return -1;
}

int client_audio_pipeline_playback(client_audio_pipeline_t *, const uint8_t *,
                                   int, float *, int) {
  SET_ERRNO(ERROR_NOT_SUPPORTED,
            "Native audio playback unavailable in the browser mirror");
  return -1;
}

bool wav_dump_enabled(void) { return false; }

wav_writer_t *wav_writer_open(const char *, int, int) {
  SET_ERRNO(ERROR_NOT_SUPPORTED,
            "WAV output unavailable in the browser mirror");
  return NULL;
}

int wav_writer_write(wav_writer_t *, const float *, int) {
  SET_ERRNO(ERROR_NOT_SUPPORTED,
            "WAV output unavailable in the browser mirror");
  return -1;
}

void wav_writer_close(wav_writer_t *) {}

/** @} */
