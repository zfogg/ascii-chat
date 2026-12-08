/**
 * @file
 * @brief Download and atomically cache the pinned default Whisper weights.
 */
#include "caption_model.h"

#include <ascii-chat/common.h>
#include <libavformat/avio.h>
#include <libavutil/dict.h>
#include <libavutil/error.h>
#include <libavutil/mem.h>
#include <libavutil/random_seed.h>
#include <libavutil/sha.h>
#include <libplatform/filesystem.h>
#include <uv.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CAPTION_MODEL_BASE_URL                                                 \
  "https://huggingface.co/ggerganov/whisper.cpp/resolve/"                      \
  "5359861c739e955e79d9a303bcbc70fb988958b1/"

typedef struct {
  const char *name;
  const char *url;
  size_t bytes;
  uint8_t sha256[32];
} caption_model_t;

#define TINY_MODEL_NAME "ggml-tiny-q5_1.bin"
#define BASE_MODEL_NAME "ggml-base-q5_1.bin"

static const caption_model_t live_model = {
    .name = TINY_MODEL_NAME,
    .url = CAPTION_MODEL_BASE_URL TINY_MODEL_NAME,
    .bytes = 32152673,
    .sha256 =
        {
            0x81, 0x87, 0x10, 0x56, 0x8d, 0xa3, 0xca, 0x15, 0x68, 0x9e, 0x31,
            0xa7, 0x43, 0x19, 0x7b, 0x52, 0x00, 0x07, 0x87, 0x2f, 0xf9, 0x57,
            0x62, 0x37, 0xbd, 0xa9, 0x7b, 0xd1, 0xb4, 0x69, 0xc3, 0xd7,
        },
};

static const caption_model_t export_model = {
    .name = BASE_MODEL_NAME,
    .url = CAPTION_MODEL_BASE_URL BASE_MODEL_NAME,
    .bytes = 59707625,
    .sha256 =
        {
            0x42, 0x2f, 0x1a, 0xe4, 0x52, 0xad, 0xe6, 0xf3, 0x0a, 0x00, 0x4d,
            0x7e, 0x5c, 0x6a, 0x43, 0x19, 0x5e, 0x44, 0x33, 0xbc, 0x37, 0x0b,
            0xf2, 0x3f, 0xac, 0x9c, 0xc5, 0x91, 0xf0, 0x1a, 0x88, 0x98,
        },
};

static bool matches_hash(const caption_model_t *model, struct AVSHA *sha,
                         size_t total) {
  uint8_t actual[sizeof(model->sha256)];
  av_sha_final(sha, actual);
  return total == model->bytes &&
         memcmp(actual, model->sha256, sizeof(actual)) == 0;
}

static bool cached_model_valid(const caption_model_t *model, const char *path,
                               struct AVSHA *sha, int (*cancel)(void *),
                               void *context) {
  if (!platform_is_regular_file(path))
    return false;
  FILE *file = platform_fopen("caption model", path, "rb");
  if (!file)
    return false;
  uint8_t data[64 * 1024];
  size_t total = 0;
  av_sha_init(sha, 256);
  while (!cancel(context) && total <= model->bytes) {
    size_t count = fread(data, 1, sizeof(data), file);
    if (!count)
      break;
    av_sha_update(sha, data, count);
    total += count;
  }
  bool match = !cancel(context) && feof(file) && !ferror(file) &&
               matches_hash(model, sha, total);
  fclose(file);
  return match;
}

static bool fetch_caption_model(const caption_model_t *model, const char *path,
                                struct AVSHA *sha, int (*cancel)(void *),
                                void *context) {
  char temporary[PLATFORM_MAX_PATH_LENGTH];
  int written = safe_snprintf(temporary, sizeof(temporary), "%s.%08x.part",
                              path, (unsigned)av_get_random_seed());
  if (written < 0 || (size_t)written >= sizeof(temporary))
    return false;
  FILE *file = platform_fopen("caption download", temporary, "wbx");
  if (!file)
    return false;

  AVIOContext *source = NULL;
  AVIOInterruptCB interrupt = {.callback = cancel, .opaque = context};
  AVDictionary *options = NULL;
  av_dict_set(&options, "rw_timeout", "15000000", 0);
  av_dict_set(&options, "tls_verify", "1", 0);
  int status =
      avio_open2(&source, model->url, AVIO_FLAG_READ, &interrupt, &options);
  av_dict_free(&options);
  size_t total = 0;
  uint8_t data[64 * 1024];
  av_sha_init(sha, 256);
  if (status >= 0) {
    while (!cancel(context)) {
      status = avio_read(source, data, sizeof(data));
      if (status <= 0)
        break;
      const size_t count = (size_t)status;
      if (count > model->bytes - total || fwrite(data, 1, count, file) != count)
        break;
      av_sha_update(sha, data, count);
      total += count;
    }
  }
  avio_closep(&source);
  const int closed = fclose(file);
  bool match = !cancel(context) && status == AVERROR_EOF && closed == 0 &&
               matches_hash(model, sha, total);
  if (match) {
    uv_fs_t request;
    match = uv_fs_rename(NULL, &request, temporary, path, NULL) == 0;
    uv_fs_req_cleanup(&request);
  }
  if (!match)
    platform_unlink(temporary);
  return match;
}

int caption_model_resolve(const char *custom, bool live, char *path,
                          size_t capacity, int (*cancel)(void *),
                          void *context) {
  if (custom && custom[0]) {
    if (strlen(custom) >= capacity)
      return -1;
    SAFE_STRNCPY(path, custom, capacity);
    return 0;
  }

  char directory[PLATFORM_MAX_PATH_LENGTH];
  const char *override = SAFE_GETENV("ASCII_CHAT_CAPTION_CACHE_DIR");
  int written;
  if (override && override[0]) {
    written = safe_snprintf(directory, sizeof(directory), "%s", override);
  } else {
    char *root = platform_get_data_dir();
    if (!root)
      return -1;
#ifdef _WIN32
    written = safe_snprintf(directory, sizeof(directory),
                            "%s/ascii-chat/models", root);
#else
    written = safe_snprintf(directory, sizeof(directory), "%s/models", root);
#endif
    free(root);
  }
  if (written < 0 || (size_t)written >= sizeof(directory) ||
      platform_mkdir_recursive(directory, 0700) != 0)
    return -1;
  const caption_model_t *model = live ? &live_model : &export_model;
  written = safe_snprintf(path, capacity, "%s/%s", directory, model->name);
  if (written < 0 || (size_t)written >= capacity)
    return -1;

  struct AVSHA *sha = av_sha_alloc();
  if (!sha)
    return -1;
  bool ready = cached_model_valid(model, path, sha, cancel, context) ||
               (!cancel(context) &&
                fetch_caption_model(model, path, sha, cancel, context));
  av_free(sha);
  return ready ? 0 : -1;
}
