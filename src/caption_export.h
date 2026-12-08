/**
 * @file
 * @brief SubRip export from a finalized native recording.
 */
#pragma once

#include <ascii-chat/asciichat_errno.h>

#include <stddef.h>

/** Resolve the subtitle destination and check that it is free. */
asciichat_error_t caption_export_preflight(const char *video_path,
                                           const char *requested_path,
                                           char *sidecar, size_t capacity);

/** Decode the finished recording's audio and publish a timed .srt file. */
asciichat_error_t caption_export_recording(const char *video_path,
                                           const char *sidecar,
                                           const char *model_path,
                                           const char *language);
