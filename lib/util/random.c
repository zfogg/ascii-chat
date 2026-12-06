/**
 * @file
 * @ingroup util
 */

/**
 * @weakgroup util
 * @{
 */

#include <ascii-chat/util/random.h>
#include <libplatform/time.h>
#include <stdatomic.h>
#include <string.h>

static _Atomic uint64_t process_seed;
static atomic_bool explicit_seed;
static atomic_bool seed_locked;

// SplitMix64 finalizer. Unsigned wraparound is part of the algorithm.
#if defined(__clang__)
__attribute__((no_sanitize("unsigned-integer-overflow")))
#endif
static uint64_t mix(uint64_t value) {
  value = (value ^ (value >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
  value = (value ^ (value >> 27)) * UINT64_C(0x94d049bb133111eb);
  return value ^ (value >> 31);
}

// FNV-1a over the original bytes. The seed is independent of locale and endian.
#if defined(__clang__)
__attribute__((no_sanitize("unsigned-integer-overflow")))
#endif
static uint64_t hash_text(const unsigned char *text, size_t length) {
  uint64_t value = UINT64_C(14695981039346656037);
  for (size_t i = 0; i < length; ++i)
    value = (value ^ text[i]) * UINT64_C(1099511628211);
  return value;
}

static uint64_t clock_seed(void) {
  uint64_t value = mix(time_get_realtime_ns());
  return value ? value : UINT64_C(1);
}

static void select_seed(const char *text, size_t length) {
  uint64_t value =
      text ? mix(hash_text((const unsigned char *)text, length)) : clock_seed();
  atomic_store_explicit(&process_seed, value ? value : UINT64_C(1),
                        memory_order_relaxed);
  atomic_store_explicit(&explicit_seed, text != 0, memory_order_relaxed);
}

void ascii_random_seed(const char *text) {
  if (!atomic_load_explicit(&seed_locked, memory_order_relaxed))
    select_seed(text, text ? strlen(text) : 0);
}

asciichat_error_t ascii_random_seed_once(const char *text, size_t length) {
  if (atomic_exchange_explicit(&seed_locked, true, memory_order_relaxed))
    return ERROR_INVALID_STATE;
  select_seed(text, length);
  return ASCIICHAT_OK;
}

bool ascii_random_seed_is_explicit(void) {
  return atomic_load_explicit(&explicit_seed, memory_order_relaxed);
}

uint64_t ascii_random_stream(uint64_t domain) {
  uint64_t value = atomic_load_explicit(&process_seed, memory_order_relaxed);
  if (!value) {
    // Standalone library callers can use the generator without CLI startup.
    uint64_t initial = clock_seed();
    if (atomic_compare_exchange_strong_explicit(&process_seed, &value, initial,
                                                memory_order_relaxed,
                                                memory_order_relaxed))
      value = initial;
  }
  return mix(value ^ mix(domain));
}

uint32_t ascii_random_at(uint64_t stream, uint64_t index) {
  return (uint32_t)(mix(stream ^ mix(index)) >> 32);
}

uint64_t ascii_random_animation_time(uint64_t *frame, unsigned fps,
                                     uint64_t now_ns) {
  if (!ascii_random_seed_is_explicit())
    return now_ns;
  uint64_t index = (*frame)++;
  uint64_t rate = fps ? fps : 30;
  return index / rate * UINT64_C(1000000000) +
         index % rate * UINT64_C(1000000000) / rate;
}

/** @} */
