/**
 * @weakgroup options
 * @{
 */

/**
 * @file
 * @ingroup options
 * @brief Zsh shell completion generator
 */

#pragma once

#include "../../common.h"
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Generate zsh completion script
 */
asciichat_error_t completions_generate_zsh(FILE *output);

#ifdef __cplusplus
}
#endif

/** @} */
