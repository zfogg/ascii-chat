/**
 * @weakgroup options
 * @{
 */

/**
 * @file
 * @ingroup options
 * @brief PowerShell completion generator
 */

#pragma once

#include "../../common.h"
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Generate PowerShell completion script
 */
asciichat_error_t completions_generate_powershell(FILE *output);

#ifdef __cplusplus
}
#endif

/** @} */
