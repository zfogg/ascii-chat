//! ACIP security for applications that supply their own transport.

use std::{
    ffi::{CStr, c_char},
    ptr::{self, NonNull},
    slice,
};

use crate::{
    Error, check,
    client::{QuicRecords, Transport},
    protocol::Packet,
};

enum NativePeer {}

unsafe extern "C" {
    fn browser_session_create(
        server: bool,
        encryption: i32,
        password: *const c_char,
        identity: *const u8,
        expected_key: *const u8,
    ) -> *mut NativePeer;
    fn browser_session_destroy(peer: *mut NativePeer);
    fn browser_session_set_connected(peer: *mut NativePeer, connected: bool);
    fn browser_session_start(peer: *mut NativePeer) -> i32;
    fn browser_session_ready(peer: *mut NativePeer) -> bool;
    fn browser_session_send(peer: *mut NativePeer, data: *const u8, length: usize) -> i32;
    fn browser_session_receive(peer: *mut NativePeer, data: *const u8, length: usize) -> i32;
    fn browser_session_queued_bytes(peer: *const NativePeer) -> usize;
    fn browser_session_writable(peer: *const NativePeer, bytes: usize) -> bool;
    fn browser_session_output_data(peer: *mut NativePeer) -> *const u8;
    fn browser_session_output_size(peer: *mut NativePeer) -> usize;
    fn browser_session_output_pop(peer: *mut NativePeer);
    fn browser_session_received_data(peer: *mut NativePeer) -> *const u8;
    fn browser_session_received_size(peer: *mut NativePeer) -> usize;
    fn browser_session_tick(peer: *mut NativePeer) -> i32;
    fn browser_session_quic_begin(peer: *mut NativePeer) -> i32;
    fn browser_session_transport(peer: *mut NativePeer) -> *mut Transport;
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Role {
    Client,
    Server,
}

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
#[repr(i32)]
pub enum Encryption {
    /// Defer to the native policy for a transport that already provides TLS.
    #[default]
    Auto = -1,
    Disabled = 0,
    Required = 1,
}

#[derive(Clone, Copy, Default)]
pub struct SecurityOptions<'a> {
    pub encryption: Encryption,
    pub password: Option<&'a CStr>,
    /// Local Ed25519 secret key in seed-plus-public-key format.
    pub identity: Option<&'a [u8; 64]>,
    /// Expected remote Ed25519 public key.
    pub expected_key: Option<&'a [u8; 32]>,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
#[repr(u32)]
pub enum Flow {
    Control = 0,
    Audio = 1,
    Visual = 2,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
#[repr(u32)]
pub enum Delivery {
    Reliable = 0,
    Datagram = 1,
}

/// The bytes of one sealed or opened record and its sequence number.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct Record<'a> {
    pub bytes: &'a [u8],
    pub sequence: u64,
}

/// Handshake, packet protection, and rekeying for one caller-owned connection.
pub struct SecurePeer {
    handle: NonNull<NativePeer>,
    transport: NonNull<Transport>,
}

impl SecurePeer {
    pub fn new(role: Role, options: SecurityOptions<'_>) -> Result<Self, Error> {
        let handle = unsafe {
            browser_session_create(
                role == Role::Server,
                options.encryption as i32,
                options.password.map_or(ptr::null(), CStr::as_ptr),
                options.identity.map_or(ptr::null(), |key| key.as_ptr()),
                options.expected_key.map_or(ptr::null(), |key| key.as_ptr()),
            )
        };
        let handle = NonNull::new(handle).ok_or(Error::Native {
            operation: "peer security creation",
            code: -1,
        })?;
        // A successfully initialized peer owns this adapter until destroyed.
        let transport = unsafe { browser_session_transport(handle.as_ptr()) };
        let transport = NonNull::new(transport).expect("native peer must own a transport");
        Ok(Self { handle, transport })
    }

    /// Report the caller-owned transport's connectivity.
    pub fn set_connected(&mut self, connected: bool) {
        unsafe { browser_session_set_connected(self.handle.as_ptr(), connected) };
    }

    /// Start handshake after the application's transport is connected.
    pub fn start(&mut self) -> Result<(), Error> {
        check("peer handshake start", unsafe {
            browser_session_start(self.handle.as_ptr())
        })
    }

    pub fn is_ready(&self) -> bool {
        unsafe { browser_session_ready(self.handle.as_ptr()) }
    }

    pub fn queued_bytes(&self) -> usize {
        unsafe { browser_session_queued_bytes(self.handle.as_ptr()) }
    }

    pub fn is_writable(&self, additional_bytes: usize) -> bool {
        unsafe { browser_session_writable(self.handle.as_ptr(), additional_bytes) }
    }

    /// Queue a complete, validated plaintext ACIP packet.
    pub fn send(&mut self, packet: &[u8]) -> Result<(), Error> {
        Packet::parse(packet)?;
        check("peer send", unsafe {
            browser_session_send(self.handle.as_ptr(), packet.as_ptr(), packet.len())
        })
    }

    /// Process a frame from the underlying transport. Handshake and rekey
    /// traffic can produce output and return no application packet.
    pub fn receive(&mut self, wire: &[u8]) -> Result<Option<Packet<'_>>, Error> {
        check("peer receive", unsafe {
            browser_session_receive(self.handle.as_ptr(), wire.as_ptr(), wire.len())
        })?;
        let data = unsafe { browser_session_received_data(self.handle.as_ptr()) };
        let length = unsafe { browser_session_received_size(self.handle.as_ptr()) };
        if data.is_null() || length == 0 {
            return Ok(None);
        }
        Packet::parse(unsafe { slice::from_raw_parts(data, length) }).map(Some)
    }

    /// Peek at the next frame to send. Call [Self::pop_output] after sending it.
    pub fn output(&self) -> Option<&[u8]> {
        let data = unsafe { browser_session_output_data(self.handle.as_ptr()) };
        if data.is_null() {
            return None;
        }
        let length = unsafe { browser_session_output_size(self.handle.as_ptr()) };
        Some(unsafe { slice::from_raw_parts(data, length) })
    }

    pub fn pop_output(&mut self) {
        unsafe { browser_session_output_pop(self.handle.as_ptr()) };
    }

    pub fn tick(&mut self) -> Result<(), Error> {
        check("peer rekey tick", unsafe {
            browser_session_tick(self.handle.as_ptr())
        })
    }

    pub fn begin_quic_handshake(&mut self) -> Result<(), Error> {
        check("peer QUIC handshake", unsafe {
            browser_session_quic_begin(self.handle.as_ptr())
        })
    }

    pub fn quic_records(&mut self) -> QuicRecords<'_> {
        QuicRecords(&mut self.transport)
    }
}

impl Drop for SecurePeer {
    fn drop(&mut self) {
        unsafe { browser_session_destroy(self.handle.as_ptr()) };
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::protocol::PacketType;

    fn transfer(from: &mut SecurePeer, to: &mut SecurePeer) -> Result<(), Error> {
        while let Some(packet) = from.output() {
            to.receive(packet)?;
            from.pop_output();
        }
        Ok(())
    }

    #[test]
    fn two_peers_handshake_and_exchange_an_encrypted_packet() {
        let options = SecurityOptions {
            encryption: Encryption::Required,
            ..SecurityOptions::default()
        };
        let mut client = SecurePeer::new(Role::Client, options).unwrap();
        let mut server = SecurePeer::new(Role::Server, options).unwrap();
        for peer in [&mut client, &mut server] {
            peer.set_connected(true);
            peer.start().unwrap();
            assert!(!peer.is_ready());
        }
        for _ in 0..20 {
            transfer(&mut client, &mut server).unwrap();
            transfer(&mut server, &mut client).unwrap();
            if client.is_ready() && server.is_ready() {
                break;
            }
        }
        assert!(client.is_ready() && server.is_ready());

        let ping = Packet::encode(PacketType::PING, 0, &[]).unwrap();
        client.send(&ping).unwrap();
        let wire = client.output().unwrap();
        assert_ne!(wire, ping);
        let received = server.receive(wire).unwrap().unwrap();
        assert_eq!(received, Packet::parse(&ping).unwrap());
        client.pop_output();
        assert_eq!(client.queued_bytes(), 0);
    }
}
