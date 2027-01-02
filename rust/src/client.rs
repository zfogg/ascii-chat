//! Connection state for an ACIP client with a caller-owned transport.

use std::{
    borrow::Cow,
    ffi::{CStr, CString, c_char},
    ptr::{self, NonNull},
    slice,
};

use crate::{
    Error, check,
    discovery::initialize_native,
    peer::{Delivery, Flow, SecurityOptions},
    protocol::{FrameEncoding, FrameMetadata, Packet, PacketType, decode_frame_with},
};

pub(crate) enum Transport {}

#[derive(Default)]
#[repr(C)]
struct NativePacket {
    kind: u16,
    client_id: u32,
    checksum: u32,
    length: usize,
    encrypted: bool,
    handshake: bool,
    consumed: bool,
}

unsafe extern "C" {
    pub(crate) fn browser_transport_create() -> *mut Transport;
    pub(crate) fn browser_transport_destroy(transport: *mut Transport);
    pub(crate) fn browser_transport_set_state(transport: *mut Transport, state: i32);
    fn browser_transport_state(transport: *const Transport) -> i32;
    fn browser_transport_set_capabilities(transport: *mut Transport, datagrams: bool, max: usize);
    fn browser_transport_output_data(transport: *const Transport) -> *const u8;
    fn browser_transport_output_size(transport: *const Transport) -> usize;
    fn browser_transport_output_traffic(transport: *const Transport) -> u32;
    fn browser_transport_output_delivery(transport: *const Transport) -> u32;
    fn browser_transport_queued_bytes(transport: *const Transport) -> usize;
    fn browser_transport_accepted_packets(transport: *const Transport) -> u64;
    fn browser_transport_dropped_packets(transport: *const Transport) -> u64;
    fn browser_transport_dropped_bytes(transport: *const Transport) -> u64;
    fn browser_transport_writable(transport: *const Transport, additional: usize) -> bool;
    fn browser_transport_security_init(transport: *mut Transport) -> i32;
    fn browser_transport_security_tick(transport: *mut Transport) -> i32;
    fn browser_transport_security_epoch(transport: *mut Transport) -> f64;
    fn browser_transport_security_output(
        transport: *mut Transport,
        output: *mut u8,
        capacity: usize,
        written: &mut usize,
        flow: &mut u32,
    ) -> i32;
    fn browser_transport_security_packet(
        transport: *mut Transport,
        seal: bool,
        channel: u32,
        delivery: u32,
        packet: *const u8,
        length: usize,
        output: *mut u8,
        capacity: usize,
        written: &mut usize,
        sequence: &mut u64,
    ) -> i32;
    pub(crate) fn browser_transport_output_pop(transport: *mut Transport);
    fn browser_client_init(transport: *mut Transport) -> i32;
    fn browser_client_cleanup(transport: *mut Transport);
    fn browser_client_ready(transport: *mut Transport) -> bool;
    fn browser_client_set_server_address(
        transport: *mut Transport,
        host: *const c_char,
        port: i32,
    ) -> i32;
    fn browser_client_configure_crypto_options(
        transport: *mut Transport,
        password: *const c_char,
        secret: *const u8,
        expected: *const u8,
    ) -> i32;
    fn browser_client_resolve_crypto_policy(
        transport: *mut Transport,
        secure: bool,
        encryption: i32,
    ) -> i32;
    fn browser_client_generate_keypair(transport: *mut Transport) -> i32;
    fn browser_client_public_key_bytes(transport: *mut Transport) -> *const [u8; 32];
    fn browser_client_handshake_begin(transport: *mut Transport) -> i32;
    fn browser_client_acds_handshake_begin(transport: *mut Transport, mode: u8) -> i32;
    fn browser_client_reset_handshake(transport: *mut Transport);
    fn browser_client_encrypt_packet(
        transport: *mut Transport,
        input: *const u8,
        length: usize,
        output: *mut u8,
        capacity: usize,
        written: &mut usize,
    ) -> i32;
    fn browser_client_decrypt_packet(
        transport: *mut Transport,
        input: *const u8,
        length: usize,
        output: *mut u8,
        capacity: usize,
        written: &mut usize,
    ) -> i32;
    fn browser_client_send_packet(
        transport: *mut Transport,
        kind: u32,
        client: u32,
        encrypt: bool,
        input: *const u8,
        input_length: usize,
        output: *mut u8,
        capacity: usize,
        written: &mut usize,
    ) -> i32;
    fn asciichat_rust_v1_client_receive(
        transport: *mut Transport,
        discovery: bool,
        wire: *const u8,
        length: usize,
        payload: *mut u8,
        capacity: usize,
        result: &mut NativePacket,
    ) -> i32;
    fn browser_client_settings_receive(
        transport: *mut Transport,
        data: *const u8,
        len: usize,
    ) -> i32;
    fn browser_client_settings_values(transport: *mut Transport) -> *mut c_char;
    fn browser_client_validate_frame(
        transport: *mut Transport,
        text: *const u8,
        size: usize,
        columns: u32,
        rows: u32,
        checksum: u32,
        flags: u32,
        contract: *const u8,
        contract_size: usize,
    ) -> i32;
    fn asciichat_rust_v1_text_free(text: *mut c_char);
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Protocol {
    Session,
    Discovery,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
#[repr(i32)]
pub enum ConnectionState {
    Disconnected = 0,
    Connecting = 1,
    Handshake = 2,
    Connected = 3,
    Failed = 4,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct Output<'a> {
    pub wire: &'a [u8],
    pub flow: Flow,
    pub delivery: Delivery,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct TransportStats {
    pub queued_bytes: usize,
    pub accepted_packets: u64,
    pub dropped_packets: u64,
    pub dropped_bytes: u64,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Incoming<'a> {
    Handshake,
    SecurityControl,
    Message { packet: Packet<'a>, encrypted: bool },
}

/// Client-side protocol state and outgoing transport queue.
pub struct ClientSession {
    transport: NonNull<Transport>,
    protocol: Protocol,
}

impl ClientSession {
    pub fn new(protocol: Protocol) -> Result<Self, Error> {
        initialize_native()?;
        let transport =
            NonNull::new(unsafe { browser_transport_create() }).ok_or(Error::Native {
                operation: "client transport creation",
                code: -1,
            })?;
        let client = Self {
            transport,
            protocol,
        };
        check("client initialization", unsafe {
            browser_client_init(transport.as_ptr())
        })?;
        Ok(client)
    }

    pub fn state(&self) -> ConnectionState {
        match unsafe { browser_transport_state(self.transport.as_ptr()) } {
            0 => ConnectionState::Disconnected,
            1 => ConnectionState::Connecting,
            2 => ConnectionState::Handshake,
            3 => ConnectionState::Connected,
            _ => ConnectionState::Failed,
        }
    }

    pub fn set_state(&mut self, state: ConnectionState) {
        unsafe { browser_transport_set_state(self.transport.as_ptr(), state as i32) };
    }

    pub fn set_datagram_limit(&mut self, size: Option<usize>) {
        unsafe {
            browser_transport_set_capabilities(
                self.transport.as_ptr(),
                size.is_some(),
                size.unwrap_or_default(),
            )
        };
    }

    /// Identify the remote endpoint used by native host identity verification.
    pub fn set_server(&mut self, host: &str, port: u16) -> Result<(), Error> {
        if host.is_empty() || port == 0 {
            return Err(Error::InvalidDiscovery);
        }
        let host = CString::new(host).map_err(|_| Error::InvalidDiscovery)?;
        check("client server address", unsafe {
            browser_client_set_server_address(
                self.transport.as_ptr(),
                host.as_ptr(),
                i32::from(port),
            )
        })
    }

    /// Start negotiation. Set `transport_secured` for TLS or an equivalent
    /// authenticated encrypted transport.
    pub fn begin(
        &mut self,
        security: SecurityOptions<'_>,
        transport_secured: bool,
    ) -> Result<(), Error> {
        let handle = self.transport.as_ptr();
        check("client security configuration", unsafe {
            browser_client_configure_crypto_options(
                handle,
                security.password.map_or(ptr::null(), CStr::as_ptr),
                security.identity.map_or(ptr::null(), |key| key.as_ptr()),
                security
                    .expected_key
                    .map_or(ptr::null(), |key| key.as_ptr()),
            )
        })?;
        let mode = unsafe {
            browser_client_resolve_crypto_policy(
                handle,
                transport_secured,
                security.encryption as i32,
            )
        };
        let mode = u8::try_from(mode).map_err(|_| Error::Native {
            operation: "client crypto policy",
            code: mode,
        })?;
        check("client key exchange", unsafe {
            browser_client_generate_keypair(handle)
        })?;
        check("client handshake start", unsafe {
            match self.protocol {
                Protocol::Session => browser_client_handshake_begin(handle),
                Protocol::Discovery => browser_client_acds_handshake_begin(handle, mode),
            }
        })
    }

    pub fn is_ready(&self) -> bool {
        unsafe { browser_client_ready(self.transport.as_ptr()) }
    }

    pub fn stats(&self) -> TransportStats {
        let transport = self.transport.as_ptr();
        unsafe {
            TransportStats {
                queued_bytes: browser_transport_queued_bytes(transport),
                accepted_packets: browser_transport_accepted_packets(transport),
                dropped_packets: browser_transport_dropped_packets(transport),
                dropped_bytes: browser_transport_dropped_bytes(transport),
            }
        }
    }

    pub fn is_writable(&self, additional_bytes: usize) -> bool {
        unsafe { browser_transport_writable(self.transport.as_ptr(), additional_bytes) }
    }

    pub fn public_key(&self) -> Option<[u8; 32]> {
        let key = unsafe { browser_client_public_key_bytes(self.transport.as_ptr()) };
        unsafe { key.as_ref() }.copied()
    }

    pub fn reset(&mut self) {
        unsafe { browser_client_reset_handshake(self.transport.as_ptr()) };
    }

    /// Apply the established session's encryption to an existing wire packet.
    pub fn seal_packet<'a>(
        &mut self,
        packet: &[u8],
        output: &'a mut [u8],
    ) -> Result<&'a [u8], Error> {
        Packet::parse(packet)?;
        self.crypt_packet(true, packet, output)
    }

    /// Open an encrypted wire packet without dispatching it.
    pub fn open_packet<'a>(
        &mut self,
        packet: &[u8],
        output: &'a mut [u8],
    ) -> Result<&'a [u8], Error> {
        self.crypt_packet(false, packet, output)
    }

    fn crypt_packet<'a>(
        &mut self,
        seal: bool,
        packet: &[u8],
        output: &'a mut [u8],
    ) -> Result<&'a [u8], Error> {
        let crypt = if seal {
            browser_client_encrypt_packet
        } else {
            browser_client_decrypt_packet
        };
        let mut written = 0;
        check("client packet protection", unsafe {
            crypt(
                self.transport.as_ptr(),
                packet.as_ptr(),
                packet.len(),
                output.as_mut_ptr(),
                output.len(),
                &mut written,
            )
        })?;
        output.get(..written).ok_or(Error::InvalidOptions)
    }

    /// Encode a packet directly into the caller's wire buffer.
    pub fn encode<'a>(
        &mut self,
        kind: PacketType,
        client_id: u32,
        encrypted: bool,
        payload: &[u8],
        wire: &'a mut [u8],
    ) -> Result<&'a [u8], Error> {
        if encrypted && self.output().is_some() {
            return Err(Error::InvalidOptions);
        }
        let mut written = 0;
        check("client packet encode", unsafe {
            browser_client_send_packet(
                self.transport.as_ptr(),
                u32::from(kind.0),
                client_id,
                encrypted,
                payload.as_ptr(),
                payload.len(),
                wire.as_mut_ptr(),
                wire.len(),
                &mut written,
            )
        })?;
        wire.get(..written).ok_or(Error::InvalidOptions)
    }

    pub fn receive<'a>(
        &mut self,
        wire: &[u8],
        payload: &'a mut [u8],
    ) -> Result<Incoming<'a>, Error> {
        let mut native = NativePacket::default();
        check("client packet receive", unsafe {
            asciichat_rust_v1_client_receive(
                self.transport.as_ptr(),
                self.protocol == Protocol::Discovery,
                wire.as_ptr(),
                wire.len(),
                payload.as_mut_ptr(),
                payload.len(),
                &mut native,
            )
        })?;
        if native.handshake {
            return Ok(Incoming::Handshake);
        }
        if native.consumed {
            return Ok(Incoming::SecurityControl);
        }
        Ok(Incoming::Message {
            packet: Packet {
                kind: PacketType(native.kind),
                client_id: native.client_id,
                checksum: native.checksum,
                payload: payload.get(..native.length).ok_or(Error::InvalidOptions)?,
            },
            encrypted: native.encrypted,
        })
    }

    /// Borrow the next outgoing handshake or control packet.
    pub fn output(&self) -> Option<Output<'_>> {
        transport_output(&self.transport)
    }

    pub fn pop_output(&mut self) {
        unsafe { browser_transport_output_pop(self.transport.as_ptr()) };
    }

    pub fn acknowledge_render_settings(&mut self, payload: &[u8]) -> Result<(), Error> {
        check("client render settings acknowledgement", unsafe {
            browser_client_settings_receive(
                self.transport.as_ptr(),
                payload.as_ptr(),
                payload.len(),
            )
        })
    }

    /// The acknowledged render settings in the native options JSON format.
    pub fn render_settings_json(&mut self) -> Result<String, Error> {
        let text = unsafe { browser_client_settings_values(self.transport.as_ptr()) };
        let text = NonNull::new(text).ok_or(Error::InvalidOptions)?;
        let result = unsafe { CStr::from_ptr(text.as_ptr()) }
            .to_str()
            .map(str::to_owned);
        unsafe { asciichat_rust_v1_text_free(text.as_ptr()) };
        result.map_err(Error::InvalidText)
    }

    /// Validate a frame against the server's acknowledged render settings.
    pub fn decode_frame<'a>(
        &mut self,
        frame: &'a [u8],
        meta: FrameMetadata<'_>,
    ) -> Result<Cow<'a, str>, Error> {
        let mut flags = 0;
        if meta.contract.is_some() {
            flags |= 0x10;
        }
        if matches!(meta.encoding, FrameEncoding::Compressed { .. }) {
            flags |= 0x02;
        }
        decode_frame_with(frame, meta, |text, contract| {
            check("client frame validation", unsafe {
                browser_client_validate_frame(
                    self.transport.as_ptr(),
                    text.as_ptr(),
                    text.len(),
                    meta.columns,
                    meta.rows,
                    meta.checksum,
                    flags,
                    contract.as_ptr(),
                    contract.len(),
                )
            })
        })
    }

    /// Access the record layer used by a QUIC transport after negotiation.
    pub fn quic_records(&mut self) -> QuicRecords<'_> {
        QuicRecords(&mut self.transport)
    }
}

/// Borrowed QUIC record operations for an established ACIP client.
pub struct QuicRecords<'a>(pub(crate) &'a mut NonNull<Transport>);

impl QuicRecords<'_> {
    pub fn initialize(&mut self) -> Result<(), Error> {
        check("client QUIC record initialization", unsafe {
            browser_transport_security_init(self.0.as_ptr())
        })
    }

    pub fn tick(&mut self) -> Result<(), Error> {
        check("client QUIC rekey tick", unsafe {
            browser_transport_security_tick(self.0.as_ptr())
        })
    }

    pub fn epoch(&self) -> Option<u64> {
        let epoch = unsafe { browser_transport_security_epoch(self.0.as_ptr()) };
        (epoch >= 0.0).then_some(epoch as u64)
    }

    pub fn seal<'a>(
        &mut self,
        flow: Flow,
        delivery: Delivery,
        packet: &[u8],
        output: &'a mut [u8],
    ) -> Result<crate::peer::Record<'a>, Error> {
        self.record(true, flow, delivery, packet, output)
    }

    pub fn open<'a>(
        &mut self,
        flow: Flow,
        delivery: Delivery,
        packet: &[u8],
        output: &'a mut [u8],
    ) -> Result<crate::peer::Record<'a>, Error> {
        self.record(false, flow, delivery, packet, output)
    }

    fn record<'a>(
        &mut self,
        seal: bool,
        flow: Flow,
        delivery: Delivery,
        packet: &[u8],
        output: &'a mut [u8],
    ) -> Result<crate::peer::Record<'a>, Error> {
        let (mut length, mut sequence) = (0, 0);
        check("client QUIC record", unsafe {
            browser_transport_security_packet(
                self.0.as_ptr(),
                seal,
                flow as u32,
                delivery as u32,
                packet.as_ptr(),
                packet.len(),
                output.as_mut_ptr(),
                output.len(),
                &mut length,
                &mut sequence,
            )
        })?;
        let bytes = output.get(..length).ok_or(Error::InvalidOptions)?;
        Ok(crate::peer::Record { bytes, sequence })
    }

    pub fn take_control<'a>(
        &mut self,
        output: &'a mut [u8; 256],
    ) -> Result<Option<(Flow, &'a [u8])>, Error> {
        let (mut length, mut flow) = (0, 0);
        check("client QUIC control", unsafe {
            browser_transport_security_output(
                self.0.as_ptr(),
                output.as_mut_ptr(),
                output.len(),
                &mut length,
                &mut flow,
            )
        })?;
        if length == 0 {
            return Ok(None);
        }
        let flow = match flow {
            0 => Flow::Control,
            1 => Flow::Audio,
            2 => Flow::Visual,
            _ => return Err(Error::InvalidOptions),
        };
        Ok(Some((
            flow,
            output.get(..length).ok_or(Error::InvalidOptions)?,
        )))
    }
}

pub(crate) fn transport_output(transport: &NonNull<Transport>) -> Option<Output<'_>> {
    let handle = transport.as_ptr();
    let data = unsafe { browser_transport_output_data(handle) };
    if data.is_null() {
        return None;
    }
    let length = unsafe { browser_transport_output_size(handle) };
    let flow = match unsafe { browser_transport_output_traffic(handle) } {
        1 => Flow::Audio,
        2 => Flow::Visual,
        _ => Flow::Control,
    };
    let delivery = match unsafe { browser_transport_output_delivery(handle) } {
        1 => Delivery::Datagram,
        _ => Delivery::Reliable,
    };
    Some(Output {
        wire: unsafe { slice::from_raw_parts(data, length) },
        flow,
        delivery,
    })
}

impl Drop for ClientSession {
    fn drop(&mut self) {
        unsafe {
            browser_client_cleanup(self.transport.as_ptr());
            browser_transport_destroy(self.transport.as_ptr());
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::peer::Encryption;

    #[test]
    fn starts_a_handshake_and_queues_a_protocol_version() {
        let mut client = ClientSession::new(Protocol::Session).unwrap();
        assert_eq!(client.state(), ConnectionState::Disconnected);
        client
            .set_server(
                crate::catalog::DEFAULT_ADDRESS,
                crate::catalog::DEFAULT_ACIP_PORT,
            )
            .unwrap();
        client
            .begin(
                SecurityOptions {
                    encryption: Encryption::Required,
                    ..SecurityOptions::default()
                },
                false,
            )
            .unwrap();
        assert_eq!(client.state(), ConnectionState::Handshake);
        assert!(!client.is_ready());
        assert!(client.public_key().is_some());
        let output = client.output().unwrap();
        assert_eq!(
            Packet::parse(output.wire).unwrap().kind,
            PacketType::PROTOCOL_VERSION
        );
        client.pop_output();
        assert!(client.output().is_none());
        client.reset();
        assert!(!client.is_ready());
    }
}
