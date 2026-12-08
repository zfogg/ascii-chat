/**
 * @file
 * @brief Streaming captions from a native recording's audio mix.
 */
#pragma once

#include <ascii-chat/asciichat_errno.h>

#include <stdbool.h>
#include <stddef.h>

/** Resolve the subtitle destination and check that it is free. */
asciichat_error_t caption_export_preflight(const char *video_path, const char *requested_path, char *sidecar, size_t capacity);

/** Start the bounded recorder. A null sidecar request selects a private cue file. */
asciichat_error_t caption_export_start(const char *video_path, const char *requested_sidecar, bool burn, const char *model_path, const char *language);

/** Flush the last cue and sync the file, then render captions if requested. */
asciichat_error_t caption_export_close(const char *video_path, bool burn);

/** Paint the completed cues on a recording, or send the captioned MP4 to stdout. */
asciichat_error_t caption_burn_recording(const char *output, const char *staging, const char *subtitles);
