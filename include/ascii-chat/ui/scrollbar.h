/**
 * @weakgroup module_ui
 * @{
 */

/**
 * @file
 * @ingroup module_ui
 */

#pragma once
#include <ascii-chat/ui/frame_buffer.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
  size_t start, length;
  bool visible;
  /**
   * @brief For ui scrollbar geometry, this is the live record that ties
   * `start`, `length`, `visible` together. The owning code creates it, updates
   * it while work is active, and releases its handles and pointed-to storage
   * before freeing the record.
   */
} ui_scrollbar_geometry_t;
ui_scrollbar_geometry_t ui_scrollbar_measure(size_t total, size_t visible,
                                             size_t offset, size_t height);
/** Format one track cell; caller supplies storage (no allocation or output). */
void ui_scrollbar_cell(char *output, size_t capacity, size_t row, size_t height,
                       size_t total, size_t visible, size_t offset);
void ui_scrollbar_render(frame_buffer_t *output, int row, int column,
                         int height, size_t total, size_t visible,
                         size_t offset);

#ifdef __cplusplus
}
#endif

/** @} */
