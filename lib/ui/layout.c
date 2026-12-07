/**
 * @file
 * @ingroup module_ui
 */

/**
 * @weakgroup module_ui
 * @{
 */

#include <ascii-chat/ui/layout.h>
#include <stdckdint.h>

asciichat_error_t ui_layout_measure(terminal_size_t size, int header,
                                    int detail, int footer, ui_layout_t *out) {
  int chrome, body_row, detail_row, footer_row;
  if (!out || size.cols < 1 || size.rows < 1 || header < 0 || detail < 0 || footer < 0 ||
      ckd_add(&body_row, header, 1) || ckd_add(&chrome, header, detail) ||
      ckd_add(&chrome, chrome, footer) ||
      ckd_add(&detail_row, size.rows - detail - footer, 1) ||
      ckd_add(&footer_row, size.rows - footer, 1))
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid TUI geometry or fixed row counts");
  *out = (ui_layout_t){.body_row = body_row,
                       .body_rows = size.rows > chrome ? size.rows - chrome : 0,
                       .detail_row = detail_row,
                       .footer_row = footer_row};
  if (out->detail_row < 1)
    out->detail_row = 1;
  if (out->footer_row < 1)
    out->footer_row = 1;
  return ASCIICHAT_OK;
}

/** @} */
