/**
 * @file
 * @ingroup module_audio
 * @brief Agreement between consecutive live speech recognition hypotheses.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CAPTION_MAX_UNITS 96
#define CAPTION_UNIT_BYTES 96

/** One complete word or script-appropriate text unit from the recognizer. */
typedef struct {
  uint64_t start_ms;
  uint64_t end_ms;
  /** Original display bytes, including any leading space. */
  char text[CAPTION_UNIT_BYTES];
  /** Normalized recognition text for agreement, or empty to compare text. */
  char key[CAPTION_UNIT_BYTES];
} caption_unit_t;

/** State for a single audio source. Zero-initialize before the first window. */
typedef struct {
  caption_unit_t pending[CAPTION_MAX_UNITS];
  size_t pending_count;
  uint64_t audio_end_ms;
  caption_unit_t last_committed;
  caption_unit_t preceding_committed;
  bool committed;
  bool has_preceding_committed;
  bool received;
} caption_agreement_t;

typedef struct {
  size_t first;
  size_t count;
} caption_range_t;

/**
 * @brief Submit a decoder window and return the newly committed input range.
 *
 * Pass at most CAPTION_MAX_UNITS complete, NUL-terminated units in
 * chronological order. Times are absolute within one source generation. A
 * nonfinal update requires newer audio than the previous accepted window. A
 * final decode may reuse the latest audio endpoint to publish the remaining
 * suffix. Reset the state after seeks, discontinuities, or replacing a source.
 * The returned indices refer to the caller's units and are consumed before the
 * next update.
 */
caption_range_t caption_agreement_update(caption_agreement_t *state,
                                         const caption_unit_t *units,
                                         size_t count, uint64_t audio_end_ms,
                                         bool final);

#ifdef __cplusplus
}
#endif
