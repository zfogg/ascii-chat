/**
 * @file
 * @ingroup module_audio
 */
#include <ascii-chat/audio/caption_agreement.h>

#include <string.h>

/* Word alignments from overlapping decodes can move by a few audio frames. */
#define CAPTION_ALIGNMENT_TOLERANCE_MS 250

static uint64_t midpoint_ms(const caption_unit_t *unit) {
  return unit->start_ms + (unit->end_ms - unit->start_ms) / 2;
}

static bool same_unit(const caption_unit_t *previous, const caption_unit_t *current) {
  const uint64_t a = midpoint_ms(previous);
  const uint64_t b = midpoint_ms(current);
  const uint64_t distance = a > b ? a - b : b - a;
  const char *previous_key = previous->key[0] ? previous->key : previous->text;
  const char *current_key = current->key[0] ? current->key : current->text;
  return distance <= CAPTION_ALIGNMENT_TOLERANCE_MS && strcmp(previous_key, current_key) == 0;
}

caption_range_t caption_agreement_update(caption_agreement_t *state, const caption_unit_t *units, size_t count, uint64_t audio_end_ms, bool final) {
  caption_range_t committed = {0};
  if (count > CAPTION_MAX_UNITS || (state->received && (audio_end_ms < state->audio_end_ms || (!final && audio_end_ms == state->audio_end_ms))))
    return committed;

  if (state->committed_end_ms > 0) {
    while (committed.first < count && midpoint_ms(&units[committed.first]) < state->committed_end_ms)
      ++committed.first;
  }

  const size_t remaining = count - committed.first;
  if (final) {
    committed.count = remaining;
  } else {
    while (committed.count < remaining && committed.count < state->pending_count && same_unit(&state->pending[committed.count], &units[committed.first + committed.count]))
      ++committed.count;
  }

  const size_t next = committed.first + committed.count;
  if (committed.count > 0)
    state->committed_end_ms = units[next - 1].end_ms;
  state->pending_count = count - next;
  if (state->pending_count > 0)
    memcpy(state->pending, &units[next], state->pending_count * sizeof(*units));
  state->audio_end_ms = audio_end_ms;
  state->received = true;
  return committed;
}
