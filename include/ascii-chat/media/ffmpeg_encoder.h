/**
 * @weakgroup media
 * @{
 */

/**
 * @file
 * @ingroup media
 * @brief FFmpeg video/image file encoder — codec selected from file extension
 *
 * @section ffmpeg_encoder_overview Overview
 *
 * The FFmpeg encoder provides a simple interface for encoding video frames or
 * images to disk. The encoder automatically detects the output format and codec
 * from the file extension, handling all necessary color space conversions and
 * encoder configuration.
 *
 * **Input format:** RGBA (8-bit per channel, 32-bit per pixel)
 * **Output:** File on disk with automatic format/codec detection
 *
 * @section ffmpeg_encoder_formats Supported Formats & Codecs
 *
 * | Extension | Container | Video Codec | Audio Codec | Pixel Format | Use Case
 * |
 * |---|---|---|---|---|---|
 * | .mp4, .mov | MP4 | H.264 | AAC | YUV420P | General streaming, web playback
 * | | .mkv | Matroska | H.264 | AAC | YUV420P | High-quality archival, flexible
 * codecs | | .webm | WebM | VP9 | Opus | YUV420P | Web-optimized streaming,
 * best compression | | .avi | AVI | MPEG-4 | PCM | YUV420P | Legacy format,
 * older systems | | .flv | Flash | H.264 | AAC | YUV420P | Flash video,
 * streaming history | | .ogv, .ogg | Ogg | Theora | Vorbis | YUV420P |
 * Free/open-source streaming | | .3gp | 3GP | H.264 | AAC | YUV420P | Mobile
 * devices, low bitrate | | .gif | GIF | GIF | None | Palette | Animated clips,
 * social media | | .png | Image | PNG | None | RGB24 | Lossless still images,
 * single frame | | .jpg, .jpeg | Image | MJPEG | None | YUVJ420P | Lossy still
 * images, single frame |
 *
 * **Default format:** MP4 (if extension not recognized)
 * **Audio:** Automatically selected based on container; image formats are
 * audio-free
 *
 * @section ffmpeg_encoder_options Encoder Options & Quality Tradeoffs
 *
 * **Automatic Bitrate Calculation:**
 * - Based on resolution: ~1 Mbps per megapixel
 * - Range: 500 kbps (minimum) to 5000 kbps (maximum)
 * - Formula: `bitrate_kbps = (width × height) / 1024`, clamped to [500, 5000]
 * - Provides reasonable quality for most use cases without manual tuning
 *
 * **Color Space Conversion:**
 * - Input: RGBA (32-bit color, matches terminal renderer framebuffer)
 * - Conversion method: libswscale with SWS_BICUBIC algorithm
 * - SWS_BICUBIC: Bicubic interpolation offering good quality-to-speed balance
 * - Pixel format selection:
 *   - YUV420P: Video formats (H.264, VP9, MPEG-4) — standard ITU-R BT.601
 * conversion
 *   - YUVJ420P: JPEG-based formats (MJPEG) — uses full-range YUV (0-255)
 *   - RGB24: Lossless formats (PNG, GIF) — preserves exact RGB values
 *
 * **Quality vs. Performance:**
 * - H.264: Best compression, moderate speed (suitable for streaming)
 * - VP9: Better quality/size ratio, slower encoding (smaller files)
 * - PNG: Lossless, larger files, very slow encoding (use for critical frames)
 * - GIF: Lossless animation, severely limited palette (max 256 colors)
 * - MJPEG: Fast single-frame capture, reasonable compression
 *
 * **Single-Frame Image Handling:**
 * - PNG and JPEG formats (`.png`, `.jpg`, `.jpeg`) output only one frame
 * - Multiple ffmpeg_encoder_write_frame() calls write subsequent frames to the
 * same file
 * - Useful for snapshots or periodic frame capture
 *
 * @section ffmpeg_encoder_usage Usage Examples
 *
 * **Encode video to MP4 (default format):**
 * @code
 * ffmpeg_encoder_t *enc;
 * asciichat_error_t err = ffmpeg_encoder_create("output.mp4", 1920, 1080, 30,
 * &enc); if (err != ASCIICHAT_OK) {
 *     // Handle error
 * }
 *
 * // Write frames (RGBA format, pitch in bytes per row)
 * uint8_t *frame_rgba = get_frame_data();
 * int pitch = 1920 * 4;  // 1920 pixels × 4 bytes per pixel (RGBA)
 * ffmpeg_encoder_write_frame(enc, frame_rgb, pitch);
 *
 * // Cleanup and finalize file
 * ffmpeg_encoder_destroy(enc);
 * @endcode
 *
 * **High-quality WebM encoding (better compression than H.264):**
 * @code
 * // Simply use .webm extension
 * ffmpeg_encoder_t *enc;
 * ffmpeg_encoder_create("output.webm", 1920, 1080, 24, &enc);
 * // ... write frames ...
 * ffmpeg_encoder_destroy(enc);
 * @endcode
 *
 * **Capture single frame to PNG (lossless snapshot):**
 * @code
 * ffmpeg_encoder_t *enc;
 * ffmpeg_encoder_create("snapshot.png", 1920, 1080, 1, &enc);
 * uint8_t *frame = capture_frame();
 * ffmpeg_encoder_write_frame(enc, frame, 1920 * 3);
 * ffmpeg_encoder_destroy(enc);  // Finalizes and closes file
 * @endcode
 *
 * **Animated GIF from frame sequence:**
 * @code
 * ffmpeg_encoder_t *enc;
 * ffmpeg_encoder_create("animation.gif", 640, 480, 10, &enc);  // 10 FPS
 * for (int i = 0; i < num_frames; i++) {
 *     uint8_t *frame = get_frame(i);
 *     ffmpeg_encoder_write_frame(enc, frame, 640 * 3);
 * }
 * ffmpeg_encoder_destroy(enc);  // Finalizes GIF with palette
 * @endcode
 *
 * @section ffmpeg_encoder_pitfalls Common Pitfalls & Best Practices
 *
 * **1. Pitch/Stride Parameter:**
 * - `pitch` is the byte offset from one row to the next
 * - For tightly-packed RGB: `pitch = width × 3`
 * - For aligned/padded buffers: use actual row size (may be larger)
 * - Must match the actual memory layout of the input buffer
 *
 * **2. Memory Management:**
 * - Input frame data is NOT owned by encoder — caller must manage
 * - Output file is owned by encoder and written/closed by
 * ffmpeg_encoder_destroy()
 * - All resources freed in ffmpeg_encoder_destroy() — always call it
 *
 * **3. Error Recovery:**
 * - Encoder is NOT usable after any error from ffmpeg_encoder_write_frame()
 * - Must call ffmpeg_encoder_destroy() to clean up and finalize file
 * - If file operations fail, file may be partially written
 *
 * **4. File Extension Sensitivity:**
 * - Extension matching is case-sensitive on Unix-like systems
 * - Use lowercase extensions (.mp4 not .MP4) for maximum compatibility
 * - Unknown extension defaults to MP4 H.264
 *
 * **5. Platform Support:**
 * - This encoder is NOT AVAILABLE on Windows (_WIN32)
 * - Only POSIX systems (Linux, macOS) are supported
 *
 * @section ffmpeg_encoder_performance Performance Considerations
 *
 * **Encoding Speed (relative):**
 * - Fastest: GIF, MJPEG (lossless single-frame)
 * - Fast: H.264 with default bitrate
 * - Medium: VP9 (better compression at cost of speed)
 * - Slow: PNG (lossless color preservation)
 *
 * **File Size (for 1080p @ 30fps, 10 seconds):**
 * - MP4 H.264: ~50-100 MB (depends on bitrate)
 * - WebM VP9: ~30-60 MB (better compression)
 * - AVI MPEG-4: ~100-150 MB (less efficient compression)
 * - PNG: ~100+ MB per frame (lossless, single frame only)
 * - GIF: ~200+ MB for 300 frames (palette limited)
 *
 * **Bitrate Impact on Quality:**
 * - Default bitrate is calculated for acceptable quality at various resolutions
 * - For critical content (e.g., document sharing), consider PNG for single
 * frames
 * - For streaming, MP4 H.264 offers best balance of quality, compatibility, and
 * size
 * - VP9 recommended for highest quality requirements when file size isn't
 * critical
 */
#pragma once
#include <ascii-chat/asciichat_errno.h>
#include <stdint.h>
#include <stdio.h>

/** Borrow a stream that receives a copy of muxed stdout recordings.
 * Configure before starting the render session and clear after it ends.
 */
ASCIICHAT_API void ffmpeg_encoder_set_stdout_copy(FILE *stream);

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ffmpeg_encoder_s ffmpeg_encoder_t;

/**
 * Create and initialize a video/image encoder.
 *
 * The output format and codec are automatically determined from the file
 * extension. See @ref ffmpeg_encoder_formats for supported formats.
 *
 * **Bitrate:** Automatically calculated from resolution (~1 Mbps per megapixel,
 * clamped to 500-5000 kbps).
 *
 * **Color Space:** Input is expected in RGBA format. Internal conversion to the
 * appropriate output pixel format (YUV420P for video, RGB24 for PNG, YUVJ420P
 * for JPEG) is handled automatically.
 *
 * @param output_path Path to the output file (extension determines format and
 * codec)
 * @param width_px    Video width in pixels (must be > 0)
 * @param height_px   Video height in pixels (must be > 0)
 * @param fps         Frames per second (must be > 0)
 * @param[out] out    Pointer to encoder handle (set on success)
 *
 * @return ASCIICHAT_OK on success, error code otherwise
 *
 * @note The encoder acquires resources (file handles, memory buffers) that must
 * be released with ffmpeg_encoder_destroy(). Failure to do so may leak file
 * handles and memory.
 *
 * @see ffmpeg_encoder_write_frame, ffmpeg_encoder_destroy,
 * ffmpeg_encoder_formats
 */
asciichat_error_t ffmpeg_encoder_create(const char *output_path, int width_px,
                                        int height_px, int fps,
                                        ffmpeg_encoder_t **out);

/** Create an encoder that scales RGBA input to the requested video dimensions.
 */
asciichat_error_t ffmpeg_encoder_create_scaled(const char *output_path,
                                               int source_width,
                                               int source_height, int width_px,
                                               int height_px, int fps,
                                               ffmpeg_encoder_t **out);

/**
 * Write a single video frame to the output file.
 *
 * The frame must be in RGBA format (8-bit per channel, 32-bit per pixel).
 * Internal color space conversion is performed automatically based on the
 * output format (see @ref ffmpeg_encoder_options for details).
 *
 * **Pitch Parameter:**
 * The `pitch` parameter specifies the byte offset from one row to the next.
 * For tightly-packed RGBA data: `pitch = width_px × 4`.
 * For padded/aligned buffers: `pitch` must reflect the actual row size.
 *
 * **Timestamp Parameter:**
 * The `captured_ns` parameter is the wall-clock timestamp (in nanoseconds) when
 * the frame was captured. This ensures video playback uses actual capture
 * timing, not encoder processing time. For correct frame timing in the output
 * video, captured_ns should be the time when the frame was acquired from the
 * media source.
 *
 * @param enc         Encoder handle (created with ffmpeg_encoder_create())
 * @param rgb         Pointer to frame data in RGBA format (not copied, used
 * immediately)
 * @param pitch       Byte offset between rows (must match actual buffer layout)
 * @param captured_ns Wall-clock timestamp in nanoseconds when frame was
 * captured
 *
 * @return ASCIICHAT_OK on success, error code otherwise
 *
 * @note Input frame data is NOT owned by the encoder. The caller must ensure
 *       the buffer remains valid throughout the call.
 *
 * @note For image-only formats (PNG, JPEG), only the last frame written is
 * kept. Previous frames are discarded when the next frame is written.
 *
 * @see ffmpeg_encoder_create, ffmpeg_encoder_destroy
 */
asciichat_error_t ffmpeg_encoder_write_frame(ffmpeg_encoder_t *enc,
                                             const uint8_t *rgb, int pitch,
                                             uint64_t captured_ns);

/**
 * Write audio samples to the output file.
 *
 * Encodes and writes audio samples to the output file. Audio samples must be in
 * 48kHz mono float32 format. The function internally buffers and accumulates
 * samples into codec frames before encoding.
 *
 * **Audio Format Requirements:**
 * - Sample rate: 48000 Hz (48 kHz)
 * - Channels: Mono (1 channel)
 * - Format: 32-bit IEEE float (AV_SAMPLE_FMT_FLT)
 *
 * **Notes:**
 * - Audio is only written if the output format supports audio (MP4, WebM, AVI).
 * - Image formats (PNG, JPEG, GIF) ignore audio writes.
 * - Samples are buffered internally and encoded in chunks as needed.
 * - Timing is automatically synchronized with video using PTS (presentation
 * timestamp).
 *
 * @param enc       Encoder handle (created with ffmpeg_encoder_create())
 * @param samples   Pointer to audio samples in float32 format (not owned, used
 * immediately)
 * @param num_samples Number of samples to write (must be > 0)
 *
 * @return ASCIICHAT_OK on success, error code otherwise
 *
 * @note Input sample data is NOT owned by the encoder. The caller must ensure
 *       the buffer remains valid throughout the call.
 * @note Safe to call on encoders without audio streams (no-op).
 *
 * @see ffmpeg_encoder_create, ffmpeg_encoder_write_frame
 */
asciichat_error_t ffmpeg_encoder_write_audio(ffmpeg_encoder_t *enc,
                                             const float *samples,
                                             int num_samples);

/**
 * Set the actual wall-clock duration for snapshot mode frame timing.
 *
 * In snapshot mode, frames are captured over a wall-clock duration (e.g., 3
 * seconds of real time). This function should be called after all frames are
 * captured to provide the actual elapsed time, allowing the encoder to
 * calculate correct frame durations so the output video duration matches the
 * actual capture time.
 *
 * @param enc              Encoder handle (created with ffmpeg_encoder_create())
 * @param actual_duration_sec Actual wall-clock duration in seconds (e.g., 3.5
 * for 3.5 seconds)
 *
 * @note Only used in snapshot mode. In normal mode, this is ignored.
 * @note Should be called before ffmpeg_encoder_destroy() for the adjustment to
 * take effect.
 * @note If not called, frame durations are calculated from FPS, which may not
 * match actual wall-clock capture time.
 *
 * @see ffmpeg_encoder_create, ffmpeg_encoder_destroy
 */
void ffmpeg_encoder_set_snapshot_actual_duration(ffmpeg_encoder_t *enc,
                                                 double actual_duration_sec);

/**
 * Close and finalize the output file, releasing all encoder resources.
 *
 * This function flushes any pending frames in the encoder, writes the file
 * trailer, and releases all allocated resources (memory buffers, file handles,
 * codecs).
 *
 * **Critical:** This MUST be called to properly finalize the output file.
 * Without this call, the file may be incomplete or unplayable.
 *
 * @param enc Encoder handle (created with ffmpeg_encoder_create())
 *
 * @return ASCIICHAT_OK on success (currently always succeeds)
 *
 * @note Safe to call with NULL pointer (returns ASCIICHAT_OK).
 * @note After this call, `enc` must not be used again.
 * @note The output file is NOT guaranteed to be complete until this function
 * returns.
 *
 * @see ffmpeg_encoder_create
 */
asciichat_error_t ffmpeg_encoder_destroy(ffmpeg_encoder_t *enc);

void ffmpeg_encoder_set_live_timing(ffmpeg_encoder_t *enc);

#ifdef __cplusplus
}
#endif

/** @} */
