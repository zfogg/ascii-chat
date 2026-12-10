//! Receive an ASCII video frame through the native discovery protocol.

pub mod handoff;
pub mod signaling;

use std::{
    borrow::Cow,
    ffi::{CString, c_char, c_void},
    ptr, slice,
    sync::{Mutex, OnceLock},
    time::Duration,
};

use crate::{Error, RgbFrame, check};

/// Default native TCP port for the discovery service.
pub use crate::catalog::DEFAULT_ACDS_PORT;

static DISCOVERY: Mutex<()> = Mutex::new(());
static INIT: OnceLock<i32> = OnceLock::new();

pub(crate) fn initialize_native() -> Result<(), Error> {
    check(
        "native initialization",
        *INIT.get_or_init(|| unsafe { asciichat_rust_v1_discovery_init() }),
    )
}

type FrameCallback = unsafe extern "C" fn(*const u8, usize, u32, u32, *mut c_void);

unsafe extern "C" {
    fn asciichat_rust_v1_discovery_init() -> i32;
    fn asciichat_rust_v1_discovery_snapshot(
        service_url: *const c_char,
        service_host: *const c_char,
        service_port: u16,
        session_name: *const c_char,
        password: *const c_char,
        direct_tcp: bool,
        columns: u16,
        rows: u16,
        timeout_ns: u64,
        pixels: *const u8,
        width: u32,
        height: u32,
        callback: FrameCallback,
        context: *mut c_void,
    ) -> i32;
}

/// Address of a discovery service (ACDS).
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Endpoint<'a> {
    Tcp { host: &'a str, port: u16 },
    WebSocket { url: &'a str },
}

/// Route from the joining participant to the session host.
#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub enum MediaRoute {
    #[default]
    Auto,
    DirectTcp,
}

/// Join parameters and requested viewport for a one-frame capture.
#[derive(Clone, Copy)]
pub struct SnapshotOptions<'a> {
    pub endpoint: Endpoint<'a>,
    pub media_route: MediaRoute,
    pub session: &'a str,
    pub password: Option<&'a str>,
    pub columns: u16,
    pub rows: u16,
    pub timeout: Duration,
}

/// A validated server-rendered terminal frame.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct Snapshot {
    pub columns: u32,
    pub rows: u32,
    pub text: String,
}

/// Join a call, upload the supplied camera image, and receive one composited
/// ASCII frame.
///
/// The native implementation requires encrypted media, using ACIP over TCP
/// and DTLS over WebRTC. Captures are serialized because discovery uses the shared
/// native SDK runtime.
pub fn snapshot(options: SnapshotOptions<'_>, camera: RgbFrame<'_>) -> Result<Snapshot, Error> {
    let timeout = options
        .timeout
        .as_nanos()
        .try_into()
        .map_err(|_| Error::InvalidDiscovery)?;
    if options.columns == 0 || options.rows == 0 || timeout == 0 {
        return Err(Error::InvalidDiscovery);
    }
    let session = nonempty_c_string(options.session)?;
    let password = options.password.map(nonempty_c_string).transpose()?;
    let (service, websocket, port) = match options.endpoint {
        Endpoint::Tcp { host, port } if port != 0 => (nonempty_c_string(host)?, false, port),
        Endpoint::WebSocket { url }
            if url
                .strip_prefix("wss://")
                .or_else(|| url.strip_prefix("ws://"))
                .is_some_and(|address| !address.is_empty()) =>
        {
            (nonempty_c_string(url)?, true, 0)
        }
        _ => return Err(Error::InvalidDiscovery),
    };
    let (url, host) = if websocket {
        (service.as_ptr(), ptr::null())
    } else {
        (ptr::null(), service.as_ptr())
    };
    let camera_bytes = packed(camera);
    let mut frame: Option<Result<Snapshot, Error>> = None;
    let _discovery = DISCOVERY.lock().map_err(|_| Error::InvalidDiscovery)?;
    initialize_native()?;
    // Native callbacks finish before the call returns. The strings, camera,
    // and output storage all outlive the call.
    check("discovery snapshot", unsafe {
        asciichat_rust_v1_discovery_snapshot(
            url,
            host,
            port,
            session.as_ptr(),
            password
                .as_ref()
                .map_or(ptr::null(), |value| value.as_ptr()),
            options.media_route == MediaRoute::DirectTcp,
            options.columns,
            options.rows,
            timeout,
            camera_bytes.as_ptr(),
            camera.width(),
            camera.height(),
            capture_frame,
            ptr::from_mut(&mut frame).cast(),
        )
    })?;
    frame.ok_or(Error::InvalidDiscovery)?
}

fn nonempty_c_string(value: &str) -> Result<CString, Error> {
    if value.is_empty() {
        return Err(Error::InvalidDiscovery);
    }
    CString::new(value).map_err(|_| Error::InvalidDiscovery)
}

pub(crate) fn packed(camera: RgbFrame<'_>) -> Cow<'_, [u8]> {
    let row_bytes = camera.width() as usize * 3;
    if row_bytes == camera.stride() {
        return Cow::Borrowed(&camera.pixels()[..row_bytes * camera.height() as usize]);
    }
    let mut output = Vec::with_capacity(row_bytes * camera.height() as usize);
    for row in 0..camera.height() as usize {
        let start = row * camera.stride();
        output.extend_from_slice(&camera.pixels()[start..start + row_bytes]);
    }
    Cow::Owned(output)
}

unsafe extern "C" fn capture_frame(
    text: *const u8,
    length: usize,
    columns: u32,
    rows: u32,
    context: *mut c_void,
) {
    // The native callback holds the validated input until we make our copy.
    let output = unsafe { &mut *context.cast::<Option<Result<Snapshot, Error>>>() };
    let text = unsafe { slice::from_raw_parts(text, length) };
    *output = Some(
        std::str::from_utf8(text)
            .map(|text| Snapshot {
                columns,
                rows,
                text: text.to_owned(),
            })
            .map_err(Error::InvalidText),
    );
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn camera_input_uses_packed_rgb_rows() {
        let data = [1, 2, 3, 0, 0, 4, 5, 6];
        let camera = RgbFrame::with_stride(&data, 1, 2, 5).unwrap();
        assert_eq!(packed(camera).as_ref(), &[1, 2, 3, 4, 5, 6]);
        assert!(matches!(
            packed(RgbFrame::new(&data, 1, 2).unwrap()),
            Cow::Borrowed(_)
        ));
    }
}
