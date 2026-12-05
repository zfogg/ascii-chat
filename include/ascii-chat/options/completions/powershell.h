/**
 * @file powershell.h
 * @brief PowerShell completion generator
 * @ingroup options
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
