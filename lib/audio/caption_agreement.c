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

static uint64_t distance_ms(uint64_t a, uint64_t b) {
  return a > b ? a - b : b - a;
}

static bool same_key(const caption_unit_t *previous, const caption_unit_t *current) {
  const char *previous_key = previous->key[0] ? previous->key : previous->text;
  const char *current_key = current->key[0] ? current->key : current->text;
  return strcmp(previous_key, current_key) == 0;
}

static bool same_unit(const caption_unit_t *previous, const caption_unit_t *current) {
  return (distance_ms(midpoint_ms(previous), midpoint_ms(current)) <= CAPTION_ALIGNMENT_TOLERANCE_MS || distance_ms(previous->start_ms, current->start_ms) <= CAPTION_ALIGNMENT_TOLERANCE_MS) &&
         same_key(previous, current);
}

static size_t first_uncommitted(const caption_unit_t *last, const caption_unit_t *units, size_t count, uint64_t previous_audio_end) {
  size_t by_position = 0;
  size_t anchor = count;
  uint64_t closest = UINT64_MAX;
  for (size_t i = 0; i < count; ++i) {
    const bool overlaps = units[i].start_ms < last->end_ms;
    if (!overlaps && (units[i].start_ms >= previous_audio_end || units[i].start_ms - last->end_ms > CAPTION_ALIGNMENT_TOLERANCE_MS))
      break;
    if (midpoint_ms(&units[i]) < last->end_ms)
      by_position = i + 1;
    const uint64_t difference = distance_ms(units[i].start_ms, last->start_ms);
    if (difference < closest && units[i].end_ms > last->start_ms && same_key(last, &units[i]) && (overlaps || same_unit(last, &units[i]))) {
      closest = difference;
      anchor = i;
    }
  }
  return anchor == count ? by_position : anchor + 1;
}

caption_range_t caption_agreement_update(caption_agreement_t *state, const caption_unit_t *units, size_t count, uint64_t audio_end_ms, bool final) {
  caption_range_t committed = {0};
  if (count > CAPTION_MAX_UNITS || (state->received && (audio_end_ms < state->audio_end_ms || (!final && audio_end_ms == state->audio_end_ms))))
    return committed;

  if (state->committed)
    committed.first = first_uncommitted(&state->last_committed, units, count, state->audio_end_ms);

  const size_t remaining = count - committed.first;
  if (final) {
    committed.count = remaining;
  } else {
    while (committed.count < remaining && committed.count < state->pending_count && same_unit(&state->pending[committed.count], &units[committed.first + committed.count]))
      ++committed.count;
  }

  const size_t next = committed.first + committed.count;
  if (committed.count > 0) {
    state->last_committed = units[next - 1];
    state->committed = true;
  }
  state->pending_count = count - next;
  if (state->pending_count > 0)
    memcpy(state->pending, &units[next], state->pending_count * sizeof(*units));
  state->audio_end_ms = audio_end_ms;
  state->received = true;
  return committed;
}
