//! Native session screens for applications that own their terminal output.

use std::{
    ffi::{CString, c_char},
    ptr::NonNull,
    slice,
    time::Duration,
};

use crate::{Error, check};

enum NativeUi {}

#[repr(C)]
struct NativeReconnect {
    target: *const c_char,
    transport: *const c_char,
    encryption: *const c_char,
    handshake: *const c_char,
    protocol: *const c_char,
    last_error: *const c_char,
    attempt: u32,
    attempts: u32,
    retry_seconds: u32,
    can_cancel: bool,
    can_retry: bool,
    connected_before: bool,
    use_colors: bool,
}

unsafe extern "C" {
    fn options_set_bool(field: *const c_char, value: bool) -> i32;
    fn asciichat_rust_v1_fps_counter() -> bool;
    fn asciichat_rust_v1_speaker_volume() -> f64;
    fn ui_session_create() -> *mut NativeUi;
    fn ui_session_destroy(ui: *mut NativeUi);
    fn ui_session_capture_logs(ui: *mut NativeUi);
    fn ui_session_resize(ui: *mut NativeUi, cols: i32, rows: i32);
    fn ui_session_loading(ui: *mut NativeUi, loading: bool, message: *const c_char);
    fn ui_session_reconnecting(ui: *mut NativeUi, visible: bool, view: &NativeReconnect);
    fn ui_session_log(ui: *mut NativeUi, message: *const c_char);
    fn ui_session_media(ui: *mut NativeUi, data: *const u8, length: usize) -> i32;
    fn ui_session_input(ui: *mut NativeUi, key: u32) -> i32;
    fn ui_session_tick(ui: *mut NativeUi, now_ns: u64) -> *const u8;
    fn ui_session_frame_length(ui: *const NativeUi) -> usize;
    fn ui_session_next_frame_ns(ui: *const NativeUi) -> u64;
    fn ui_session_clear(ui: *mut NativeUi);
    fn ui_session_redraw(ui: *mut NativeUi);
}

/// Keystroke understood by the session UI.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Key {
    Character(char),
    Escape,
    Up,
    Down,
    Left,
    Right,
    Delete,
    Home,
    End,
    CtrlDelete,
    PasteStart,
    PasteEnd,
    Paste,
    MediaSubmit,
    F12,
    PageUp,
    PageDown,
    ShiftEnter,
    ShiftEscape,
}

impl Key {
    fn code(self) -> u32 {
        match self {
            Self::Character(ch) => ch as u32,
            Self::Escape => 27,
            Self::Up => 0x110000,
            Self::Down => 0x110001,
            Self::Left => 0x110002,
            Self::Right => 0x110003,
            Self::Delete => 0x110004,
            Self::Home => 0x110005,
            Self::End => 0x110006,
            Self::CtrlDelete => 0x110007,
            Self::PasteStart => 0x110008,
            Self::PasteEnd => 0x110009,
            Self::Paste => 0x11000a,
            Self::MediaSubmit => 0x11000b,
            Self::F12 => 0x11000c,
            Self::PageUp => 0x11000d,
            Self::PageDown => 0x11000e,
            Self::ShiftEnter => 0x11000f,
            Self::ShiftEscape => 0x110010,
        }
    }
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Action {
    Settings,
    Help,
    Close,
    SeekBack,
    SeekForward,
    Pause,
    Volume,
    Debug,
    Logs,
    ToggleMedia,
    Quit,
    ForceQuit,
    Retry,
}

/// The connection details displayed while the host attempts to reconnect.
#[derive(Clone, Copy, Debug, Default)]
pub struct ReconnectView<'a> {
    pub target: &'a str,
    pub transport: &'a str,
    pub encryption: &'a str,
    pub handshake: &'a str,
    pub protocol: &'a str,
    pub last_error: &'a str,
    pub attempt: u32,
    pub attempts: u32,
    pub retry_seconds: u32,
    pub can_cancel: bool,
    pub can_retry: bool,
    pub connected_before: bool,
    pub use_colors: bool,
}

/// An output-independent session UI. The caller handles input and writes
/// returned ANSI frames. Some settings keys update native SDK options.
pub struct SessionUi(NonNull<NativeUi>);

impl SessionUi {
    pub fn new(capture_logs: bool) -> Result<Self, Error> {
        let ui = NonNull::new(unsafe { ui_session_create() }).ok_or(Error::Native {
            operation: "terminal UI creation",
            code: -1,
        })?;
        if capture_logs {
            unsafe { ui_session_capture_logs(ui.as_ptr()) };
        }
        Ok(Self(ui))
    }

    pub fn resize(&mut self, columns: u16, rows: u16) -> Result<(), Error> {
        if columns == 0 || rows == 0 {
            return Err(Error::InvalidTerminalInput);
        }
        unsafe { ui_session_resize(self.0.as_ptr(), i32::from(columns), i32::from(rows)) };
        Ok(())
    }

    pub fn loading(&mut self, message: Option<&str>) -> Result<(), Error> {
        let text = c_string(message.unwrap_or_default())?;
        unsafe { ui_session_loading(self.0.as_ptr(), message.is_some(), text.as_ptr()) };
        Ok(())
    }

    pub fn reconnecting(&mut self, view: Option<ReconnectView<'_>>) -> Result<(), Error> {
        let state = view.unwrap_or_default();
        let target = c_string(state.target)?;
        let transport = c_string(state.transport)?;
        let encryption = c_string(state.encryption)?;
        let handshake = c_string(state.handshake)?;
        let protocol = c_string(state.protocol)?;
        let last_error = c_string(state.last_error)?;
        let native = NativeReconnect {
            target: target.as_ptr(),
            transport: transport.as_ptr(),
            encryption: encryption.as_ptr(),
            handshake: handshake.as_ptr(),
            protocol: protocol.as_ptr(),
            last_error: last_error.as_ptr(),
            attempt: state.attempt,
            attempts: state.attempts,
            retry_seconds: state.retry_seconds,
            can_cancel: state.can_cancel,
            can_retry: state.can_retry,
            connected_before: state.connected_before,
            use_colors: state.use_colors,
        };
        unsafe { ui_session_reconnecting(self.0.as_ptr(), view.is_some(), &native) };
        Ok(())
    }

    pub fn log(&mut self, message: &str) -> Result<(), Error> {
        let text = c_string(message)?;
        unsafe { ui_session_log(self.0.as_ptr(), text.as_ptr()) };
        Ok(())
    }

    pub fn media(&mut self, text: &str) -> Result<(), Error> {
        check("terminal UI media", unsafe {
            ui_session_media(self.0.as_ptr(), text.as_ptr(), text.len())
        })
    }

    pub fn key(&mut self, key: Key) -> Option<Action> {
        match unsafe { ui_session_input(self.0.as_ptr(), key.code()) } {
            1 => Some(Action::Settings),
            2 => Some(Action::Help),
            3 => Some(Action::Close),
            4 => Some(Action::SeekBack),
            5 => Some(Action::SeekForward),
            6 => Some(Action::Pause),
            7 => Some(Action::Volume),
            8 => Some(Action::Debug),
            9 => Some(Action::Logs),
            10 => Some(Action::ToggleMedia),
            11 => Some(Action::Quit),
            12 => Some(Action::ForceQuit),
            13 => Some(Action::Retry),
            _ => None,
        }
    }

    /// Compose the next frame for the application's monotonic clock.
    pub fn tick(&mut self, elapsed: Duration) -> Result<Option<&str>, Error> {
        let now = elapsed
            .as_nanos()
            .try_into()
            .map_err(|_| Error::InvalidTerminalInput)?;
        let text = unsafe { ui_session_tick(self.0.as_ptr(), now) };
        if text.is_null() {
            return Ok(None);
        }
        let length = unsafe { ui_session_frame_length(self.0.as_ptr()) };
        let bytes = unsafe { slice::from_raw_parts(text, length) };
        std::str::from_utf8(bytes)
            .map(Some)
            .map_err(Error::InvalidText)
    }

    pub fn next_frame_at(&self) -> Option<Duration> {
        let time = unsafe { ui_session_next_frame_ns(self.0.as_ptr()) };
        (time != u64::MAX).then(|| Duration::from_nanos(time))
    }

    pub fn clear(&mut self) {
        unsafe { ui_session_clear(self.0.as_ptr()) };
    }

    pub fn redraw(&mut self) {
        unsafe { ui_session_redraw(self.0.as_ptr()) };
    }

    /// Update the SDK's shared session-audio setting.
    pub fn set_audio_enabled(&mut self, enabled: bool) -> Result<(), Error> {
        crate::discovery::initialize_native()?;
        check("session audio option", unsafe {
            options_set_bool(c"audio_enabled".as_ptr(), enabled)
        })
    }

    pub fn fps_counter_enabled(&self) -> bool {
        unsafe { asciichat_rust_v1_fps_counter() }
    }

    pub fn speaker_volume(&self) -> f64 {
        unsafe { asciichat_rust_v1_speaker_volume() }
    }
}

impl Drop for SessionUi {
    fn drop(&mut self) {
        unsafe { ui_session_destroy(self.0.as_ptr()) };
    }
}

fn c_string(text: &str) -> Result<CString, Error> {
    CString::new(text).map_err(|_| Error::InvalidTerminalInput)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn presents_media_and_responds_to_help() {
        let mut ui = SessionUi::new(false).unwrap();
        ui.resize(80, 24).unwrap();
        ui.media("a media frame\n").unwrap();
        ui.redraw();
        let frame = ui.tick(Duration::from_millis(16)).unwrap().unwrap();
        assert!(frame.contains("a media frame"));
        assert_eq!(ui.key(Key::Character('?')), Some(Action::Help));
        assert!(ui.tick(Duration::from_millis(32)).unwrap().is_some());
        ui.clear();
    }
}
