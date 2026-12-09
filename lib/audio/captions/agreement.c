/**
 * @file
 * @ingroup module_audio
 */
#include <ascii-chat/audio/captions/agreement.h>

#include <string.h>

/* Word alignments from overlapping decodes can move by a few audio frames. */
#define CAPTION_ALIGNMENT_TOLERANCE_MS 250
#define CAPTION_PAIR_ALIGNMENT_TOLERANCE_MS 450
#define CAPTION_TRIPLE_ALIGNMENT_TOLERANCE_MS 900

static uint64_t midpoint_ms(const caption_unit_t *unit) {
  return unit->start_ms + (unit->end_ms - unit->start_ms) / 2;
}

static uint64_t distance_ms(uint64_t a, uint64_t b) {
  return a > b ? a - b : b - a;
}

static bool same_key(const caption_unit_t *previous,
                     const caption_unit_t *current) {
  const char *previous_key = previous->key[0] ? previous->key : previous->text;
  const char *current_key = current->key[0] ? current->key : current->text;
  return strcmp(previous_key, current_key) == 0;
}

static bool same_unit(const caption_unit_t *previous,
                      const caption_unit_t *current) {
  return (distance_ms(midpoint_ms(previous), midpoint_ms(current)) <=
              CAPTION_ALIGNMENT_TOLERANCE_MS ||
          distance_ms(previous->start_ms, current->start_ms) <=
              CAPTION_ALIGNMENT_TOLERANCE_MS) &&
         same_key(previous, current);
}

static bool retimed_suffix(const caption_agreement_t *state,
                           const caption_unit_t *units, size_t count,
                           uint64_t tolerance) {
  if (state->committed_count < count)
    return false;
  const caption_unit_t *tail =
      state->committed_tail + state->committed_count - count;
  // A phrase wholly beyond the old boundary can be a genuine repetition.
  if (units[0].start_ms >= tail[count - 1].end_ms)
    return false;
  for (size_t i = 0; i < count; ++i) {
    if (!same_key(&tail[i], &units[i]) ||
        distance_ms(tail[i].start_ms, units[i].start_ms) > tolerance)
      return false;
    if (i > 0) {
      const uint64_t old_gap =
          distance_ms(tail[i].start_ms, tail[i - 1].start_ms);
      const uint64_t new_gap =
          distance_ms(units[i].start_ms, units[i - 1].start_ms);
      if (same_key(&tail[i - 1], &tail[i]) ||
          distance_ms(old_gap, new_gap) > CAPTION_ALIGNMENT_TOLERANCE_MS)
        return false;
    }
  }
  return true;
}

static size_t first_uncommitted(const caption_agreement_t *state,
                                const caption_unit_t *units, size_t count) {
  const caption_unit_t *last =
      &state->committed_tail[state->committed_count - 1];
  size_t by_position = 0;
  size_t anchor = count;
  unsigned best_words = 0;
  uint64_t closest = UINT64_MAX;
  for (size_t i = 0; i < count; ++i) {
    const bool overlaps = units[i].start_ms < last->end_ms;
    if (!overlaps && (units[i].start_ms >= state->audio_end_ms ||
                      units[i].start_ms - last->end_ms >
                          CAPTION_TRIPLE_ALIGNMENT_TOLERANCE_MS))
      break;
    const uint64_t difference = distance_ms(units[i].start_ms, last->start_ms);
    const bool repeats_pending =
        state->pending_count && same_unit(&state->pending[0], &units[i]) &&
        distance_ms(units[i].start_ms, state->pending[0].start_ms) < difference;
    if (!repeats_pending && midpoint_ms(&units[i]) < last->end_ms)
      by_position = i + 1;
    // When the confirmed suffix is only one word, its following pending
    // word can corroborate a larger shift in the confirmed word's timestamp.
    const bool followed_by_pending =
        state->pending_count && i + 1 < count &&
        difference <= CAPTION_PAIR_ALIGNMENT_TOLERANCE_MS &&
        same_unit(&state->pending[0], &units[i + 1]);
    unsigned words = 0;
    if (i >= 2 && retimed_suffix(state, &units[i - 2], 3,
                                 CAPTION_TRIPLE_ALIGNMENT_TOLERANCE_MS))
      words = 3;
    else if (i > 0 && retimed_suffix(state, &units[i - 1], 2,
                                     CAPTION_PAIR_ALIGNMENT_TOLERANCE_MS))
      words = 2;
    else if (!repeats_pending && units[i].end_ms > last->start_ms &&
             same_key(last, &units[i]) &&
             (overlaps || same_unit(last, &units[i]) || followed_by_pending))
      words = 1;
    if (words > best_words ||
        (words && words == best_words && difference < closest)) {
      best_words = words;
      closest = difference;
      anchor = i;
    }
  }
  return anchor == count ? by_position : anchor + 1;
}

caption_range_t caption_agreement_update(caption_agreement_t *state,
                                         const caption_unit_t *units,
                                         size_t count, uint64_t audio_end_ms,
                                         bool final) {
  caption_range_t committed = {0};
  if (count > CAPTION_MAX_UNITS ||
      (state->received && (audio_end_ms < state->audio_end_ms ||
                           (!final && audio_end_ms == state->audio_end_ms))))
    return committed;

  if (state->committed_count > 0)
    committed.first = first_uncommitted(state, units, count);

  const size_t remaining = count - committed.first;
  if (final) {
    committed.count = remaining;
  } else {
    while (committed.count < remaining &&
           committed.count < state->pending_count &&
           same_unit(&state->pending[committed.count],
                     &units[committed.first + committed.count]))
      ++committed.count;
  }

  const size_t next = committed.first + committed.count;
  if (committed.count > 0) {
    const size_t added = committed.count < CAPTION_COMMITTED_TAIL
                             ? committed.count
                             : CAPTION_COMMITTED_TAIL;
    const size_t space = CAPTION_COMMITTED_TAIL - added;
    const size_t retained =
        state->committed_count < space ? state->committed_count : space;
    memmove(state->committed_tail,
            state->committed_tail + state->committed_count - retained,
            retained * sizeof(caption_unit_t));
    memcpy(state->committed_tail + retained, units + next - added,
           added * sizeof(caption_unit_t));
    state->committed_count = retained + added;
  }
  state->pending_count = count - next;
  if (state->pending_count > 0)
    memcpy(state->pending, &units[next], state->pending_count * sizeof(*units));
  state->audio_end_ms = audio_end_ms;
  state->received = true;
  return committed;
}
