//! Error details and recovery classification from the native SDK.

use std::{
    ffi::{CStr, c_char, c_void},
    ptr,
};

type Visit =
    unsafe extern "C" fn(i32, *const c_char, *const c_char, i32, *const c_char, *mut c_void);

unsafe extern "C" {
    fn asciichat_rust_v1_error_description(code: i32) -> *const c_char;
    fn asciichat_rust_v1_errors(visit: Visit, context: *mut c_void);
    fn errno_clear();
    fn network_error_action(code: i32) -> i32;
}

pub fn description(code: i32) -> &'static str {
    let text = unsafe { asciichat_rust_v1_error_description(code) };
    if text.is_null() {
        return "Unknown native error";
    }
    // Error descriptions are string literals in the linked SDK.
    unsafe { CStr::from_ptr(text) }
        .to_str()
        .unwrap_or("Unknown native error")
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Recovery {
    Retry,
    Stop,
    Continue,
}

pub fn recovery(code: i32) -> Recovery {
    match unsafe { network_error_action(code) } {
        0 => Recovery::Retry,
        2 => Recovery::Continue,
        _ => Recovery::Stop,
    }
}

#[derive(Clone, Debug, Eq, PartialEq)]
pub struct Diagnostic {
    pub code: i32,
    pub message: String,
    pub file: String,
    pub line: i32,
    pub function: String,
}

/// Copy pending diagnostics for the calling thread, newest first.
pub fn pending() -> Vec<Diagnostic> {
    let mut errors = Vec::new();
    unsafe { asciichat_rust_v1_errors(record, ptr::from_mut(&mut errors).cast()) };
    errors
}

/// Dismiss the newest pending diagnostic on the calling thread.
pub fn dismiss() {
    unsafe { errno_clear() };
}

unsafe extern "C" fn record(
    code: i32,
    message: *const c_char,
    file: *const c_char,
    line: i32,
    function: *const c_char,
    context: *mut c_void,
) {
    let errors = unsafe { &mut *context.cast::<Vec<Diagnostic>>() };
    let text = |pointer: *const c_char| {
        if pointer.is_null() {
            return String::new();
        }
        unsafe { CStr::from_ptr(pointer) }
            .to_string_lossy()
            .into_owned()
    };
    errors.push(Diagnostic {
        code,
        message: text(message),
        file: text(file),
        line,
        function: text(function),
    });
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn reads_and_dismisses_a_native_packet_error() {
        assert!(crate::protocol::Packet::parse(&[0]).is_err());
        let errors = pending();
        assert!(!errors[0].message.is_empty());
        assert!(!description(errors[0].code).is_empty());
        dismiss();
        assert!(pending().len() < errors.len());
    }
}
