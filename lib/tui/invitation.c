/**
 * @file
 * @ingroup tui
 */

/**
 * @weakgroup tui
 * @{
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define TUI_INVITATION_LINE_BUFFER_SIZE 80

#include <ascii-chat/discovery/strings.h>
#include <ascii-chat/tui/invitation.h>
#include <ascii-chat/util/utf8.h>
#include <ascii-chat/video/anim/controller.h>
#include <ascii-chat/video/rgba/image.h>
#include <stdio.h>
#include <string.h>

static rgb_pixel_t get_rainbow_color_rgb(double position) {
  animation_sample_t sample = {.type = ANIMATION_SPLASH_RAINBOW};
  rgb_pixel_t color = {0};
  animation_target_t target = {.type = ANIMATION_TARGET_COLOR,
                               .color = {.position = position, .out = &color}};
  animation_apply(&sample, &target);
  return color;
}

static void centered_line(frame_buffer_t *buf, const char *text, int bytes,
                          int cols, int frame, bool colors) {
  int width = utf8_display_width_n(text, (size_t)bytes);
  int padding = (cols - width) / 2;
  frame_buffer_printf(buf, "%*s", padding > 0 ? padding : 0, "");
  for (int offset = 0; offset < bytes;) {
    int character_bytes =
        utf8_next_char_bytes(text + offset, (size_t)(bytes - offset));
    if (character_bytes <= 0)
      character_bytes = 1;
    bool is_space = character_bytes == 1 && text[offset] == ' ';
    if (colors && !is_space) {
      rgb_pixel_t color = get_rainbow_color_rgb((offset + frame / 5.0) / 30.0);
      frame_buffer_printf(buf, "\033[38;2;%u;%u;%um%.*s\033[0m", color.r,
                          color.g, color.b, character_bytes, text + offset);
    } else {
      frame_buffer_printf(buf, "%.*s", character_bytes, text + offset);
    }
    offset += character_bytes;
  }
  frame_buffer_printf(buf, "\033[K\r\n");
}

void invitation_render_logo(frame_buffer_t *buf, int cols, int frame,
                            bool colors, bool compact) {
  const char *ascii_logo[4] = {
      "  __ _ ___  ___(_|_)       ___| |__   __ _| |_ ",
      " / _` / __|/ __| | |_____ / __| '_ \\ / _` | __| ",
      "| (_| \\__ \\ (__| | |_____| (__| | | | (_| | |_ ",
      " \\__,_|___/\\___|_|_|      \\___|_| |_|\\__,_|\\__| "};
  if (compact) {
    const char *title = "ascii-chat";
    int len = (int)strlen(title);
    centered_line(buf, title, len < cols ? len : cols, cols, frame, colors);
    return;
  }
  // Pad every row to the same width so the ASCII glyphs stay aligned.
  int width = 0;
  for (int i = 0; i < 4; ++i) {
    int len = (int)strlen(ascii_logo[i]);
    if (len > width)
      width = len;
  }
  for (int i = 0; i < 4; ++i) {
    char line[TUI_INVITATION_LINE_BUFFER_SIZE];
    snprintf(line, sizeof(line), "%-*s", width, ascii_logo[i]);
    centered_line(buf, line, width < cols ? width : cols, cols, frame, colors);
  }
}

void invitation_render_rainbow_clouds(frame_buffer_t *buf, int cols, int frame,
                                      bool colors, bool unicode) {
  const char *clouds = unicode ? "╭─╮  ╭─╮  ╭─╮" : "(__)  (__)  (__)";
  int bytes = (int)strlen(clouds);
  centered_line(buf, clouds, bytes, cols, frame + 9, colors);
}

void invitation_render(frame_buffer_t *buf, terminal_size_t size,
                       const char *session, bool joining, int frame,
                       bool colors) {
  if (!buf || size.cols < 2 || size.rows < 2)
    return;
  int cols = size.cols - 1;
  int rows = size.rows - 1;
  bool ready = session && session[0];
  const char *label = ready ? (joining ? "Connecting to session:"
                                       : "Share this string to connect:")
                            : "Creating session...";
  char command[SESSION_STRING_BUFFER_SIZE + 32];
  snprintf(command, sizeof(command), "Run: ascii-chat %s",
           ready ? session : "");
  const char *lines[3] = {label, ready ? session : "",
                          ready && !joining ? command : ""};
  int text_rows = 0;
  for (int i = 0; i < 3; ++i) {
    if (lines[i][0])
      text_rows += ((int)strlen(lines[i]) + cols - 1) / cols;
  }
  bool compact = cols < 52 || rows < text_rows + 7;
  int logo_rows = compact ? 1 : 4;
  bool show_logo = rows >= text_rows + logo_rows + 1;
  int height = text_rows + (show_logo ? logo_rows + 1 : 0);
  int top = rows > height ? (rows - height) / 2 : 0;
  int used = 0;
  for (; used < top; ++used)
    frame_buffer_printf(buf, "\n");
  if (show_logo) {
    invitation_render_logo(buf, cols, frame, colors, compact);
    frame_buffer_printf(buf, "\n");
    used += logo_rows + 1;
  }
  // On exceptionally short terminals prioritize the string and its command.
  int first = height > rows && ready ? 1 : 0;
  for (int i = first; i < 3 && used < rows; ++i) {
    const char *text = lines[i];
    size_t remaining = strlen(text);
    while (remaining && used < rows) {
      int length = remaining > (size_t)cols ? cols : (int)remaining;
      centered_line(buf, text, length, cols, frame, false);
      text += length;
      remaining -= length;
      ++used;
    }
  }
  // Erase stale logs/rows after a layout change without clearing between
  // frames.
  frame_buffer_printf(buf, "\033[J");
}

/** @} */
