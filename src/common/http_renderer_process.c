/**
 * @file
 * @ingroup http_api
 */

/**
 * @weakgroup http_api
 * @{
 */

/* Existing buffer budgets in bytes, including NUL for text storage. */
#define MCP_RENDER_ENV_CAPACITY 16

#include "http_renderer.h"
#include <ascii-chat/util/time.h>
#include <libplatform/filesystem.h>
#include <signal.h>
#include <sodium.h>
#include <string.h>
#include <uv.h>

// libuv supplies portable process and pipe I/O; each renderer owns its event
// loop.
typedef struct {
  uv_loop_t loop;
  uv_process_t process;
  uv_pipe_t output, errors;
  uv_timer_t timer;
  atomic_t *cancelled;
  http_renderer_process_result_t *result;
  uint64_t started, exit_time;
  size_t text_limit;
  unsigned timeout;
  bool exited, failed, stopped;
  /**
   * @brief This is the handoff point for render worker. Callers fill `loop`,
   * `process`, `output`, `errors` before passing it on; consumers read the
   * values during the operation and return ownership only where the member
   * contract explicitly says they do.
   */
} render_worker_t;
static void stop_worker(render_worker_t *w, const char *reason) {
  if (w->failed)
    return;
  w->failed = true;
  w->stopped = true;
  SAFE_STRNCPY(w->result->error, reason, sizeof(w->result->error));
  if (!w->exited)
    uv_process_kill(&w->process, SIGKILL);
}
static void allocate(uv_handle_t *handle, size_t suggested, uv_buf_t *buf) {
  (void)handle;
  (void)suggested;
  buf->len = 16384;
  buf->base = SAFE_MALLOC(buf->len, char *);
}
static void read_output(uv_stream_t *stream, ssize_t count,
                        const uv_buf_t *buf) {
  render_worker_t *w = stream->data;
  if (count > 0) {
    if (stream == (uv_stream_t *)&w->output && w->result->text) {
      size_t n = (size_t)count;
      if (n > w->text_limit - w->result->length)
        stop_worker(w, "Rendered text exceeds the inline output limit");
      else {
        memcpy(w->result->text + w->result->length, buf->base, n);
        w->result->length += n;
        w->result->text[w->result->length] = '\0';
      }
    } else if (stream == (uv_stream_t *)&w->errors && !w->stopped) {
      // Keep the tail, which normally contains the most useful decoder error.
      size_t old = strlen(w->result->error), n = (size_t)count,
             cap = sizeof(w->result->error) - 1;
      if (n >= cap) {
        memcpy(w->result->error, buf->base + n - cap, cap);
        w->result->error[cap] = '\0';
      } else {
        if (old + n > cap) {
          size_t drop = old + n - cap;
          memmove(w->result->error, w->result->error + drop, old - drop);
          old -= drop;
        }
        memcpy(w->result->error + old, buf->base, n);
        w->result->error[old + n] = '\0';
      }
    }
  }
  char *allocation = buf->base;
  SAFE_FREE(allocation);
  if (count < 0 && !uv_is_closing((uv_handle_t *)stream))
    uv_close((uv_handle_t *)stream, NULL);
}
static void exited(uv_process_t *process, int64_t status, int signal) {
  render_worker_t *w = process->data;
  w->exited = true;
  w->exit_time = time_get_ns();
  if (!w->failed && (status || signal)) {
    w->failed = true;
    if (!w->result->error[0])
      SAFE_SNPRINTF(w->result->error, sizeof(w->result->error),
                    "Renderer failed (exit %lld, signal %d)", (long long)status,
                    signal);
  }
  uv_close((uv_handle_t *)process, NULL);
}
static void tick(uv_timer_t *timer) {
  render_worker_t *w = timer->data;
  if (atomic_load_bool(w->cancelled))
    stop_worker(w, "Rendering cancelled");
  if (!w->failed &&
      time_get_ns() - w->started > (uint64_t)w->timeout * 1000000) {
    w->result->timed_out = true;
    stop_worker(w, "Rendering exceeded timeout_ms");
  }
  if (w->exited) {
    bool drained = uv_is_closing((uv_handle_t *)&w->output) &&
                   uv_is_closing((uv_handle_t *)&w->errors);
    // Allow pending pipe reads to drain after process exit, but bound
    // inherited-descriptor stalls.
    if (drained || time_get_ns() - w->exit_time > 1000000000) {
      if (!drained)
        stop_worker(w, "Renderer output pipes did not close");
      uv_close((uv_handle_t *)&w->timer, NULL);
      if (!uv_is_closing((uv_handle_t *)&w->output))
        uv_close((uv_handle_t *)&w->output, NULL);
      if (!uv_is_closing((uv_handle_t *)&w->errors))
        uv_close((uv_handle_t *)&w->errors, NULL);
    }
  }
}
void http_renderer_process(http_renderer_process_request_t *r,
                           atomic_t *cancelled,
                           http_renderer_process_result_t *result) {
  memset(result, 0, sizeof(*result));
  if (r->output_type != HTTP_RENDER_OUTPUT_TEXT &&
      r->output_type != HTTP_RENDER_OUTPUT_FILE) {
    SAFE_STRNCPY(result->error, "Renderer output must select text or files",
                 sizeof(result->error));
    return;
  }
  render_worker_t w = {.cancelled = cancelled,
                       .result = result,
                       .started = time_get_ns(),
                       .text_limit = HTTP_RENDERER_MAX_TEXT_OUTPUT_DEFAULT,
                       .timeout = r->timeout_ms};
  if (r->max_output_bytes && r->max_output_bytes < w.text_limit)
    w.text_limit = r->max_output_bytes;
  if (r->output_type == HTTP_RENDER_OUTPUT_TEXT)
    result->text = SAFE_CALLOC(w.text_limit + 1, 1, char *);
  if (uv_loop_init(&w.loop)) {
    SAFE_STRNCPY(result->error, "Cannot initialize renderer event loop",
                 sizeof(result->error));
    return;
  }
  uv_pipe_init(&w.loop, &w.output, 0);
  uv_pipe_init(&w.loop, &w.errors, 0);
  uv_timer_init(&w.loop, &w.timer);
  w.output.data = w.errors.data = w.timer.data = w.process.data = &w;
  uv_stdio_container_t streams[3] = {0};
  streams[0].flags = UV_IGNORE;
  streams[1].flags = (uv_stdio_flags)((unsigned int)UV_CREATE_PIPE |
                                      (unsigned int)UV_WRITABLE_PIPE);
  streams[1].data.stream = (uv_stream_t *)&w.output;
  streams[2].flags = (uv_stdio_flags)((unsigned int)UV_CREATE_PIPE |
                                      (unsigned int)UV_WRITABLE_PIPE);
  streams[2].data.stream = (uv_stream_t *)&w.errors;
  // Only runtime essentials are inherited; user config, ASCII_CHAT_* and
  // credentials are excluded.
  const char *keys[] = {
      "PATH",    "SystemRoot", "WINDIR",          "TEMP",
      "TMP",     "TMPDIR",     "LD_LIBRARY_PATH", "DYLD_LIBRARY_PATH",
      "TESTING", NULL};
  char *env[MCP_RENDER_ENV_CAPACITY] = {0};
  size_t ne = 0;
  for (size_t i = 0; keys[i]; ++i) {
    const char *v = platform_getenv(keys[i]);
    if (v) {
      size_t n = strlen(keys[i]) + strlen(v) + 2;
      env[ne] = SAFE_MALLOC(n, char *);
      SAFE_SNPRINTF(env[ne], n, "%s=%s", keys[i], v);
      ++ne;
    }
  }
  // The private staging directory provides an isolated home for media
  // libraries.
  if (r->stage_dir[0]) {
    size_t n = strlen(r->stage_dir) + sizeof("HOME=");
    env[ne] = SAFE_MALLOC(n, char *);
    SAFE_SNPRINTF(env[ne], n, "HOME=%s", r->stage_dir);
    ++ne;
  }
  env[ne++] = platform_strdup("ASCII_CHAT_MCP_WORKER=1");
  char frame_limit[96];
  SAFE_SNPRINTF(
      frame_limit, sizeof(frame_limit), "ASCII_CHAT_RENDER_FRAME_LIMIT=%zu",
      r->max_frames ? r->max_frames : HTTP_RENDERER_MAX_FRAMES_DEFAULT);
  env[ne++] = platform_strdup(frame_limit);
  env[ne++] = platform_strdup("ASCII_CHAT_OTEL_ENABLED_TELEMETRY=none");
  if (r->capture_webcam)
    env[ne++] = platform_strdup("ASCII_CHAT_MCP_WEBCAM=1");
  uv_process_options_t opts = {.exit_cb = exited,
                               .file = r->argv[0],
                               .args = r->argv,
                               .env = env,
                               .stdio_count = 3,
                               .stdio = streams};
  int rc = uv_spawn(&w.loop, &w.process, &opts);
  for (size_t i = 0; i < ne; ++i)
    SAFE_FREE(env[i]);
  if (rc) {
    SAFE_SNPRINTF(result->error, sizeof(result->error),
                  "Cannot start renderer: %s", uv_strerror(rc));
    uv_close((uv_handle_t *)&w.output, NULL);
    uv_close((uv_handle_t *)&w.errors, NULL);
    uv_close((uv_handle_t *)&w.timer, NULL);
  } else {
    uv_read_start((uv_stream_t *)&w.output, allocate, read_output);
    uv_read_start((uv_stream_t *)&w.errors, allocate, read_output);
    uv_timer_start(&w.timer, tick, 20, 20);
  }
  uv_run(&w.loop, UV_RUN_DEFAULT);
  uv_loop_close(&w.loop);
  result->elapsed_ms = (time_get_ns() - w.started) / 1000000;
  if (rc || w.failed)
    return;
  result->error[0] = '\0';
  if (!result->length && !r->stage_file[0]) {
    SAFE_STRNCPY(result->error, "Renderer returned no ASCII art",
                 sizeof(result->error));
    return;
  }
  if (r->stage_file[0]) {
    uv_fs_t fs;
    int e = uv_fs_stat(NULL, &fs, r->stage_file, NULL);
    uint64_t size = e == 0 ? fs.statbuf.st_size : 0;
    uv_fs_req_cleanup(&fs);
    if (!size) {
      SAFE_STRNCPY(result->error, "Renderer did not create an output file",
                   sizeof(result->error));
      return;
    }
    size_t limit = r->max_output_bytes ? r->max_output_bytes
                                       : HTTP_RENDERER_MAX_OUTPUT_DEFAULT;
    if (size > limit) {
      SAFE_STRNCPY(result->error,
                   "Rendered file exceeds the configured output limit",
                   sizeof(result->error));
      return;
    }
    if (r->inline_base64) {
      if (size > HTTP_RENDERER_MAX_INLINE_OUTPUT_DEFAULT / 4 * 3) {
        SAFE_STRNCPY(result->error,
                     "Base64 output exceeds 0.5 MB. Request file output for "
                     "larger renders.",
                     sizeof(result->error));
        return;
      }
      FILE *input = platform_fopen("mcp-base64-output", r->stage_file, "rb");
      if (!input) {
        SAFE_STRNCPY(result->error, "Cannot open the rendered output",
                     sizeof(result->error));
        return;
      }
      size_t length = (size_t)size;
      unsigned char *bytes = SAFE_MALLOC(length, unsigned char *);
      size_t read = fread(bytes, 1, length, input);
      int closed = fclose(input);
      if (read != length || closed) {
        SAFE_FREE(bytes);
        SAFE_STRNCPY(result->error, "Cannot read the rendered output",
                     sizeof(result->error));
        return;
      }
      size_t encoded =
          sodium_base64_ENCODED_LEN(length, sodium_base64_VARIANT_ORIGINAL);
      result->base64 = SAFE_MALLOC(encoded, char *);
      sodium_bin2base64(result->base64, encoded, bytes, length,
                        sodium_base64_VARIANT_ORIGINAL);
      SAFE_FREE(bytes);
      result->length = encoded - 1;
      SAFE_STRNCPY(result->mime_type, r->mime_type, sizeof(result->mime_type));
      return;
    }
    // Hard-link publication is atomic and fails if any file/symlink already
    // owns the destination. Staging beside the destination keeps this on the
    // same filesystem.
    e = uv_fs_link(NULL, &fs, r->stage_file, r->output_path, NULL);
    uv_fs_req_cleanup(&fs);
    if (e) {
      SAFE_SNPRINTF(result->error, sizeof(result->error),
                    "Cannot save without replacing an existing file: %s",
                    uv_strerror(e));
      return;
    }
    SAFE_STRNCPY(result->output_path, r->output_path,
                 sizeof(result->output_path));
  }
  http_render_result_t frames = {0};
  if (result->text && result->length)
    (void)http_render_result_add_text_frame(&frames, result->text,
                                            result->length, 0);
  result->frames = frames.frames;
  result->frame_count = frames.frame_count;
}

void http_renderer_process_result_destroy(
    http_renderer_process_result_t *result) {
  if (!result)
    return;
  for (size_t i = 0; i < result->frame_count; ++i) {
    SAFE_FREE(result->frames[i].text);
    SAFE_FREE(result->frames[i].path);
  }
  SAFE_FREE(result->frames);
  SAFE_FREE(result->text);
  SAFE_FREE(result->base64);
  memset(result, 0, sizeof(*result));
}

/** @} */
