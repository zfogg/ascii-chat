/** @file Layout recognized words in reading order as video frames advance. */
#include <ascii-chat/audio/captions/rollup.h>

#include <ascii-chat/util/utf8.h>
#include <string.h>

static void read_next_word(caption_rollup_t *state) {
  size_t bytes = fread(&state->next, 1, sizeof(state->next), state->words);
  state->has_next = bytes == sizeof(state->next);
  if (state->has_next) {
    state->next.text[sizeof(state->next.text) - 1] = '\0';
  } else if (bytes || ferror(state->words)) {
    state->read_failed = true;
  }
}

void caption_rollup_init(caption_rollup_t *state, FILE *words, int columns) {
  *state = (caption_rollup_t){.columns = columns, .words = words};
  read_next_word(state);
}

static void rollup_next_line(caption_rollup_t *state) {
  if (state->row == CAPTION_ROLLUP_ROWS - 1)
    memcpy(state->rows[0], state->rows[1], sizeof(state->rows[0]));
  state->row = CAPTION_ROLLUP_ROWS - 1;
  state->rows[state->row][0] = '\0';
}

static void append_word(caption_rollup_t *state, const char *word) {
  if (!*word)
    return;
  char *row = state->rows[state->row];
  const int width = utf8_display_width(row);
  if (*row && (state->sentence_ended ||
               width + utf8_display_width(word) > state->columns))
    rollup_next_line(state);
  state->sentence_ended = utf8_ends_sentence(word);

  while (*word) {
    row = state->rows[state->row];
    if (!*row)
      while (*word == ' ')
        ++word;
    const size_t used = strlen(row);
    const size_t room = sizeof(state->rows[0]) - used - 1;
    const size_t length = strlen(word);
    const size_t bytes =
        utf8_prefix_bytes_for_width(word, length < room ? length : room,
                                    state->columns - utf8_display_width(row));
    if (!bytes && !used)
      return;
    memcpy(row + used, word, bytes);
    row[used + bytes] = '\0';
    word += bytes;
    if (*word)
      rollup_next_line(state);
  }
}

static bool expire_lines(caption_rollup_t *state, uint64_t now) {
  if (!state->rows[0][0] || now <= state->last_end_ms ||
      now - state->last_end_ms < CAPTION_ROLLUP_HOLD_MS)
    return false;
  state->rows[0][0] = state->rows[1][0] = '\0';
  state->row = 0;
  state->sentence_ended = false;
  return true;
}

bool caption_rollup_advance(caption_rollup_t *state, uint64_t frame_ms) {
  bool changed = false;
  while (state->has_next && state->next.start_ms <= frame_ms) {
    expire_lines(state, state->next.start_ms);
    append_word(state, state->next.text);
    if (state->next.end_ms > state->last_end_ms)
      state->last_end_ms = state->next.end_ms;
    read_next_word(state);
    changed = true;
  }
  return expire_lines(state, frame_ms) || changed;
}
