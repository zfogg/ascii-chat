/**
 * @file
 * @brief SubRip export from a finalized native recording.
 */
#pragma once

#include <ascii-chat/asciichat_errno.h>

/** Validate the video path and check that its subtitle destination is free. */
asciichat_error_t caption_export_preflight(const char *video_path);

/** Decode the finished recording's audio and publish a timed .srt file. */
asciichat_error_t caption_export_recording(const char *video_path,
                                           const char *model_path,
                                           const char *language);
