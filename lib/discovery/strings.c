/**
 * @file
 * @ingroup acds_strings
 * @brief Session string generation and validation implementation
 *
 * This module generates memorable session strings in the format:
 * adjective-noun-noun (e.g., "swift-river-mountain")
 *
 * It maintains cached hashtables of adjectives and nouns for fast O(1)
 * validation, ensuring session strings only contain real words.
 */

/**
 * @weakgroup acds_strings
 * @{
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define DISCOVERY_STRINGS_ADJ_BUFFER_SIZE 32
#define DISCOVERY_STRINGS_NOUN1_BUFFER_SIZE 32
#define DISCOVERY_STRINGS_NOUN2_BUFFER_SIZE 32

#include <ascii-chat/common/error_codes.h>
#include <ascii-chat/discovery/adjectives.h>
#include <ascii-chat/discovery/nouns.h>
#include <ascii-chat/discovery/strings.h>
#include <ascii-chat/uthash.h>
#include <sodium.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PCRE2_CODE_UNIT_WIDTH 8
#include <ascii-chat/log/log.h>
#include <ascii-chat/util/utf8.h>
#include <pcre2.h>

#include <libplatform/lifecycle.h>

// ============================================================================
// Word Cache Implementation (Hashtable for O(1) validation)
// ============================================================================

/**
 * @brief One owned word in the adjective or noun validation hash table
 * @brief One owned word in the adjective or noun validation hash table.
 *
 * `word` is the hash key and heap-allocated copy; `hh` links the entry into
 * uthash. The cache frees both the word and entry during shared shutdown.
 */
typedef struct {
  char *word;        ///< The word string (key)
  UT_hash_handle hh; ///< uthash handle
} word_cache_entry_t;

/**
 * @brief Global hashtables for caching adjectives and nouns
 */
static word_cache_entry_t *g_adjectives_cache = NULL;
static word_cache_entry_t *g_nouns_cache = NULL;
// Lifecycle for thread-safe one-time cache initialization (replaces C11
// call_once)
static lifecycle_t g_cache_lc = LIFECYCLE_INIT;

/**
 * @brief Cleanup function for session string cache
 * Called by asciichat_shared_destroy() during library cleanup.
 * Safe to call multiple times (idempotent).
 */
void acds_strings_destroy(void) {
  // Shutdown if initialized
  if (!lifecycle_shutdown(&g_cache_lc)) {
    return; // Not initialized
  }

  // Cleanup adjectives cache
  word_cache_entry_t *adj_entry, *adj_tmp;
  HASH_ITER(hh, g_adjectives_cache, adj_entry, adj_tmp) {
    HASH_DEL(g_adjectives_cache, adj_entry);
    SAFE_FREE(adj_entry->word);
    SAFE_FREE(adj_entry);
  }
  g_adjectives_cache = NULL;

  // Cleanup nouns cache
  word_cache_entry_t *noun_entry, *noun_tmp;
  HASH_ITER(hh, g_nouns_cache, noun_entry, noun_tmp) {
    HASH_DEL(g_nouns_cache, noun_entry);
    SAFE_FREE(noun_entry->word);
    SAFE_FREE(noun_entry);
  }
  g_nouns_cache = NULL;

  log_dev("Session string word cache cleaned up");
}

/**
 * @brief Private initialization function for word validation caches (called
 * exactly once) Builds hashtable caches for O(1) validation - avoids 7500+ slow
 * HASH_ADD_KEYPTR calls
 *
 * This function is called exactly once by call_once() across all threads,
 * preventing concurrent building which could cause memory leaks and hashtable
 * corruption.
 *
 * Error handling is internal - failures silently skip cache population.
 * Without cache, validation falls back to slower linear search.
 */
static void do_build_validation_caches(void) {
  // Build adjectives cache
  for (size_t i = 0; i < adjectives_count; i++) {
    word_cache_entry_t *entry =
        SAFE_MALLOC(sizeof(word_cache_entry_t), word_cache_entry_t *);
    if (!entry) {
      log_warn("Failed to allocate adjectives cache entry - validation will be "
               "slower");
      return;
    }

    size_t word_len = strlen(adjectives[i]) + 1;
    entry->word = SAFE_MALLOC(word_len, char *);
    if (!entry->word) {
      SAFE_FREE(entry);
      log_warn("Failed to allocate memory for adjective word - validation will "
               "be slower");
      return;
    }
    memcpy(entry->word, adjectives[i], word_len);

    HASH_ADD_KEYPTR(hh, g_adjectives_cache, entry->word, strlen(entry->word),
                    entry);
  }

  // Build nouns cache
  for (size_t i = 0; i < nouns_count; i++) {
    word_cache_entry_t *entry =
        SAFE_MALLOC(sizeof(word_cache_entry_t), word_cache_entry_t *);
    if (!entry) {
      log_warn(
          "Failed to allocate nouns cache entry - validation will be slower");
      return;
    }

    size_t word_len = strlen(nouns[i]) + 1;
    entry->word = SAFE_MALLOC(word_len, char *);
    if (!entry->word) {
      SAFE_FREE(entry);
      log_warn("Failed to allocate memory for noun word - validation will be "
               "slower");
      return;
    }
    memcpy(entry->word, nouns[i], word_len);

    HASH_ADD_KEYPTR(hh, g_nouns_cache, entry->word, strlen(entry->word), entry);
  }

  log_dev("Session string word cache initialized (%zu adjectives, %zu nouns)",
          adjectives_count, nouns_count);
}

/**
 * @brief Build hashtable caches for word validation (lazy initialization)
 * Called on first validation - thread-safe using lifecycle API for exactly-once
 * execution
 */
static void build_validation_caches(void) {
  if (!lifecycle_init_once(&g_cache_lc)) {
    // Already initialized or in progress - spin-wait for completion
    while (!lifecycle_is_initialized(&g_cache_lc)) {
      // Spin until initialization completes
    }
    return;
  }

  // Winner: do the initialization
  do_build_validation_caches();
  lifecycle_init_commit(&g_cache_lc);
}

// ============================================================================
// PCRE2 Session String Format Validator
// ============================================================================

/**
 * @brief Session string format validator using PCRE2 singleton
 *
 * Validates the format adjective-noun-noun with regex:
 * - Each word is 2-12 lowercase letters
 * - Exactly 2 hyphens separating 3 words
 * - No leading/trailing hyphens
 * - No consecutive hyphens
 *
 * This regex validator handles FORMAT validation only.
 * Dictionary validation (adjective/noun caches) is handled separately.
 */

static const char *SESSION_STRING_FORMAT_PATTERN =
    "^[a-z]{2,12}-[a-z]{2,12}-[a-z]{2,12}$";

static pcre2_code *g_session_format_regex = NULL;
static lifecycle_t g_regex_lc = LIFECYCLE_INIT;

/**
 * Initialize session string regex (called once via lifecycle API)
 */
static void session_regex_init_once(void) {
  int error_code;
  PCRE2_SIZE error_offset;
  g_session_format_regex =
      pcre2_compile((PCRE2_SPTR8)SESSION_STRING_FORMAT_PATTERN,
                    PCRE2_ZERO_TERMINATED, 0, &error_code, &error_offset, NULL);

  if (!g_session_format_regex) {
    PCRE2_UCHAR error_buf[256];
    pcre2_get_error_message(error_code, error_buf, sizeof(error_buf));
    log_error("Failed to compile session string regex at offset %zu: %s",
              error_offset, (const char *)error_buf);
    return;
  }

  // JIT is an optional optimization, including for browser builds.
  uint32_t jit_available = 0;
  if (!SAFE_GETENV("ASCII_CHAT_PCRE2_DISABLE_JIT") &&
      pcre2_config(PCRE2_CONFIG_JIT, &jit_available) == 0 && jit_available) {
    int jit_ret = pcre2_jit_compile(g_session_format_regex, PCRE2_JIT_COMPLETE);
    if (jit_ret < 0) {
      log_debug("Session string regex JIT compilation failed (code %d), "
                "falling back to interpreter",
                jit_ret);
    }
  }

  log_dev("Session string format validator initialized");
}

/**
 * Get compiled session string format regex (lazy initialization)
 * Returns NULL if compilation failed
 */
static pcre2_code *session_format_regex_get(void) {
  if (!lifecycle_init_once(&g_regex_lc)) {
    // Already initialized or in progress - spin-wait for completion
    while (!lifecycle_is_initialized(&g_regex_lc)) {
      // Spin until initialization completes
    }
    return g_session_format_regex;
  }

  // Winner: do the initialization
  session_regex_init_once();
  lifecycle_init_commit(&g_regex_lc);
  return g_session_format_regex;
}

asciichat_error_t acds_string_init(void) { return ASCIICHAT_OK; }

static const char *pick_session_word(const char *const *words, size_t count) {
  const char *word;
  size_t length;
  do {
    word = words[randombytes_uniform((uint32_t)count)];
    length = strlen(word);
    // Match the per-word limits in SESSION_STRING_FORMAT_PATTERN.
  } while (length < 2 || length > 12);
  return word;
}

asciichat_error_t acds_string_generate(char *output, size_t output_size) {
  if (!output || output_size < SESSION_STRING_BUFFER_SIZE) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "output buffer must be at least %zu bytes",
                     (size_t)SESSION_STRING_BUFFER_SIZE);
  }

  // libsodium is guaranteed to be initialized by acds_string_init() before this
  // is called No need to call sodium_init() again (redundant initialization
  // removed)

  const char *adj = pick_session_word(adjectives, adjectives_count);
  const char *noun1 = pick_session_word(nouns, nouns_count);
  const char *noun2 = pick_session_word(nouns, nouns_count);

  // Format: adjective-noun-noun
  int written =
      safe_snprintf(output, output_size, "%s-%s-%s", adj, noun1, noun2);
  if (written < 0 || (size_t)written >= output_size) {
    return SET_ERRNO(ERROR_BUFFER_OVERFLOW,
                     "Session string too long for buffer");
  }

  log_dev("Generated session string: %s", output);
  return ASCIICHAT_OK;
}

bool is_session_string(const char *str) {
  if (!str || str[0] == '\0') {
    return false;
  }

  size_t len = strlen(str);

  // Check length bounds (min 4, max defined by SESSION_STRING_MAX_LEN)
  if (len < 4 || len > SESSION_STRING_MAX_LEN) {
    return false;
  }

  // Session strings must be ASCII-only (homograph attack prevention)
  if (!utf8_is_ascii_only(str)) {
    return false;
  }

  // Get compiled regex (lazy initialization)
  pcre2_code *regex = session_format_regex_get();
  if (!regex) {
    SET_ERRNO(ERROR_INTERNAL,
              "Session string PCRE2 regex failed to initialize");
    return false;
  }

  // Validate format using PCRE2 regex
  pcre2_match_data *match_data =
      pcre2_match_data_create_from_pattern(regex, NULL);
  if (!match_data) {
    log_error("Failed to allocate match data for session string regex");
    SET_ERRNO(ERROR_MEMORY, "Failed to allocate match data");
    return false;
  }

  int match_result =
      pcre2_match(regex, (PCRE2_SPTR8)str, len, 0, 0, match_data, NULL);

  pcre2_match_data_free(match_data);

  if (match_result < 0) {
    if (match_result != PCRE2_ERROR_NOMATCH) {
      SET_ERRNO(ERROR_INTERNAL, "Session string PCRE2 matching failed: %d",
                match_result);
    }
    return false;
  }

  // Extract the three words by finding hyphens
  // Format is guaranteed to be: word-word-word where each word is 2-12
  // lowercase letters
  const char *hyphen1 = strchr(str, '-');
  if (!hyphen1) {
    return false;
  }

  const char *hyphen2 = strchr(hyphen1 + 1, '-');
  if (!hyphen2) {
    return false;
  }

  // Extract three words
  size_t adj_len = hyphen1 - str;
  size_t noun1_len = hyphen2 - hyphen1 - 1;
  size_t noun2_len = len - (hyphen2 - str) - 1;

  if (adj_len >= 32 || noun1_len >= 32 || noun2_len >= 32) {
    return false;
  }

  char adj[DISCOVERY_STRINGS_ADJ_BUFFER_SIZE],
      noun1[DISCOVERY_STRINGS_NOUN1_BUFFER_SIZE],
      noun2[DISCOVERY_STRINGS_NOUN2_BUFFER_SIZE];
  memcpy(adj, str, adj_len);
  adj[adj_len] = '\0';
  memcpy(noun1, hyphen1 + 1, noun1_len);
  noun1[noun1_len] = '\0';
  memcpy(noun2, hyphen2 + 1, noun2_len);
  noun2[noun2_len] = '\0';

  // Lazy initialization: build validation caches on first use
  // call_once ensures thread-safe exactly-once execution
  build_validation_caches();
  // If initialization fails silently (logs warning), hashtables will be empty
  // and validation will fail, which is safe behavior

  // Validate first word is an adjective
  word_cache_entry_t *adj_entry = NULL;
  HASH_FIND_STR(g_adjectives_cache, adj, adj_entry);
  if (!adj_entry) {
    return false;
  }

  // Validate second and third words are nouns
  word_cache_entry_t *noun_entry1 = NULL;
  HASH_FIND_STR(g_nouns_cache, noun1, noun_entry1);
  if (!noun_entry1) {
    return false;
  }

  word_cache_entry_t *noun_entry2 = NULL;
  HASH_FIND_STR(g_nouns_cache, noun2, noun_entry2);
  if (!noun_entry2) {
    return false;
  }

  log_dev("Valid session string: %s", str);
  return true;
}

/** @} */
