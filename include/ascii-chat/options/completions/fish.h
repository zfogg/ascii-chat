/**
 * @weakgroup options
 * @{
 */

/**
 * @file
 * @ingroup options
 * @brief Fish shell completion generator
 */

#pragma once

#include "../../common.h"
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Generate fish completion script
 */
asciichat_error_t completions_generate_fish(FILE *output);

#ifdef __cplusplus
}
#endif

/** @} */
