//! Render and mix a multi-participant session using caller-owned connections.

use std::{collections::BTreeMap, num::NonZeroU32, ptr::NonNull};

use crate::{
    Error, RgbFrame, check,
    client::{self, ConnectionState, Output, Transport},
    discovery::{initialize_native, packed},
    protocol::Packet,
};

enum NativeHost {}

unsafe extern "C" {
    fn asciichat_rust_v1_host_new(capacity: i32) -> *mut NativeHost;
    fn asciichat_rust_v1_host_add_remote(host: *mut NativeHost, transport: *mut Transport) -> u32;
    fn asciichat_rust_v1_host_set_local(host: *mut NativeHost, client: u32) -> i32;
    fn asciichat_rust_v1_host_viewport(
        host: *mut NativeHost,
        client: u32,
        columns: u16,
        rows: u16,
    ) -> i32;
    fn asciichat_rust_v1_host_inject_rgb(
        host: *mut NativeHost,
        client: u32,
        pixels: *const u8,
        width: i32,
        height: i32,
    ) -> i32;
    fn session_host_add_memory_participant(host: *mut NativeHost) -> u32;
    fn session_host_destroy(host: *mut NativeHost) -> i32;
    fn session_host_remove_client(host: *mut NativeHost, client: u32) -> i32;
    fn session_host_set_video_decode_capabilities(host: *mut NativeHost, capabilities: u32);
    fn session_host_render_video(host: *mut NativeHost) -> i32;
    fn session_host_render_audio(host: *mut NativeHost) -> i32;
    fn session_host_receive_packet(
        host: *mut NativeHost,
        client: u32,
        kind: i32,
        payload: *const u8,
        len: usize,
    ) -> i32;
    fn session_host_inject_audio(
        host: *mut NativeHost,
        client: u32,
        samples: *const f32,
        len: usize,
    ) -> i32;
}

#[derive(Clone, Copy, Debug, Eq, Ord, PartialEq, PartialOrd)]
pub struct ClientId(NonZeroU32);

impl ClientId {
    pub fn get(self) -> u32 {
        self.0.get()
    }
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
#[repr(u8)]
pub enum VideoCodec {
    Raw = crate::catalog::VIDEO_CODEC_RGBA,
    H265 = crate::catalog::VIDEO_CODEC_H265,
    Jpeg = crate::catalog::VIDEO_CODEC_JPEG,
    H264 = crate::catalog::VIDEO_CODEC_H264,
}

/// A manually driven host. The caller handles authenticated transport I/O
/// and decides when to render video or mix audio.
pub struct SessionHost {
    handle: NonNull<NativeHost>,
    transports: BTreeMap<ClientId, NonNull<Transport>>,
}

impl SessionHost {
    pub fn new(capacity: u16) -> Result<Self, Error> {
        if !(1..=128).contains(&capacity) {
            return Err(Error::InvalidOptions);
        }
        initialize_native()?;
        let host = unsafe { asciichat_rust_v1_host_new(i32::from(capacity)) };
        Ok(Self {
            handle: NonNull::new(host).ok_or(Error::InvalidOptions)?,
            transports: BTreeMap::new(),
        })
    }

    pub fn set_video_codecs(&mut self, codecs: &[VideoCodec]) {
        let mask = codecs
            .iter()
            .fold(0, |mask, codec| mask | (1 << *codec as u8));
        unsafe { session_host_set_video_decode_capabilities(self.handle.as_ptr(), mask) };
    }

    /// Register a connection whose packets are driven by the application.
    pub fn add_remote(&mut self) -> Result<ClientId, Error> {
        let transport = NonNull::new(unsafe { client::browser_transport_create() })
            .ok_or(Error::InvalidOptions)?;
        unsafe {
            client::browser_transport_set_state(
                transport.as_ptr(),
                ConnectionState::Connected as i32,
            )
        };
        let id =
            unsafe { asciichat_rust_v1_host_add_remote(self.handle.as_ptr(), transport.as_ptr()) };
        let Some(id) = NonZeroU32::new(id).map(ClientId) else {
            unsafe { client::browser_transport_destroy(transport.as_ptr()) };
            return Err(Error::InvalidOptions);
        };
        self.transports.insert(id, transport);
        Ok(id)
    }

    /// Register a local source that submits decoded RGB and audio samples.
    pub fn add_local(&mut self) -> Result<ClientId, Error> {
        let id = unsafe { session_host_add_memory_participant(self.handle.as_ptr()) };
        NonZeroU32::new(id)
            .map(ClientId)
            .ok_or(Error::InvalidOptions)
    }

    pub fn set_local_output(&mut self, id: Option<ClientId>) -> Result<(), Error> {
        check("host local output", unsafe {
            asciichat_rust_v1_host_set_local(self.handle.as_ptr(), id.map_or(0, ClientId::get))
        })
    }

    /// Advertise a remote viewport using native terminal capability defaults.
    /// Remote clients can also send their own capabilities packet.
    pub fn set_viewport(&mut self, id: ClientId, columns: u16, rows: u16) -> Result<(), Error> {
        if columns == 0 || rows == 0 {
            return Err(Error::InvalidOptions);
        }
        check("host viewport", unsafe {
            asciichat_rust_v1_host_viewport(self.handle.as_ptr(), id.get(), columns, rows)
        })
    }

    pub fn remove(&mut self, id: ClientId) -> Result<(), Error> {
        check("host client removal", unsafe {
            session_host_remove_client(self.handle.as_ptr(), id.get())
        })?;
        if let Some(transport) = self.transports.remove(&id) {
            unsafe { client::browser_transport_destroy(transport.as_ptr()) };
        }
        Ok(())
    }

    /// Submit a validated application packet from an already negotiated peer.
    pub fn receive(&mut self, id: ClientId, packet: Packet<'_>) -> Result<(), Error> {
        check("host packet receive", unsafe {
            session_host_receive_packet(
                self.handle.as_ptr(),
                id.get(),
                i32::from(packet.kind.0),
                packet.payload.as_ptr(),
                packet.payload.len(),
            )
        })
    }

    pub fn submit_video(&mut self, id: ClientId, frame: RgbFrame<'_>) -> Result<(), Error> {
        let pixels = packed(frame);
        check("host video submission", unsafe {
            asciichat_rust_v1_host_inject_rgb(
                self.handle.as_ptr(),
                id.get(),
                pixels.as_ptr(),
                frame.width() as i32,
                frame.height() as i32,
            )
        })
    }

    /// Submit 48 kHz interleaved stereo PCM from a local source.
    pub fn submit_audio(&mut self, id: ClientId, samples: &[f32]) -> Result<(), Error> {
        if samples.is_empty() || !samples.len().is_multiple_of(2) {
            return Err(Error::InvalidAudio);
        }
        check("host audio submission", unsafe {
            session_host_inject_audio(
                self.handle.as_ptr(),
                id.get(),
                samples.as_ptr(),
                samples.len(),
            )
        })
    }

    pub fn render_video(&mut self) -> Result<(), Error> {
        check("host video render", unsafe {
            session_host_render_video(self.handle.as_ptr())
        })
    }

    pub fn render_audio(&mut self) -> Result<(), Error> {
        check("host audio render", unsafe {
            session_host_render_audio(self.handle.as_ptr())
        })
    }

    pub fn output(&self, id: ClientId) -> Option<Output<'_>> {
        client::transport_output(self.transports.get(&id)?)
    }

    pub fn pop_output(&mut self, id: ClientId) {
        if let Some(transport) = self.transports.get(&id) {
            unsafe { client::browser_transport_output_pop(transport.as_ptr()) };
        }
    }
}

impl Drop for SessionHost {
    fn drop(&mut self) {
        // The host borrows remote transports, so destroy it first.
        if unsafe { session_host_destroy(self.handle.as_ptr()) } == 0 {
            for transport in self.transports.values() {
                unsafe { client::browser_transport_destroy(transport.as_ptr()) };
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn renders_a_local_source_for_a_remote_viewer() {
        let mut host = SessionHost::new(2).unwrap();
        let local = host.add_local().unwrap();
        let remote = host.add_remote().unwrap();
        assert!(host.output(remote).is_some());
        host.pop_output(remote);
        host.set_viewport(remote, 80, 24).unwrap();
        host.set_local_output(Some(remote)).unwrap();
        let pixels = [127; 64 * 48 * 3];
        host.submit_video(local, RgbFrame::new(&pixels, 64, 48).unwrap())
            .unwrap();
        host.render_video().unwrap();
        let mut ascii_frame = false;
        while let Some(output) = host.output(remote) {
            ascii_frame |= Packet::parse(output.wire).unwrap().kind
                == crate::protocol::PacketType::ASCII_FRAME;
            host.pop_output(remote);
        }
        assert!(ascii_frame);
        host.remove(remote).unwrap();
        assert!(host.output(remote).is_none());
    }
}
