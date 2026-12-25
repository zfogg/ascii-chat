/**
 * @file
 * @ingroup media
 * @brief Unified media source implementation
 */

/**
 * @weakgroup media
 * @{
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define MEDIA_SOURCE_MEDIA_TYPE_BUFFER_SIZE 64

#include <ascii-chat/otel.h>
#include <ascii-chat/tui/notice.h>

#include <ascii-chat/app_callbacks.h>
#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/audio/audio.h>
#include <ascii-chat/common/buffer_sizes.h>
#include <ascii-chat/common/limits.h>
#include <ascii-chat/debug/named.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/media/ffmpeg_decoder.h>
#include <ascii-chat/media/source.h>
#include <ascii-chat/media/yt_dlp.h>
#include <ascii-chat/util/time.h>
#include <ascii-chat/video/anim/controller.h>
#include <ascii-chat/video/anim/test_pattern.h>
#include <ascii-chat/video/rgba/image.h>
#include <ascii-chat/video/webcam/webcam.h>
#include <errno.h>
#include <libplatform/compiler.h>
#include <libplatform/system.h>
#include <libplatform/terminal.h>
#include <limits.h>
#include <options/options.h>
#include <stdlib.h>
#include <string.h>
#include <util/string.h>

/* ============================================================================
 * Media Source Structure
 * ============================================================================
 */

/**
 * @brief Media source for video and audio capture
 * @brief Media source for video and audio capture
 *
 * Abstracts multiple media input types (webcam, files, stdin, test patterns)
 * with unified interface for frame/audio reading.
 */
struct media_source_t {
  media_source_type_t
      type;           ///< Type of media source (webcam, file, stdin, test)
  bool loop_enabled;  ///< Whether to loop playback (for files)
  bool audio_only;    ///< File audio uses the selected webcam for video
  atomic_t is_paused; ///< Independently published playback pause flag

  // Webcam context (for WEBCAM and TEST types)
  webcam_context_t *webcam_ctx; ///< Webcam context (NULL for non-webcam types)
  unsigned short int webcam_index; ///< Webcam device index

  // FFmpeg decoders (for FILE and STDIN types)
  ffmpeg_decoder_t
      *video_decoder; ///< Video decoder (separate or shared with audio)
  ffmpeg_decoder_t
      *audio_decoder;     ///< Audio decoder (separate or shared with video)
  bool is_shared_decoder; ///< True if both streams share same decoder (YouTube
                          ///< URLs)

  // Thread synchronization
  mutex_t decoder_mutex; ///< Protects shared decoder access (YouTube URLs)

  // Cached paths
  char *file_path;            ///< File path (for FILE type)
  char *original_youtube_url; ///< Original YouTube URL for re-extraction

  // Audio integration
  void *audio_ctx; ///< Audio context for clearing buffers on seek (opaque)

  // Test pattern state (for MEDIA_SOURCE_TEST)
  test_pattern_t *test_pattern; ///< Independent reusable synthetic renderer
  uint64_t test_start_ns;       ///< Monotonic animation origin
};

/* ============================================================================
 * Stream Type Detection
 * ============================================================================
 */

/**
 * @brief Check if URL has FFmpeg-native file extension
 */
static bool url_has_ffmpeg_native_extension(const char *url) {
  if (!url)
    return false;

  // Extract extension from URL (ignore query params)
  const char *question = strchr(url, '?');
  size_t url_len = question ? (size_t)(question - url) : strlen(url);

  // Find last dot
  const char *dot = NULL;
  for (const char *p = url + url_len - 1; p >= url; p--) {
    if (*p == '.') {
      dot = p;
      break;
    }
    if (*p == '/')
      break;
  }

  if (!dot)
    return false;

  const char *ext = dot + 1;

  // Video containers
  if (strcasecmp(ext, "mp4") == 0 || strcasecmp(ext, "mkv") == 0 ||
      strcasecmp(ext, "webm") == 0 || strcasecmp(ext, "mov") == 0 ||
      strcasecmp(ext, "avi") == 0 || strcasecmp(ext, "flv") == 0 ||
      strcasecmp(ext, "ogv") == 0 || strcasecmp(ext, "ts") == 0 ||
      strcasecmp(ext, "m2ts") == 0 || strcasecmp(ext, "mts") == 0 ||
      strcasecmp(ext, "3gp") == 0 || strcasecmp(ext, "3g2") == 0 ||
      strcasecmp(ext, "f4v") == 0 || strcasecmp(ext, "asf") == 0 ||
      strcasecmp(ext, "wmv") == 0) {
    return true;
  }

  // Audio containers
  if (strcasecmp(ext, "ogg") == 0 || strcasecmp(ext, "oga") == 0 ||
      strcasecmp(ext, "wma") == 0 || strcasecmp(ext, "wav") == 0 ||
      strcasecmp(ext, "flac") == 0 || strcasecmp(ext, "aac") == 0 ||
      strcasecmp(ext, "m4a") == 0 || strcasecmp(ext, "m4b") == 0 ||
      strcasecmp(ext, "mp3") == 0 || strcasecmp(ext, "aiff") == 0 ||
      strcasecmp(ext, "au") == 0) {
    return true;
  }

  // Still and animated image formats handled directly by FFmpeg
  if (strcasecmp(ext, "png") == 0 || strcasecmp(ext, "jpg") == 0 ||
      strcasecmp(ext, "jpeg") == 0 || strcasecmp(ext, "gif") == 0 ||
      strcasecmp(ext, "bmp") == 0 || strcasecmp(ext, "webp") == 0 ||
      strcasecmp(ext, "tif") == 0 || strcasecmp(ext, "tiff") == 0) {
    return true;
  }

  // Streaming
  if (strcasecmp(ext, "m3u8") == 0 || strcasecmp(ext, "mpd") == 0) {
    return true;
  }

  return false;
}

/**
 * @brief Check if URL is a direct stream
 */
static bool url_is_direct_stream(const char *url) {
  if (!url)
    return false;

  // RTSP, RTMP, and TCP are streaming protocols, always direct
  if (strncmp(url, "rtsp://", 7) == 0 || strncmp(url, "rtmp://", 7) == 0 ||
      strncmp(url, "tcp://", 6) == 0) {
    return true;
  }

  // Check for FFmpeg-native file extension
  return url_has_ffmpeg_native_extension(url);
}

/**
 * @brief Resolve URL to playable stream URL using smart routing
 */
static asciichat_error_t media_source_resolve_url(
    const char *url, const char *yt_dlp_options, char *output_url,
    size_t output_size, char *audio_url, size_t audio_size,
    yt_dlp_request_options_t *video_request,
    yt_dlp_request_options_t *audio_request, yt_dlp_subtitle_t *subtitle,
    const char *subtitle_language, bool (*cancel)(void *), void *data) {
  ASCII_OTEL_SCOPE(MEDIA_SOURCE_RESOLVE_URL);
  if (!url || !output_url || output_size < 256 || !audio_url ||
      audio_size < 256) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Invalid parameters for URL resolution");
    return ERROR_INVALID_PARAM;
  }
  audio_url[0] = '\0';
  memset(video_request, 0, sizeof(*video_request));
  memset(audio_request, 0, sizeof(*audio_request));

  // Local paths and native FFmpeg protocols never need site extraction.
  bool is_site =
      platform_strncasecmp(url, "http://", sizeof("http://") - 1) == 0 ||
      platform_strncasecmp(url, "https://", sizeof("https://") - 1) == 0 ||
      (platform_strncasecmp(url, "ytsearch", sizeof("ytsearch") - 1) == 0 &&
       strchr(url, ':'));
  bool is_direct = !is_site || url_is_direct_stream(url);
  ASCII_OTEL_ATTR_STRING("media.resolver", is_direct ? "ffmpeg" : "yt-dlp");

  if (is_direct) {
    log_debug("URL is direct stream, passing to FFmpeg directly: %s", url);
    SAFE_STRNCPY(output_url, url, output_size - 1);
    output_url[output_size - 1] = '\0';
    return ASCIICHAT_OK;
  }

  log_debug("URL is complex site, attempting yt-dlp extraction: %s", url);

  // Try yt-dlp extraction (for complex sites like YouTube, Twitch, etc.)
  asciichat_errno_scope_t extraction_scope = errno_scope_begin();
  asciichat_error_t yt_dlp_result = yt_dlp_extract_with_subtitle(
      url, yt_dlp_options, output_url, output_size, audio_url, audio_size,
      video_request, audio_request, subtitle_language, subtitle, cancel, data);
  if (subtitle && yt_dlp_result == ERROR_YOUTUBE_EXTRACT_FAILED &&
      !(cancel && cancel(data))) {
    // An optional subtitle query must not make an otherwise playable URL fail.
    subtitle->url[0] = '\0';
    yt_dlp_result = yt_dlp_extract_with_options(
        url, yt_dlp_options, output_url, output_size, audio_url, audio_size,
        video_request, audio_request, cancel, data);
  }
  errno_scope_end(extraction_scope, ASCIICHAT_ERRNO_HANDLED);
  if (yt_dlp_result == ASCIICHAT_OK) {
    log_debug("yt-dlp successfully extracted stream URL");
    return ASCIICHAT_OK;
  }
  if (yt_dlp_result == ERROR_NOT_SUPPORTED)
    return SET_ERRNO(
        ERROR_NOT_SUPPORTED,
        "The selected yt-dlp proxy cannot be used for media requests");
  if (yt_dlp_result == ERROR_INVALID_PARAM)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid yt-dlp options");
  audio_url[0] = '\0';
  video_request->headers[0] = video_request->cookies[0] = '\0';
  audio_request->headers[0] = audio_request->cookies[0] = '\0';

  ASCII_OTEL_ATTR_STRING("media.resolver", "ffmpeg");
  log_debug("URL extraction failed; trying the native decoder");

  // For complex sites, try FFmpeg as last resort
  log_debug("yt-dlp failed, trying FFmpeg as fallback for: %s", url);
  SAFE_STRNCPY(output_url, url, output_size - 1);
  output_url[output_size - 1] = '\0';
  log_info("FFmpeg will attempt to handle URL (yt-dlp extraction failed)");
  return ASCIICHAT_OK; // Let FFmpeg try - if it fails, that's ok too
}

/* ============================================================================
 * Media Source Lifecycle
 * ============================================================================
 */

media_source_t *media_source_create(media_source_type_t type,
                                    const char *path) {
  return media_source_create_interruptible(type, path, NULL, NULL);
}

media_source_t *media_source_create_interruptible(media_source_type_t type,
                                                  const char *path,
                                                  bool (*cancel)(void *),
                                                  void *data) {
  ASCII_OTEL_SCOPE(MEDIA_SOURCE_CREATE_INTERRUPTIBLE);
  media_source_t *source =
      SAFE_MALLOC(sizeof(media_source_t), media_source_t *);
  if (!source) {
    SET_ERRNO(ERROR_MEMORY, "Failed to allocate media source");
    return NULL;
  }

  memset(source, 0, sizeof(*source));
  source->type = type;
  source->loop_enabled = false;
  atomic_store_bool(&source->is_paused, false);

  // Initialize mutex for protecting shared decoder access (for YouTube URLs)
  if (mutex_init(&source->decoder_mutex, "media_decoder") != 0) {
    SET_ERRNO(ERROR_MEMORY, "Failed to initialize mutex");
    SAFE_FREE(source);
    return NULL;
  }

  switch (type) {
  case MEDIA_SOURCE_WEBCAM: {
    // Parse webcam index from path (if provided)
    unsigned short int index = 0;
    if (path) {
      char *endptr;
      errno = 0;
      long parsed = strtol(path, &endptr, 10);
      if (*endptr == '\0' && errno == 0 && parsed >= 0 && parsed <= USHRT_MAX) {
        index = (unsigned short int)parsed;
      } else if (*endptr != '\0' || errno != 0) {
        log_error("Invalid webcam index: %s", path);
      }
    }

    source->webcam_index = index;
    if (GET_OPTION(waveform) || GET_OPTION(fft))
      break;
    asciichat_error_t webcam_error =
        webcam_init_context(&source->webcam_ctx, index);
    if (webcam_error != ASCIICHAT_OK) {
      asciichat_error_context_t webcam_context;
      bool has_webcam_context = HAS_ERRNO(&webcam_context);
      // Webcam init failed - log and cleanup
      NOTICE(WARNING, "CAMERA UNAVAILABLE",
             "Failed to initialize webcam device %u: %s", index,
             asciichat_error_format(
                 has_webcam_context ? webcam_context.context_message : NULL,
                 webcam_error));
      // Destroy mutexes before freeing source
      mutex_destroy(&source->decoder_mutex);
      SAFE_FREE(source);

      // Add media-level context while preserving the webcam failure as its
      // cause.
      if (webcam_error == ERROR_WEBCAM_IN_USE) {
        SET_ERRNO(ERROR_WEBCAM_IN_USE, "Webcam device %u is in use", index);
      } else {
        SET_ERRNO(ERROR_WEBCAM, "Failed to initialize webcam device %u", index);
      }
      return NULL;
    }

    log_debug("Media source: Webcam device %u", index);
    break;
  }

  case MEDIA_SOURCE_FILE: {
    asciichat_errno_scope_t media_scope = errno_scope_begin();
    if (!path || path[0] == '\0') {
      SET_ERRNO(ERROR_INVALID_PARAM, "File path is required for FILE source");
      // Destroy mutexes before freeing source
      mutex_destroy(&source->decoder_mutex);
      SAFE_FREE(source);
      return NULL;
    }

    // Resolve URL using smart FFmpeg/yt-dlp routing
    const char *effective_path = path;
    char resolved_url[MEDIA_STREAM_URL_SIZE] = {0};
    char resolved_audio_url[MEDIA_STREAM_URL_SIZE] = {0};
    yt_dlp_request_options_t video_request = {0}, audio_request = {0};
    const char *yt_dlp_options = GET_OPTION(yt_dlp_options);
    const app_callbacks_t *callbacks = app_callbacks_get();
    const bool caption_media = GET_OPTION(detected_mode) == MODE_MIRROR &&
                               callbacks && callbacks->captions_media_text;
    yt_dlp_subtitle_t subtitle = {0};

    log_debug("Resolving URL: %s", path);
    asciichat_error_t resolve_err = media_source_resolve_url(
        path, yt_dlp_options, resolved_url, sizeof(resolved_url),
        resolved_audio_url, sizeof(resolved_audio_url), &video_request,
        &audio_request, caption_media ? &subtitle : NULL,
        caption_media ? GET_OPTION(caption_language) : NULL, cancel, data);
    if (resolve_err != ASCIICHAT_OK) {
      log_debug("Failed to resolve URL %s",
                asciichat_error_format(NULL, resolve_err));
      // Destroy mutexes before freeing source
      mutex_destroy(&source->decoder_mutex);
      SAFE_FREE(source);
      return NULL;
    }
    if (cancel && cancel(data)) {
      mutex_destroy(&source->decoder_mutex);
      SAFE_FREE(source);
      return NULL;
    }
    effective_path = resolved_url;
    log_debug("Using resolved URL for playback");

    // Store original URL for potential re-extraction if needed
    SAFE_STRDUP(source->original_youtube_url, path);
    if (!source->original_youtube_url) {
      log_warn("Failed to cache original URL");
    }

    // Cache file path for potential reopen on loop
    SAFE_STRDUP(source->file_path, effective_path);
    if (!source->file_path) {
      SET_ERRNO(ERROR_MEMORY, "Failed to duplicate file path");
      SAFE_FREE(source->original_youtube_url);
      // Destroy mutexes before freeing source
      mutex_destroy(&source->decoder_mutex);
      SAFE_FREE(source);
      return NULL;
    }

    // Always use separate decoders for video and audio
    // This allows independent read rates and avoids lock contention
    asciichat_errno_scope_t decoder_scope = errno_checkpoint();
    source->video_decoder = ffmpeg_decoder_create_with_request_options(
        effective_path, cancel, data, video_request.headers,
        video_request.cookies,
        video_request.proxy_specified ? video_request.proxy : NULL);
    if (!source->video_decoder) {
      SET_ERRNO(
          ERROR_MEDIA_OPEN,
          "Media initialization failed: video decoder could not open input");
      if (!cancel)
        NOTICE(WARNING, "MEDIA COULD NOT BE OPENED",
               "Failed to open media file for video: %s: %s", effective_path,
               asciichat_error_format(NULL, ERROR_MEDIA_OPEN));
      LOG_ERRNO_IF_SET("Media initialization failed");
      SAFE_FREE(source->file_path);
      SAFE_FREE(source->original_youtube_url);
      // Destroy mutexes before freeing source
      mutex_destroy(&source->decoder_mutex);
      SAFE_FREE(source);
      return NULL;
    }

    ASSERT_NO_ERRNO_SINCE(decoder_scope);

    decoder_scope = errno_checkpoint();
    const char *audio_path =
        resolved_audio_url[0] ? resolved_audio_url : effective_path;
    const yt_dlp_request_options_t *audio_settings =
        resolved_audio_url[0] ? &audio_request : &video_request;
    source->audio_decoder = ffmpeg_decoder_create_with_request_options(
        audio_path, cancel, data, audio_settings->headers,
        audio_settings->cookies,
        audio_settings->proxy_specified ? audio_settings->proxy : NULL);
    if (!source->audio_decoder) {
      SET_ERRNO(
          ERROR_MEDIA_OPEN,
          "Media initialization failed: audio decoder could not open input");
      LOG_ERRNO_IF_SET("Media initialization failed");
      ffmpeg_decoder_destroy(source->video_decoder);
      source->video_decoder = NULL;
      SAFE_FREE(source->file_path);
      SAFE_FREE(source->original_youtube_url);
      // Destroy mutexes before freeing source
      mutex_destroy(&source->decoder_mutex);
      SAFE_FREE(source);
      return NULL;
    }
    source->is_shared_decoder = false;

    ASSERT_NO_ERRNO_SINCE(decoder_scope);
    // yt-dlp emits selected formats in selector order, which may be audio
    // first.
    if (resolved_audio_url[0] &&
        !ffmpeg_decoder_has_video(source->video_decoder) &&
        ffmpeg_decoder_has_video(source->audio_decoder) &&
        ffmpeg_decoder_has_audio(source->video_decoder)) {
      ffmpeg_decoder_t *audio = source->video_decoder;
      source->video_decoder = source->audio_decoder;
      source->audio_decoder = audio;
    }

    if (caption_media && ffmpeg_decoder_has_video(source->video_decoder) &&
        !ffmpeg_decoder_select_subtitles(source->video_decoder,
                                         GET_OPTION(caption_language)) &&
        subtitle.url[0]) {
      const yt_dlp_request_options_t *request = &subtitle.request;
      ffmpeg_decoder_select_remote_subtitles(
          source->video_decoder, subtitle.url, subtitle.format,
          request->headers, request->cookies,
          request->proxy_specified ? request->proxy : NULL);
    }
    // Start prefetch after choosing the decoder that actually contains video.
    asciichat_errno_scope_t prefetch_scope = errno_scope_begin();
    asciichat_error_t prefetch_err =
        ffmpeg_decoder_has_video(source->video_decoder)
            ? ffmpeg_decoder_start_prefetch(source->video_decoder)
            : ASCIICHAT_OK;
    if (prefetch_err != ASCIICHAT_OK) {
      log_error("Failed to start video prefetch thread: %s",
                asciichat_error_format(NULL, prefetch_err));
      ffmpeg_decoder_destroy(source->video_decoder);
      ffmpeg_decoder_destroy(source->audio_decoder);
      SAFE_FREE(source->file_path);
      SAFE_FREE(source->original_youtube_url);
      mutex_destroy(&source->decoder_mutex);
      SAFE_FREE(source);
      return NULL;
    }
    ASSERT_NO_ERRNO_SINCE(prefetch_scope);
    errno_scope_end(prefetch_scope, ASCIICHAT_ERRNO_HANDLED);
    // Both decoders succeeded: failed extraction/prefetch attempts are
    // resolved.
    errno_scope_end(media_scope, ASCIICHAT_ERRNO_DISMISSED);
    ASSERT_NO_ERRNO_SINCE(media_scope);
    log_debug(
        "Media source: URL resolved to stream (separate video/audio decoders)");
    break;
  }

  case MEDIA_SOURCE_STDIN: {
    // Create separate decoders for video and audio from stdin
    source->video_decoder = ffmpeg_decoder_create_stdin();
    if (!source->video_decoder) {
      log_error("Failed to open stdin for video input");
      // Destroy mutexes before freeing source
      mutex_destroy(&source->decoder_mutex);
      SAFE_FREE(source);
      return NULL;
    }

    // Start prefetch thread for stdin video frames
    asciichat_errno_scope_t prefetch_scope = errno_scope_begin();
    asciichat_error_t prefetch_err =
        ffmpeg_decoder_has_video(source->video_decoder)
            ? ffmpeg_decoder_start_prefetch(source->video_decoder)
            : ASCIICHAT_OK;
    if (prefetch_err != ASCIICHAT_OK) {
      log_error("Failed to start stdin video prefetch thread: %s",
                asciichat_error_format(NULL, prefetch_err));
      ffmpeg_decoder_destroy(source->video_decoder);
      SAFE_FREE(source->file_path);
      SAFE_FREE(source->original_youtube_url);
      mutex_destroy(&source->decoder_mutex);
      SAFE_FREE(source);
      return NULL;
    }

    ASSERT_NO_ERRNO_SINCE(prefetch_scope);
    errno_scope_end(prefetch_scope, ASCIICHAT_ERRNO_HANDLED);
    source->audio_decoder = ffmpeg_decoder_create_stdin();
    if (!source->audio_decoder) {
      log_error("Failed to open stdin for audio input");
      ffmpeg_decoder_destroy(source->video_decoder);
      source->video_decoder = NULL;
      // Destroy mutexes before freeing source
      mutex_destroy(&source->decoder_mutex);
      SAFE_FREE(source);
      return NULL;
    }

    log_debug("Media source: stdin (separate video/audio decoders)");
    break;
  }

  case MEDIA_SOURCE_TEST: {
    // Test pattern state is encapsulated in media_source_t
    source->webcam_index = 0;
    source->webcam_ctx = NULL; // No context needed for test pattern
    source->test_pattern = NULL;
    source->test_start_ns = 0;

    log_debug("Media source: Test pattern");
    break;
  }

  default:
    SET_ERRNO(ERROR_INVALID_PARAM, "Unknown media source type: %d", type);
    // Destroy mutexes before freeing source
    mutex_destroy(&source->decoder_mutex);
    SAFE_FREE(source);
    return NULL;
  }

  if ((type == MEDIA_SOURCE_FILE || type == MEDIA_SOURCE_STDIN) &&
      !ffmpeg_decoder_has_video(source->video_decoder) &&
      ffmpeg_decoder_has_audio(source->audio_decoder)) {
    source->audio_only = true;
  }

  /* Register media source with named registry */
  char media_type_str[MEDIA_SOURCE_MEDIA_TYPE_BUFFER_SIZE];
  switch (type) {
  case MEDIA_SOURCE_WEBCAM:
    snprintf(media_type_str, sizeof(media_type_str), "media_source:webcam");
    break;
  case MEDIA_SOURCE_FILE:
    snprintf(media_type_str, sizeof(media_type_str), "media_source:file");
    break;
  case MEDIA_SOURCE_TEST:
    snprintf(media_type_str, sizeof(media_type_str), "media_source:test");
    break;
  default:
    snprintf(media_type_str, sizeof(media_type_str), "media_source:unknown");
    break;
  }
  NAMED_REGISTER(source, media_type_str, "media_source_t", "0x%tx", NULL);

  /* Register media source's sync primitives with hierarchical naming */
  NAMED_REGISTER_MUTEX(&source->decoder_mutex, "decoder_mutex",
                       (uintptr_t)(const void *)(source));
  NAMED_REGISTER_ATOMIC(&source->is_paused, "media_paused", source);

  return source;
}

void media_source_destroy(media_source_t *source) {
  ASCII_OTEL_SCOPE(MEDIA_SOURCE_DESTROY);
  if (!source) {
    return;
  }

  // Cleanup based on type
  if (source->webcam_ctx) {
    webcam_cleanup_context(source->webcam_ctx);
    source->webcam_ctx = NULL;
  }

  // For YouTube (shared decoder), only destroy once
  // For local files (separate decoders), destroy both
  if (source->video_decoder) {
    ffmpeg_decoder_destroy(source->video_decoder);
    source->video_decoder = NULL;
  }

  if (source->audio_decoder) {
    // Don't double-free if audio and video share the same decoder
    if (!source->is_shared_decoder) {
      ffmpeg_decoder_destroy(source->audio_decoder);
    }
    source->audio_decoder = NULL;
  }

  SAFE_FREE(source->file_path);
  SAFE_FREE(source->original_youtube_url);

  // Clean up test pattern frame
  test_pattern_destroy(source->test_pattern);
  source->test_pattern = NULL;

  NAMED_UNREGISTER(&source->is_paused);

  // Destroy mutexes
  mutex_destroy(&source->decoder_mutex);

  SAFE_FREE(source);
}

/* ============================================================================
 * Video Operations
 * ============================================================================
 */

static image_t *read_test_pattern(media_source_t *source) {
  int width = GET_OPTION(width), height = GET_OPTION(height);
  // Preserve a useful source resolution when terminal dimensions are automatic.
  width = width > 0 ? width : 320;
  height = height > 0 ? height * 2 : 240;
  if (!source->test_pattern) {
    if (test_pattern_create(width, height, &source->test_pattern) !=
        ASCIICHAT_OK)
      return NULL;
    source->test_start_ns = time_get_ns();
  } else if (test_pattern_resize(source->test_pattern, width, height) !=
             ASCIICHAT_OK)
    return NULL;
  double elapsed =
      (double)time_elapsed_ns(source->test_start_ns, time_get_ns()) / 1000000.0;
  if (test_pattern_render(source->test_pattern, GET_OPTION(test_pattern_index),
                          elapsed, true) != ASCIICHAT_OK)
    return NULL;
  return test_pattern_image(source->test_pattern);
}

asciichat_error_t media_source_start_video(media_source_t *source) {
  ASCII_OTEL_SCOPE(MEDIA_SOURCE_START_VIDEO);
  if (!source)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Missing media source");
  if ((!source->audio_only && source->type != MEDIA_SOURCE_WEBCAM) ||
      source->webcam_ctx || GET_OPTION(test_pattern) || GET_OPTION(waveform) ||
      GET_OPTION(fft))
    return ASCIICHAT_OK;
  if (source->type != MEDIA_SOURCE_WEBCAM)
    source->webcam_index = (unsigned short)GET_OPTION(webcam_index);
  asciichat_error_t err =
      webcam_init_context(&source->webcam_ctx, source->webcam_index);
  if (err != ASCIICHAT_OK)
    return SET_ERRNO(err, "Audio-only media requires webcam %u",
                     source->webcam_index);
  log_info("Audio-only media: using webcam %u for video", source->webcam_index);
  return ASCIICHAT_OK;
}

bool media_source_uses_webcam(media_source_t *source) {
  return source && !GET_OPTION(test_pattern) && !GET_OPTION(waveform) &&
         !GET_OPTION(fft) &&
         (source->type == MEDIA_SOURCE_WEBCAM || source->audio_only);
}

image_t *media_source_read_video(media_source_t *source) {
  ASCII_OTEL_SCOPE(MEDIA_SOURCE_READ_VIDEO);
  if (!source) {
    return NULL;
  }

  // Check pause state (thread-safe)
  bool is_paused = atomic_load_bool(&source->is_paused);

  // Return NULL immediately if paused (maintaining position)
  if (is_paused) {
    return NULL;
  }

  if (source->audio_only && media_source_at_end(source))
    return NULL;
  // Audio visualizations replace the image at display time and need only a
  // frame clock.
  if ((source->audio_only && GET_OPTION(test_pattern)) ||
      ((source->audio_only || source->type == MEDIA_SOURCE_WEBCAM) &&
       (GET_OPTION(waveform) || GET_OPTION(fft))))
    return read_test_pattern(source);
  if ((source->audio_only || source->type == MEDIA_SOURCE_WEBCAM) &&
      !source->webcam_ctx) {
    if (media_source_start_video(source) != ASCIICHAT_OK)
      return NULL;
  }
  if (source->webcam_ctx)
    return webcam_read_context(source->webcam_ctx);

  switch (source->type) {
  case MEDIA_SOURCE_WEBCAM:
    // Read from webcam
    if (source->webcam_ctx) {
      return webcam_read_context(source->webcam_ctx);
    }
    return NULL;

  case MEDIA_SOURCE_TEST: {
    return read_test_pattern(source);
  }

  case MEDIA_SOURCE_FILE:
  case MEDIA_SOURCE_STDIN: {
    if (!source->video_decoder) {
      return NULL;
    }

    // Lock shared decoder if YouTube URL (protect against concurrent audio
    // thread access)
    if (source->is_shared_decoder) {
      mutex_lock(&source->decoder_mutex);
    }

    uint64_t frame_read_start_ns = time_get_ns();
    image_t *frame = ffmpeg_decoder_read_video_frame(source->video_decoder);
    uint64_t frame_read_ns =
        time_elapsed_ns(frame_read_start_ns, time_get_ns());

    // Track frame reading statistics for FPS diagnosis
    static uint64_t total_attempts = 0;
    static uint64_t successful_frames = 0;
    static uint64_t null_frame_count = 0;
    static uint64_t total_read_time_ns = 0;
    static uint64_t max_read_time_ns = 0;

    total_attempts++;
    if (frame) {
      successful_frames++;
      total_read_time_ns += frame_read_ns;
      if (frame_read_ns > max_read_time_ns) {
        max_read_time_ns = frame_read_ns;
      }

      // Log statistics every 30 successful frames
      if (successful_frames % 30 == 0) {
        double avg_read_ms =
            (double)total_read_time_ns / (double)successful_frames / NS_PER_MS;
        double max_read_ms = (double)max_read_time_ns / NS_PER_MS;
        double null_rate =
            (double)null_frame_count * 100.0 / (double)total_attempts;
        log_debug_every(3 * US_PER_SEC_INT,
                        "FRAME_STATS[%lu]: avg_read=%.2f ms, max_read=%.2f ms, "
                        "null_rate=%.1f%% "
                        "(%lu null/%lu attempts)",
                        successful_frames, avg_read_ms, max_read_ms, null_rate,
                        null_frame_count, total_attempts);
      }
    } else {
      null_frame_count++;
    }

    // Handle EOF with loop
    if (!frame && ffmpeg_decoder_at_end(source->video_decoder)) {
      if (source->loop_enabled && source->type == MEDIA_SOURCE_FILE) {
        log_debug("End of file reached, rewinding for loop");
        if (media_source_rewind(source) == ASCIICHAT_OK) {
          // Try reading again after rewind
          frame = ffmpeg_decoder_read_video_frame(source->video_decoder);
        }
      }
    }

    // Unlock shared decoder
    if (source->is_shared_decoder) {
      mutex_unlock(&source->decoder_mutex);
    }

    return frame;
  }

  default:
    return NULL;
  }
}

bool media_source_has_video(media_source_t *source) {
  if (!source) {
    return false;
  }

  switch (source->type) {
  case MEDIA_SOURCE_WEBCAM:
  case MEDIA_SOURCE_TEST:
    return true; // Webcam/test always has video

  case MEDIA_SOURCE_FILE:
  case MEDIA_SOURCE_STDIN:
    return source->audio_only ||
           (source->video_decoder &&
            ffmpeg_decoder_has_video(source->video_decoder));

  default:
    return false;
  }
}

/* ============================================================================
 * Audio Operations
 * ============================================================================
 */

size_t media_source_read_audio(media_source_t *source, float *buffer,
                               size_t num_samples) {
  ASCII_OTEL_SCOPE(MEDIA_SOURCE_READ_AUDIO);
  if (!source || !buffer || num_samples == 0) {
    return 0;
  }

  static uint64_t call_count = 0;
  call_count++;
  if (call_count <= 5 || call_count % 1000 == 0) {
    log_debug("#%lu: source_type=%d num_samples=%zu", call_count, source->type,
              num_samples);
  }

  // Check pause state (thread-safe)
  bool is_paused = atomic_load_bool(&source->is_paused);

  // Return silence immediately if paused (maintaining position)
  if (is_paused) {
    memset(buffer, 0, num_samples * sizeof(float));
    return num_samples;
  }

  switch (source->type) {
  case MEDIA_SOURCE_WEBCAM:
  case MEDIA_SOURCE_TEST:
    // Webcam/test pattern don't provide audio
    return 0;

  case MEDIA_SOURCE_FILE:
  case MEDIA_SOURCE_STDIN: {
    if (!source->audio_decoder) {
      log_warn_every(US_PER_SEC_INT, "audio_decoder is NULL!");
      return 0;
    }

    // Lock shared decoder if YouTube URL (protect against concurrent video
    // thread access)
    if (source->is_shared_decoder) {
      mutex_lock(&source->decoder_mutex);
    }

    double audio_pos_before_read =
        ffmpeg_decoder_get_position(source->audio_decoder);
    size_t samples_read = ffmpeg_decoder_read_audio_samples(
        source->audio_decoder, buffer, num_samples);
    double audio_pos_after_read =
        ffmpeg_decoder_get_position(source->audio_decoder);

    static double last_audio_pos = 0;
    if (audio_pos_after_read >= 0 && last_audio_pos >= 0 &&
        audio_pos_after_read < last_audio_pos) {
      log_debug_every(
          US_PER_SEC_INT,
          "Audio position moved backward: %.2f Ã¢â€ â€™ %.2f (LOOPING!)",
          last_audio_pos, audio_pos_after_read);
    }
    if (audio_pos_after_read >= 0) {
      last_audio_pos = audio_pos_after_read;
    }

    log_debug_every(US_PER_SEC_INT,
                    "Audio: read %zu samples, pos %.2f Ã¢â€ â€™ %.2f",
                    samples_read, audio_pos_before_read, audio_pos_after_read);

    // Handle EOF with loop
    if (samples_read == 0 && ffmpeg_decoder_at_end(source->audio_decoder)) {
      if (source->loop_enabled && source->type == MEDIA_SOURCE_FILE) {
        log_debug("End of file reached (audio), rewinding for loop");
        if (media_source_rewind(source) == ASCIICHAT_OK) {
          // Try reading again after rewind
          samples_read = ffmpeg_decoder_read_audio_samples(
              source->audio_decoder, buffer, num_samples);
        }
      }
    }

    // Unlock shared decoder
    if (source->is_shared_decoder) {
      mutex_unlock(&source->decoder_mutex);
    }

    return samples_read;
  }

  default:
    return 0;
  }
}

bool media_source_has_audio(media_source_t *source) {
  if (!source) {
    return false;
  }

  switch (source->type) {
  case MEDIA_SOURCE_WEBCAM:
  case MEDIA_SOURCE_TEST:
    return false; // Webcam/test don't have audio

  case MEDIA_SOURCE_FILE:
  case MEDIA_SOURCE_STDIN:
    return source->audio_decoder &&
           ffmpeg_decoder_has_audio(source->audio_decoder);

  default:
    return false;
  }
}

/* ============================================================================
 * Playback Control
 * ============================================================================
 */

void media_source_set_loop(media_source_t *source, bool loop) {
  if (!source) {
    return;
  }

  source->loop_enabled = loop;

  if (loop && source->type == MEDIA_SOURCE_STDIN) {
    log_warn("Loop mode not supported for stdin input (cannot seek)");
  }
}

bool media_source_audio_at_end(media_source_t *source) {
  return source && source->audio_decoder && !source->loop_enabled &&
         ffmpeg_decoder_at_end(source->audio_decoder);
}

bool media_source_at_end(media_source_t *source) {
  if (!source) {
    return true;
  }

  switch (source->type) {
  case MEDIA_SOURCE_WEBCAM:
  case MEDIA_SOURCE_TEST:
    return false; // Webcam never ends

  case MEDIA_SOURCE_FILE:
  case MEDIA_SOURCE_STDIN:
    if (!source->video_decoder) {
      return true;
    }
    // If loop is enabled, we never truly reach end
    if (source->loop_enabled && source->type == MEDIA_SOURCE_FILE) {
      return false;
    }
    if (source->audio_only)
      return source->audio_decoder &&
             ffmpeg_decoder_at_end(source->audio_decoder);
    return ffmpeg_decoder_at_end(source->video_decoder);

  default:
    return true;
  }
}

asciichat_error_t media_source_rewind(media_source_t *source) {
  ASCII_OTEL_SCOPE(MEDIA_SOURCE_REWIND);
  if (!source) {
    return ERROR_INVALID_PARAM;
  }

  switch (source->type) {
  case MEDIA_SOURCE_WEBCAM:
  case MEDIA_SOURCE_TEST:
    return ASCIICHAT_OK; // No-op for webcam

  case MEDIA_SOURCE_FILE:
    if (!source->video_decoder && !source->audio_decoder) {
      return ERROR_INVALID_PARAM;
    }

    // Lock shared decoder if YouTube URL (protect against concurrent thread
    // access)
    if (source->is_shared_decoder) {
      mutex_lock(&source->decoder_mutex);
    }

    // Rewind video decoder
    asciichat_error_t video_result =
        source->video_decoder ? ffmpeg_decoder_rewind(source->video_decoder)
                              : ASCIICHAT_OK;
    if (video_result != ASCIICHAT_OK) {
      if (source->is_shared_decoder) {
        mutex_unlock(&source->decoder_mutex);
      }
      return video_result;
    }

    // For YouTube (shared decoder), don't rewind audio separately
    // For local files (separate decoders), rewind audio too
    asciichat_error_t result = ASCIICHAT_OK;
    if (!source->is_shared_decoder && source->audio_decoder) {
      result = ffmpeg_decoder_rewind(source->audio_decoder);
    }

    // Unlock shared decoder
    if (source->is_shared_decoder) {
      mutex_unlock(&source->decoder_mutex);
    }

    return result;

  case MEDIA_SOURCE_STDIN:
    return ERROR_NOT_SUPPORTED; // Cannot seek stdin

  default:
    return ERROR_INVALID_PARAM;
  }
}

asciichat_error_t media_source_seek(media_source_t *source,
                                    double timestamp_sec) {
  ASCII_OTEL_SCOPE(MEDIA_SOURCE_SEEK);
  if (!source) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Media source is NULL");
    return ERROR_INVALID_PARAM;
  }

  if (timestamp_sec < 0.0) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Timestamp must be >= 0.0");
    return ERROR_INVALID_PARAM;
  }

  // WEBCAM and TEST sources: no-op (always return OK)
  if (source->type == MEDIA_SOURCE_WEBCAM ||
      source->type == MEDIA_SOURCE_TEST) {
    return ASCIICHAT_OK;
  }

  // STDIN: not supported
  if (source->type == MEDIA_SOURCE_STDIN) {
    SET_ERRNO(ERROR_NOT_SUPPORTED, "Cannot seek stdin");
    return ERROR_NOT_SUPPORTED;
  }

  asciichat_error_t result = ASCIICHAT_OK;

  // Clear audio playback buffer BEFORE seeking to prevent old audio from being
  // queued This ensures fresh audio starts playing immediately after seek
  // completes
  if (source->audio_ctx) {
    audio_context_t *audio_ctx = (audio_context_t *)source->audio_ctx;
    if (audio_ctx->playback_buffer) {
      audio_ring_buffer_clear(audio_ctx->playback_buffer);
    }
  }

  // The seeking_in_progress flag in decoders blocks prefetch thread
  // seeking_in_progress coordinates with audio callback via condition variable

  uint64_t seek_start_ns = time_get_ns();
  if (source->video_decoder) {
    double video_pos_before =
        ffmpeg_decoder_get_position(source->video_decoder);
    asciichat_error_t video_err =
        ffmpeg_decoder_seek_to_timestamp(source->video_decoder, timestamp_sec);
    double video_pos_after = ffmpeg_decoder_get_position(source->video_decoder);
    uint64_t video_seek_ns = time_elapsed_ns(seek_start_ns, time_get_ns());
    char video_seek_str[TIME_DURATION_BUFFER_SIZE];
    time_pretty(video_seek_ns, -1, video_seek_str, sizeof(video_seek_str));
    if (video_err != ASCIICHAT_OK) {
      log_warn("Video seek to %.2f failed %s (took %s)", timestamp_sec,
               asciichat_error_format(NULL, video_err), video_seek_str);
      result = video_err;
    } else {
      log_debug("Video SEEK: %.2f Ã¢â€ â€™ %.2f sec (target %.2f, took %s)",
                video_pos_before, video_pos_after, timestamp_sec,
                video_seek_str);
    }
  }

  // Seek audio decoder (if separate from video)
  if (source->audio_decoder && !source->is_shared_decoder) {
    log_debug("=== Starting audio seek to %.2f sec ===", timestamp_sec);
    uint64_t audio_seek_start_ns = time_get_ns();
    double audio_pos_before =
        ffmpeg_decoder_get_position(source->audio_decoder);
    log_debug("Audio position before seek: %.2f", audio_pos_before);
    asciichat_error_t audio_err =
        ffmpeg_decoder_seek_to_timestamp(source->audio_decoder, timestamp_sec);
    double audio_pos_after = ffmpeg_decoder_get_position(source->audio_decoder);
    uint64_t audio_seek_ns =
        time_elapsed_ns(audio_seek_start_ns, time_get_ns());
    log_debug("Audio position after seek: %.2f", audio_pos_after);
    char audio_seek_str[TIME_DURATION_BUFFER_SIZE];
    time_pretty(audio_seek_ns, -1, audio_seek_str, sizeof(audio_seek_str));
    if (audio_err != ASCIICHAT_OK) {
      log_warn("Audio seek to %.2f failed %s (took %s)", timestamp_sec,
               asciichat_error_format(NULL, audio_err), audio_seek_str);
      result = audio_err;
    } else {
      log_debug(
          "Audio SEEK COMPLETE: %.2f Ã¢â€ â€™ %.2f sec (target %.2f, took %s)",
          audio_pos_before, audio_pos_after, timestamp_sec, audio_seek_str);
    }
  }

  // Prefetch thread automatically resumes when seeking_in_progress is cleared
  // and signaled

  return result;
}

media_source_type_t media_source_get_type(media_source_t *source) {
  return source ? source->type : MEDIA_SOURCE_TEST;
}

double media_source_get_duration(media_source_t *source) {
  if (!source) {
    return -1.0;
  }

  switch (source->type) {
  case MEDIA_SOURCE_WEBCAM:
  case MEDIA_SOURCE_TEST:
    return -1.0; // Infinite

  case MEDIA_SOURCE_FILE:
  case MEDIA_SOURCE_STDIN:
    if (!source->video_decoder) {
      return -1.0;
    }
    return ffmpeg_decoder_get_duration(source->video_decoder);

  default:
    return -1.0;
  }
}

double media_source_get_position(media_source_t *source) {
  if (!source) {
    return -1.0;
  }

  switch (source->type) {
  case MEDIA_SOURCE_WEBCAM:
  case MEDIA_SOURCE_TEST:
    return -1.0; // No position concept

  case MEDIA_SOURCE_FILE:
  case MEDIA_SOURCE_STDIN:
    if (!source->video_decoder) {
      return -1.0;
    }
    return ffmpeg_decoder_get_position(
        source->audio_only ? source->audio_decoder : source->video_decoder);

  default:
    return -1.0;
  }
}

bool media_source_video_subtitle(media_source_t *source, char *text,
                                 size_t capacity) {
  return ffmpeg_decoder_video_subtitle(source ? source->video_decoder : NULL,
                                       text, capacity);
}

double media_source_get_video_fps(media_source_t *source) {
  if (!source) {
    return 0.0;
  }

  switch (source->type) {
  case MEDIA_SOURCE_WEBCAM:
    return source->webcam_ctx ? webcam_get_fps(source->webcam_ctx) : 0.0;
  case MEDIA_SOURCE_TEST:
    return 0.0;

  case MEDIA_SOURCE_FILE:
  case MEDIA_SOURCE_STDIN:
    if (!source->video_decoder) {
      return 0.0;
    }
    return ffmpeg_decoder_get_video_fps(source->video_decoder);

  default:
    return 0.0;
  }
}

/* ============================================================================
 * Pause/Resume Control
 * ============================================================================
 */

void media_source_pause(media_source_t *source) {
  if (!source) {
    return;
  }
  atomic_store_bool(&source->is_paused, true);
}

void media_source_resume(media_source_t *source) {
  if (!source) {
    return;
  }
  atomic_store_bool(&source->is_paused, false);
}

bool media_source_is_paused(media_source_t *source) {
  if (!source) {
    return false;
  }
  return atomic_load_bool(&source->is_paused);
}

void media_source_toggle_pause(media_source_t *source) {
  if (!source) {
    return;
  }
  bool paused = atomic_load_bool(&source->is_paused);
  while (!atomic_cas_bool(&source->is_paused, &paused, !paused)) {
  }
}

void media_source_set_audio_context(media_source_t *source, void *audio_ctx) {
  if (source) {
    source->audio_ctx = audio_ctx;
  }
}

void media_source_set_exit_callback(media_source_t *source,
                                    bool (*should_exit_callback)(void *),
                                    void *user_data) {
  if (!source) {
    return;
  }

  // Set exit callback on video decoder if present
  if (source->video_decoder) {
    ffmpeg_decoder_set_exit_callback(source->video_decoder,
                                     should_exit_callback, user_data);
  }

  // Set exit callback on audio decoder if present (only if different from video
  // decoder)
  if (source->audio_decoder && source->audio_decoder != source->video_decoder) {
    ffmpeg_decoder_set_exit_callback(source->audio_decoder,
                                     should_exit_callback, user_data);
  }
}

/** @} */
