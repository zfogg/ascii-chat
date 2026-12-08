/**
 * @file
 * @brief Resolve and verify the native multilingual caption model.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

/** Use a custom model or resolve the default model in the application data
 * directory. */
int caption_model_resolve(const char *custom, bool live, char *path,
                          size_t capacity, int (*cancel)(void *),
                          void *context);
