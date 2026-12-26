/**
 * @weakgroup options
 * @{
 */

/**
 * @file
 * @ingroup options
 * @brief Read a per-snapshot option selection.
 */
#pragma once

/**
 * @brief Check whether the user selected a setting that tracks provenance.
 *
 * @param name Unquoted options_t field name, such as flip_x or palette.
 * @param opts Pointer to the options snapshot.
 * @return True when the setting was explicitly selected.
 */
#define IS_OPTION_EXPLICIT(name, opts) ((opts) && (opts)->name##_explicit)

/** @} */
