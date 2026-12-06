/**
 * @file
 * @ingroup module_ui
 */

/**
 * @weakgroup module_ui
 * @{
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define UI_OUTPUT_TEXT_BUFFER_SIZE 4096

#include <ascii-chat/ui/output.h>
#include <libplatform/atomic.h>
#include <libplatform/compiler.h>
#include <libplatform/system.h>
#include <libplatform/terminal.h>
#include <stdarg.h>
#include <stdio.h>
static atomic_ptr_t g_writer;
void ui_output_set_writer(ui_output_write_fn writer) {
  atomic_ptr_store(&g_writer, (void *)writer);
}
asciichat_error_t ui_output_write(int fd, const char *data, size_t length) {
  if (fd < 0 || (!data && length))
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid UI output descriptor or text");
  ui_output_write_fn writer = (ui_output_write_fn)atomic_ptr_load(&g_writer);
  if (writer)
    return writer(fd, data, length);
  return platform_write_all(fd, data, length) == length
             ? ASCIICHAT_OK
             : SET_ERRNO_SYS(ERROR_FILE_OPERATION,
                             "Cannot write complete UI output");
}
asciichat_error_t ui_output_printf(int fd, const char *format, ...) {
  if (!format)
    return SET_ERRNO(ERROR_INVALID_PARAM, "UI output format is NULL");
  char text[UI_OUTPUT_TEXT_BUFFER_SIZE];
  va_list args;
  va_start(args, format);
  int n = vsnprintf(text, sizeof(text), format, args);
  va_end(args);
  if (n < 0 || (size_t)n >= sizeof(text))
    return SET_ERRNO(ERROR_BUFFER_OVERFLOW,
                     "UI formatted output exceeds capacity");
  return ui_output_write(fd, text, (size_t)n);
}

/** @} */
