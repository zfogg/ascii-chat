/**
 * @file
 * @ingroup module_ui
 */

/**
 * @weakgroup module_ui
 * @{
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define UI_HELP_MENU_KEY_BUFFER_SIZE 96
#define UI_HELP_MENU_TEXT_COUNT 64
#define UI_HELP_MENU_LHS_BUFFER_SIZE 1024
#define UI_HELP_MENU_RHS_BUFFER_SIZE 1024
#define UI_HELP_MENU_PADDED_BUFFER_SIZE 2048
#define UI_HELP_MENU_KEY_EXTENDED_BUFFER_SIZE 256
#define UI_HELP_MENU_DESCRIPTION_BUFFER_SIZE 768
#define UI_HELP_MENU_STYLED_KEYS_BUFFER_SIZE 512
#define UI_HELP_MENU_BINDING_BUFFER_SIZE 64
#define UI_HELP_MENU_STYLED_BUFFER_SIZE 512
#define UI_HELP_MENU_VALUES_BUFFER_SIZE 512

/* Existing buffer budgets in bytes, including NUL for text storage. */
#define HELP_MENU_TEXT_LINE_BUFFER_SIZE 2048

#include <ascii-chat/ui/help_menu.h>
#include <ascii-chat/ui/text.h>
#include <ascii-chat/util/display.h>
#include <ascii-chat/util/string.h>
#include <stdio.h>
#include <string.h>

void ui_help_keys(char *out, size_t cap, const char *keys) {
  if (!out || !cap) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Help keys require output storage");
    return;
  }
  size_t used = 0;
  out[0] = '\0';
  if (!keys)
    return;
  for (const char *p = keys; *p;) {
    if (used + 1 >= cap) {
      SET_ERRNO(ERROR_BUFFER_OVERFLOW, "Help key output buffer is too small");
      return;
    }
    if (*p == ' ' || *p == '/' || *p == '|' || *p == '(' || *p == ')') {
      out[used++] = *p++;
      out[used] = '\0';
    } else {
      const char *start = p;
      while (*p && *p != ' ' && *p != '/' && *p != '|' && *p != '(' &&
             *p != ')')
        ++p;
      char key[UI_HELP_MENU_KEY_BUFFER_SIZE];
      if ((size_t)(p - start) >= sizeof(key)) {
        SET_ERRNO(ERROR_BUFFER_OVERFLOW, "Help key token is too long");
        return;
      }
      snprintf(key, sizeof(key), "%.*s", (int)(p - start), start);
      const char *styled = colored_string(LOG_COLOR_WARN, key);
      size_t length = strlen(styled);
      if (length >= cap - used) {
        SET_ERRNO(ERROR_BUFFER_OVERFLOW, "Help key output buffer is too small");
        return;
      }
      memcpy(out + used, styled, length + 1);
      used += length;
    }
  }
}

static void measure(const ui_help_menu_t *m, int *keys, int *left, int *right) {
  *keys = *left = *right = 0;
  for (size_t i = 0; i < m->count; ++i) {
    int k = m->entries[i].keys ? display_width(m->entries[i].keys) : 0;
    if (k > *keys)
      *keys = k;
  }
  for (size_t i = 0; i < m->count; ++i) {
    int w = display_width(m->entries[i].description);
    if (m->entries[i].keys)
      w += *keys + 2;
    if (w > *left)
      *left = w;
  }
  for (size_t i = 0; i < m->settings_count; ++i) {
    int w = display_width(m->settings[i]);
    if (w > *right)
      *right = w;
  }
}

terminal_size_t ui_help_menu_measure(const ui_help_menu_t *m) {
  if (!m || (m->count && !m->entries) || (m->settings_count && !m->settings)) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Invalid help menu entries or settings");
    return (terminal_size_t){0};
  }
  int keys, left, right;
  measure(m, &keys, &left, &right);
  int width = left + (right ? right + 3 : 0);
  if (m->title && display_width(m->title) > width)
    width = display_width(m->title);
  if (m->footer && display_width(m->footer) > width)
    width = display_width(m->footer);
  size_t rows = m->count > m->settings_count ? m->count : m->settings_count;
  return (terminal_size_t){.cols = width + 6,
                           .rows = (int)rows + 8 + m->top_margin};
}

bool ui_help_menu_render(frame_buffer_t *out, terminal_size_t size,
                         const ui_help_menu_t *m) {
  if (!out || !m || (m->count && !m->entries) ||
      (m->settings_count && !m->settings) || m->count > 62 ||
      m->settings_count > 62) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Invalid help output or entry counts");
    return false;
  }
  char text[UI_HELP_MENU_TEXT_COUNT][HELP_MENU_TEXT_LINE_BUFFER_SIZE];
  const char *lines[UI_HELP_MENU_TEXT_COUNT];
  size_t rows = m->count > m->settings_count ? m->count : m->settings_count;
  int keys, left, right;
  measure(m, &keys, &left, &right);
  lines[0] = "";
  for (size_t i = 0; i < rows; ++i) {
    char lhs[UI_HELP_MENU_LHS_BUFFER_SIZE] = "",
         rhs[UI_HELP_MENU_RHS_BUFFER_SIZE] = "",
         padded[UI_HELP_MENU_PADDED_BUFFER_SIZE];
    if (i < m->count) {
      const ui_help_entry_t *entry = &m->entries[i];
      if (!entry->keys)
        snprintf(lhs, sizeof(lhs), "%s", entry->description);
      else {
        char key[UI_HELP_MENU_KEY_EXTENDED_BUFFER_SIZE],
            description[UI_HELP_MENU_DESCRIPTION_BUFFER_SIZE];
        char styled_keys[UI_HELP_MENU_STYLED_KEYS_BUFFER_SIZE];
        ui_help_keys(styled_keys, sizeof(styled_keys), entry->keys);
        ui_text_cell(key, sizeof(key), styled_keys, keys, UI_ALIGN_LEFT);
        ui_text_values_style(description, sizeof(description),
                             entry->description, LOG_COLOR_FATAL);
        const int field_width = (int)((sizeof(lhs) - 3) / 2);
        snprintf(lhs, sizeof(lhs), "%.*s  %.*s", field_width, key, field_width,
                 description);
      }
    }
    if (i < m->settings_count) {
      const char *setting = m->settings[i];
      const char *end = setting[0] == '(' ? strchr(setting, ')') : NULL;
      if (end) {
        char binding[UI_HELP_MENU_BINDING_BUFFER_SIZE] = "",
             styled[UI_HELP_MENU_STYLED_BUFFER_SIZE] = "";
        snprintf(binding, sizeof(binding), "%.*s", (int)(end + 1 - setting),
                 setting);
        ui_help_keys(styled, sizeof(styled), binding);
        char values[UI_HELP_MENU_VALUES_BUFFER_SIZE] = "";
        ui_text_values_style(values, sizeof(values), end + 1, LOG_COLOR_FATAL);
        size_t rhs_pos = 0;
        size_t styled_len = strlen(styled);
        size_t styled_copy =
            styled_len < sizeof(rhs) - 1 ? styled_len : sizeof(rhs) - 1;
        memcpy(rhs, styled, styled_copy);
        rhs_pos += styled_copy;
        size_t values_len = strlen(values);
        size_t values_copy = values_len < sizeof(rhs) - 1 - rhs_pos
                                 ? values_len
                                 : sizeof(rhs) - 1 - rhs_pos;
        memcpy(rhs + rhs_pos, values, values_copy);
        rhs[rhs_pos + values_copy] = '\0';
      } else
        ui_text_values_style(rhs, sizeof(rhs), setting, LOG_COLOR_FATAL);
    }
    ui_text_cell(padded, sizeof(padded), lhs, left, UI_ALIGN_LEFT);
    size_t text_pos = 0;
    size_t padded_copy = strlen(padded);
    if (padded_copy >= sizeof(text[i]))
      padded_copy = sizeof(text[i]) - 1;
    memcpy(text[i] + text_pos, padded, padded_copy);
    text_pos += padded_copy;
    if (right && text_pos + 3 < sizeof(text[i])) {
      memcpy(text[i] + text_pos, "   ", 3);
      text_pos += 3;
    }
    size_t rhs_copy = strlen(rhs);
    if (rhs_copy > sizeof(text[i]) - text_pos - 1)
      rhs_copy = sizeof(text[i]) - text_pos - 1;
    memcpy(text[i] + text_pos, rhs, rhs_copy);
    text[i][text_pos + rhs_copy] = '\0';
    lines[i + 1] = text[i];
  }
  ui_popup_t box = {.title = m->title,
                    .lines = lines,
                    .line_count = rows + 1,
                    .footer = m->footer,
                    .top_margin = m->top_margin};
  return ui_popup_render(out, size, &box);
}

/** @} */
