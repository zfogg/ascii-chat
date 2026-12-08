/**
 * @file
 * @ingroup module_audio
 * @brief Whisper model loading and timestamped text for the caption worker.
 */
#pragma once

#include "caption_agreement.h"

#ifdef __cplusplus
extern "C" {
#endif

struct whisper_context;

typedef struct {
  int candidate;
  bool confirmed;
} caption_language_state_t;

/** Prevent upstream diagnostics from writing into the terminal presenter. */
void caption_whisper_suppress_console_logging(void);

/** Load a model stored as a separate ggml file. */
struct whisper_context *caption_whisper_load_file(const char *path);
/** Load a model from temporary bytes. The caller retains the buffer. */
struct whisper_context *caption_whisper_load_buffer(void *bytes, size_t size);
void caption_whisper_free(struct whisper_context *model);

/** Decode mono float PCM. Returns the number of units or -1 on failure. */
int caption_whisper_decode(struct whisper_context *model, const float *samples,
                           size_t count, uint64_t start_ms,
                           const char *language, int threads,
                           caption_unit_t units[CAPTION_MAX_UNITS]);

/** Decode a short live window, with an optional session cancellation callback.
 */
int caption_whisper_decode_live(struct whisper_context *model,
                                const float *samples, size_t count,
                                uint64_t start_ms, const char *language,
                                caption_language_state_t *detection,
                                bool first_pass, int threads,
                                bool (*abort)(void *), void *abort_context,
                                caption_unit_t units[CAPTION_MAX_UNITS]);

#ifdef __cplusplus
}
#endif
