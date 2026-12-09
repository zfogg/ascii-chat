/** @file Word-timed, two-row layout for native video captions. */
#pragma once

#include <ascii-chat/audio/captions/agreement.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CAPTION_ROLLUP_COLS 62
#define CAPTION_ROLLUP_ROWS 2
#define CAPTION_ROLLUP_HOLD_MS 2000

/** Private record shared by the recorder and its video rendering pass. */
typedef struct {
  uint64_t start_ms;
  uint64_t end_ms;
  char text[CAPTION_UNIT_BYTES];
} caption_rollup_word_t;

typedef struct {
  char rows[CAPTION_ROLLUP_ROWS][CAPTION_ROLLUP_COLS * 4 + 1];
  int columns;
  int row;
  bool sentence_ended;
  bool has_next;
  bool read_failed;
  uint64_t last_end_ms;
  FILE *words;
  caption_rollup_word_t next;
} caption_rollup_t;

/** Initialize from a stream of caption_rollup_word_t records. */
ASCIICHAT_API void caption_rollup_init(caption_rollup_t *state, FILE *words,
                                       int columns);

/** Reveal words up to the video frame's PTS. Returns true if rows changed. */
ASCIICHAT_API bool caption_rollup_advance(caption_rollup_t *state,
                                          uint64_t frame_ms);

#ifdef __cplusplus
}
#endif
