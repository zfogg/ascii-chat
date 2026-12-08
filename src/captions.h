/**
 * @file
 * @brief Lifecycle of the native application's live caption worker.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

/** Configure the worker with a local model. The model is loaded on first use.
 */
bool native_captions_init(const char *model, const char *language, bool enabled,
                          bool prepare_before_audio);
/** Stop and join the worker after the session's audio producers stop. */
void native_captions_destroy(void);
/** Read live caption demand without locking the audio producer. */
bool native_captions_enabled(void);
/** Toggle display and inference. Returns false if a model is unavailable. */
bool native_captions_toggle(void);
/** Drop pending work on reconnect, seek, or source change. */
void native_captions_reset(void);
/** NULL switches the display back to speech recognition. */
void native_captions_media_text(const char *cue);
/** Offer interleaved 48 kHz stereo samples. Called off the device callback. */
void native_captions_submit(const float *samples, size_t count);
/** Finalize pending media speech after its last audio block. */
void native_captions_finish(void);
/** Copy a current caption or caption status. Returns false when disabled. */
bool native_captions_snapshot(char *buffer, size_t capacity);
