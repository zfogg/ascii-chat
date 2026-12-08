/**
 * @weakgroup media
 * @{
 */

/**
 * @file
 * @ingroup media
 */

#pragma once
#include <ascii-chat/api.h>
#include <ascii-chat/asciichat_errno.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MEDIA_PLAYLIST_MAX_ITEMS 64
#define MEDIA_PLAYLIST_PATH_MAX 256

typedef struct {
  char path[MEDIA_PLAYLIST_PATH_MAX];
  bool url;
} media_playlist_item_t;

/** Owned playlist. Initialize to zero and release with
 * media_playlist_destroy(). Use media_playlist_copy() for an independent copy.
 */
typedef struct {
  media_playlist_item_t *items;
  size_t count, index, capacity;
} media_playlist_t;

/** Replace an initialized playlist with an independent copy of source. */
ASCIICHAT_API asciichat_error_t
media_playlist_copy(media_playlist_t *list, const media_playlist_t *source);

/** Free any entries and return the playlist to its empty state. */
ASCIICHAT_API void media_playlist_destroy(media_playlist_t *list);

/** Append one already separated argument; preserves insertion order. */
ASCIICHAT_API asciichat_error_t media_playlist_append(media_playlist_t *list,
                                                      const char *path,
                                                      bool url);
/** Parse shell-quoted paths, file URIs or URLs. A lone unquoted path may
 * contain spaces. Replaces an initialized playlist on success. */
ASCIICHAT_API asciichat_error_t media_playlist_parse(const char *text,
                                                     media_playlist_t *list);
/** Render one quoted artifact per line, with no trailing whitespace. */
ASCIICHAT_API asciichat_error_t media_playlist_format(
    const media_playlist_t *list, char *text, size_t capacity);
/** Find an adjacent item without wrapping at playlist boundaries. */
ASCIICHAT_API bool media_playlist_adjacent(const media_playlist_t *list,
                                           int direction, size_t *index);

#ifdef __cplusplus
}
#endif

/** @} */
