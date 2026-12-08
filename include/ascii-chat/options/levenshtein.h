/**
 * @file
 * @ingroup options
 */

/**
 * @brief Levenshtein distance algorithm for fuzzy string matching
 * @addtogroup options
 * @{
 *
 * MIT licensed.
 * Copyright (c) 2015 Titus Wormer <tituswormer@gmail.com>
 * From: https://github.com/wooorm/levenshtein.c
 */

#ifndef LEVENSHTEIN_H
#define LEVENSHTEIN_H

#include "../common.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Maximum edit distance to suggest an option
 *
 * Threshold of 4 catches common typos including:
 * - Single character errors (e.g., port-forwad → port-forwarding: distance 4)
 * - Transpositions (e.g., colo-mod → color-mode: distance 2)
 * - Short option typos (e.g., prot → port: distance 2)
 * While still filtering out completely unrelated options.
 */
#define LEVENSHTEIN_SUGGESTION_THRESHOLD 4

/**
 * @brief Calculate Levenshtein distance between two strings
 *
 * The Levenshtein distance is the minimum number of single-character edits
 * (insertions, deletions, or substitutions) required to change one string
 * into the other.
 *
 * @param a First string
 * @param b Second string
 * @return Edit distance, or SIZE_MAX on error
 *
 * @see https://en.wikipedia.org/wiki/Levenshtein_distance
 */
size_t asciichat_levenshtein(const char *a, const char *b);

/**
 * @brief Calculate Levenshtein distance with explicit string lengths
 *
 * @param a First string
 * @param length Length of first string
 * @param b Second string
 * @param bLength Length of second string
 * @return Edit distance, or SIZE_MAX on error
 */
size_t asciichat_levenshtein_n(const char *a, const size_t length,
                               const char *b, const size_t bLength);

/**
 * @brief Find the most similar string from a NULL-terminated array
 *
 * Searches through an array of candidate strings to find the one most similar
 * to the input string, using Levenshtein distance.
 *
 * @param unknown The string to match against
 * @param candidates NULL-terminated array of candidate strings
 * @return Best matching string, or NULL if no match within threshold
 */
const char *asciichat_levenshtein_find_similar(const char *unknown,
                                               const char *const *candidates);

/** @} */

#ifdef __cplusplus
}
#endif

#endif // LEVENSHTEIN_H
