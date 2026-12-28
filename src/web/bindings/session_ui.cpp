/**
 * @file
 * @ingroup wasm_bindings
 */

/**
 * @weakgroup wasm_bindings
 * @{
 */

#include <algorithm>
#include <emscripten/bind.h>
extern "C" {
#include "../common/capture.h"
#include "../mirror.h"
#include <ascii-chat/tui/controller.h>
#include <ascii-chat/tui/session.h>
#include <options/options.h>
}

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// Controller callbacks operate on the session currently handling browser input.
static thread_local ui_session_t *active_session = nullptr;
extern "C" terminal_size_t ui_controller_size(void) {
  return ui_session_size(active_session);
}
extern "C" void ui_controller_redraw(void) {
  ui_session_redraw(active_session);
}

// The C session owns the frame returned by tick. Copy it before the next call.
class SessionUiBinding {
public:
  static int setAudio(int value) {
    return static_cast<int>(options_set_bool("audio_enabled", value != 0));
  }
  static int fps() { return static_cast<int>(GET_OPTION(fps_counter)); }
  static double volume() {
    return static_cast<double>(GET_OPTION(speakers_volume));
  }
  SessionUiBinding() : SessionUiBinding(true) {}
  explicit SessionUiBinding(bool capture_logs) : session_(ui_session_create()) {
    if (session_ && capture_logs)
      ui_session_capture_logs(session_);
  }
  ~SessionUiBinding() { close(); }

  SessionUiBinding(const SessionUiBinding &) = delete;
  SessionUiBinding &operator=(const SessionUiBinding &) = delete;

  bool valid() const { return session_ != nullptr; }
  int error() const {
    return valid() ? 0 : static_cast<int>(ERROR_INVALID_STATE);
  }
  void close() {
    if (!session_)
      return;
    ui_session_destroy(session_);
    session_ = nullptr;
  }
  void resize(int cols, int rows) {
    if (!session_)
      return;
    ui_session_resize(session_, cols, rows);
  }
  void loading(bool loading, const std::string &message) {
    if (!session_)
      return;
    ui_session_loading(session_, loading, message.c_str());
  }
  void reconnecting(bool visible, const std::string &target,
                    const std::string &transport, const std::string &encryption,
                    const std::string &handshake, const std::string &protocol,
                    const std::string &last_error, int attempt, int attempts,
                    int retry_seconds, bool connected_before, bool can_cancel,
                    bool can_retry) {
    if (!session_)
      return;
    ui_reconnect_view_t view = {
        .target = target.c_str(),
        .transport = transport.c_str(),
        .encryption = encryption.c_str(),
        .handshake = handshake.c_str(),
        .protocol = protocol.c_str(),
        .last_error = last_error.c_str(),
        .attempt = static_cast<uint32_t>(std::max(0, attempt)),
        .attempts = static_cast<uint32_t>(std::max(0, attempts)),
        .retry_seconds = static_cast<uint32_t>(std::max(0, retry_seconds)),
        .can_cancel = can_cancel,
        .can_retry = can_retry,
        .connected_before = connected_before,
        .use_colors = true};
    ui_session_reconnecting(session_, visible, &view);
  }
  void log(const std::string &message) {
    if (!session_)
      return;
    ui_session_log(session_, message.c_str());
  }
  int media(const std::string &text) {
    if (!session_)
      return error();
    return ui_session_media(session_, text.data(), text.size());
  }
  int key(int key) {
    if (!session_)
      return error();
    ui_session_t *previous = active_session;
    active_session = session_;
    int result = ui_session_input(session_, static_cast<keyboard_key_t>(key));
    active_session = previous;
    return result;
  }
  std::optional<std::string> tick(double milliseconds) {
    if (!session_)
      return std::nullopt;
    ui_session_t *previous = active_session;
    active_session = session_;
    const char *frame = ui_session_tick(
        session_, static_cast<uint64_t>(milliseconds * 1000000));
    active_session = previous;
    return frame ? std::optional<std::string>(frame) : std::nullopt;
  }
  void clear() {
    if (!session_)
      return;
    ui_session_clear(session_);
  }
  void redraw() {
    if (!session_)
      return;
    ui_session_redraw(session_);
  }
  bool overlayActive() const { return ui_session_overlay_active(session_); }

private:
  ui_session *session_;
};

EMSCRIPTEN_BINDINGS(ascii_chat_session_ui) {
  emscripten::class_<SessionUiBinding>("SessionUiBinding")
      .constructor<>()
      .constructor<bool>()
      .function("valid", &SessionUiBinding::valid)
      .function("error", &SessionUiBinding::error)
      .function("close", &SessionUiBinding::close)
      .function("resize", &SessionUiBinding::resize)
      .function("loading", &SessionUiBinding::loading)
      .function("reconnecting", &SessionUiBinding::reconnecting)
      .function("log", &SessionUiBinding::log)
      .function("media", &SessionUiBinding::media)
      .function("key", &SessionUiBinding::key)
      .function("tick", &SessionUiBinding::tick)
      .function("clear", &SessionUiBinding::clear)
      .function("redraw", &SessionUiBinding::redraw)
      .function("overlayActive", &SessionUiBinding::overlayActive)
      .class_function("setAudio", &SessionUiBinding::setAudio)
      .class_function("fps", &SessionUiBinding::fps)
      .class_function("volume", &SessionUiBinding::volume);
}

/** @} */
