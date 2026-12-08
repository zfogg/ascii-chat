/**
 * @file
 * @brief Resolve and verify the native multilingual caption model.
 */
#pragma once

#include <stddef.h>

/** Use a custom model or resolve the default model in the application data
 * directory. */
int caption_model_resolve(const char *custom, char *path, size_t capacity,
                          int (*cancel)(void *), void *context);
