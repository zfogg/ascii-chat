/**
 * @weakgroup options_manpage
 * @{
 */

/**
 * @file
 * @ingroup options_manpage
 * @brief USAGE section generator for man pages
 *
 * Generates the USAGE section from usage descriptors showing
 * different ways to invoke the program.
 */

#pragma once

#include "../../../options/builder.h"
#include <stddef.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Generate USAGE section content
 *
 * Creates USAGE section from usage descriptors with proper
 * groff tagged paragraph formatting.
 *
 * @param[in] config Options configuration with usage descriptors
 * @return Newly allocated content string (caller must free)
 *
 * @ingroup options_manpage
 */
char *manpage_content_generate_usage(const options_config_t *config);

/**
 * @brief Free generated usage content
 *
 * @param[in] content Content to free (can be NULL)
 *
 * @ingroup options_manpage
 */
void manpage_content_free_usage(char *content);

#ifdef __cplusplus
}
#endif

/** @} */
