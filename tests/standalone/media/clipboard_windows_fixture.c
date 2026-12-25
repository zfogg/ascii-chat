#include "clipboard_windows_fixture.h"
#define platform_clipboard_read clipboard_fixture_read
#define platform_clipboard_set_path_formatter                                  \
  clipboard_fixture_set_path_formatter
#include <libplatform/clipboard.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>
// shellapi.h requires the Windows base declarations above.
#include <shellapi.h>

static bool opened, invalid_access;
static UINT file_count;
static const wchar_t *clipboard_text;

void clipboard_fixture_set(const wchar_t *text, unsigned int count) {
  opened = false;
  invalid_access = false;
  clipboard_text = text;
  file_count = count;
}

bool clipboard_fixture_closed(void) { return !opened && !invalid_access; }

static BOOL fake_open(HWND owner) {
  (void)owner;
  invalid_access |= opened;
  opened = true;
  return TRUE;
}
static BOOL fake_close(void) {
  invalid_access |= !opened;
  opened = false;
  return TRUE;
}
static BOOL fake_has(UINT format) {
  return format == CF_HDROP && file_count != 0;
}
static HANDLE fake_data(UINT format) {
  invalid_access |= !opened;
  return format == CF_HDROP || clipboard_text ? (HANDLE)1 : NULL;
}
static LPVOID fake_lock(HGLOBAL data) {
  (void)data;
  return (LPVOID)clipboard_text;
}
static BOOL fake_unlock(HGLOBAL data) {
  (void)data;
  return TRUE;
}
static UINT fake_query(HDROP drop, UINT index, LPWSTR output, UINT capacity) {
  (void)drop;
  if (index == 0xffffffff)
    return file_count;
  UINT length = (UINT)wcslen(clipboard_text);
  if (output && capacity > length)
    memcpy(output, clipboard_text, ((size_t)length + 1) * sizeof(wchar_t));
  return length;
}
#define OpenClipboard fake_open
#define CloseClipboard fake_close
#define IsClipboardFormatAvailable fake_has
#define GetClipboardData fake_data
#define GlobalLock fake_lock
#define GlobalUnlock fake_unlock
#define DragQueryFileW fake_query
// The fixture owns and frees the copies in its own CRT heap.
#define platform_strdup _strdup
#include "windows/clipboard.c"
