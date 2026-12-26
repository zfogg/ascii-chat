//! Decoding and validation of server-rendered ACIP video frames.

use std::{
    borrow::Cow,
    ffi::{CStr, c_char, c_void},
};

use crate::{Error, check};

const MAX_FRAME_BYTES: usize = 16 * 1024 * 1024;
const MAX_CONTRACT_BYTES: usize = 275;

unsafe extern "C" {
    fn asciichat_rust_v1_protocol_version(out: &mut [u16; 3]);
    fn acip_packet_type_name(kind: u16) -> *const c_char;
    fn asciichat_rust_v1_packet_capacity(payload_length: usize) -> usize;
    fn asciichat_rust_v1_packet_encode(
        kind: u16,
        client_id: u32,
        payload: *const u8,
        length: usize,
        output: *mut u8,
        capacity: usize,
        written: &mut usize,
    ) -> i32;
    fn asciichat_rust_v1_packet_parse(
        wire: *const u8,
        wire_length: usize,
        kind: &mut u16,
        client_id: &mut u32,
        crc: &mut u32,
        payload_length: &mut usize,
    ) -> i32;
    fn decompress_data_exact(
        input: *const c_void,
        input_length: usize,
        output: *mut c_void,
        decoded_length: usize,
    ) -> i32;
    fn asciichat_crc32_hw(text: *const c_void, length: usize) -> u32;
    fn asciichat_rust_v1_validate_frame(
        text: *const u8,
        length: usize,
        width: u32,
        height: u32,
        checksum: u32,
        contract: *const c_void,
        contract_length: usize,
    ) -> i32;
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct Version {
    pub major: u16,
    pub minor: u16,
    pub patch: u16,
}

pub fn version() -> Version {
    let mut version = [0; 3];
    unsafe { asciichat_rust_v1_protocol_version(&mut version) };
    let [major, minor, patch] = version;
    Version {
        major,
        minor,
        patch,
    }
}

/// An ACIP packet type code. The native codec checks supported wire types.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct PacketType(pub u16);

impl PacketType {
    pub const PROTOCOL_VERSION: Self = Self(1);
    pub const CRYPTO_CLIENT_HELLO: Self = Self(1000);
    pub const CRYPTO_CAPABILITIES: Self = Self(1100);
    pub const CRYPTO_PARAMETERS: Self = Self(1101);
    pub const CRYPTO_KEY_EXCHANGE_INIT: Self = Self(1102);
    pub const CRYPTO_KEY_EXCHANGE_RESP: Self = Self(1103);
    pub const CRYPTO_AUTH_CHALLENGE: Self = Self(1104);
    pub const CRYPTO_AUTH_RESPONSE: Self = Self(1105);
    pub const CRYPTO_AUTH_FAILED: Self = Self(1106);
    pub const CRYPTO_SERVER_AUTH_RESP: Self = Self(1107);
    pub const CRYPTO_HANDSHAKE_COMPLETE: Self = Self(1108);
    pub const CRYPTO_NO_ENCRYPTION: Self = Self(1109);
    pub const QUIC_READY: Self = Self(1110);
    pub const QUIC_KEYFRAME_REQUEST: Self = Self(1111);
    pub const CRYPTO_EPOCH_MARKER: Self = Self(1112);
    pub const CRYPTO_REKEY_NEEDED: Self = Self(1113);
    pub const CRYPTO_EPOCH_ACK: Self = Self(1114);
    pub const ENCRYPTED: Self = Self(1200);
    pub const CRYPTO_REKEY_REQUEST: Self = Self(1201);
    pub const CRYPTO_REKEY_RESPONSE: Self = Self(1202);
    pub const CRYPTO_REKEY_COMPLETE: Self = Self(1203);
    pub const SIZE_MESSAGE: Self = Self(2000);
    pub const AUDIO_MESSAGE: Self = Self(2001);
    pub const TEXT_MESSAGE: Self = Self(2002);
    pub const ERROR_MESSAGE: Self = Self(2003);
    pub const REMOTE_LOG: Self = Self(2004);
    pub const ASCII_FRAME: Self = Self(3000);
    pub const IMAGE_FRAME: Self = Self(3001);
    pub const IMAGE_FRAME_H265: Self = Self(3002);
    pub const IMAGE_FRAME_H264: Self = Self(3003);
    pub const AUDIO_BATCH: Self = Self(4000);
    pub const AUDIO_OPUS_BATCH: Self = Self(4001);
    pub const CLIENT_CAPABILITIES: Self = Self(5000);
    pub const PING: Self = Self(5001);
    pub const PONG: Self = Self(5002);
    pub const CLIENT_JOIN: Self = Self(5003);
    pub const CLIENT_LEAVE: Self = Self(5004);
    pub const STREAM_START: Self = Self(5005);
    pub const STREAM_STOP: Self = Self(5006);
    pub const CLEAR_CONSOLE: Self = Self(5007);
    pub const SERVER_STATE: Self = Self(5008);
    pub const VIDEO_UPLOAD_TARGET: Self = Self(5009);
    pub const RENDER_DIMENSIONS: Self = Self(5010);
    pub const ACIP_SESSION_CREATE: Self = Self(6000);
    pub const ACIP_SESSION_CREATED: Self = Self(6001);
    pub const ACIP_SESSION_LOOKUP: Self = Self(6002);
    pub const ACIP_SESSION_INFO: Self = Self(6003);
    pub const ACIP_SESSION_JOIN: Self = Self(6004);
    pub const ACIP_SESSION_JOINED: Self = Self(6005);
    pub const ACIP_SESSION_LEAVE: Self = Self(6006);
    pub const ACIP_SESSION_END: Self = Self(6007);
    pub const ACIP_SESSION_RECONNECT: Self = Self(6008);
    pub const ACIP_WEBRTC_SDP: Self = Self(6009);
    pub const ACIP_WEBRTC_ICE: Self = Self(6010);
    pub const ACIP_STRING_RESERVE: Self = Self(6020);
    pub const ACIP_STRING_RESERVED: Self = Self(6021);
    pub const ACIP_STRING_RENEW: Self = Self(6022);
    pub const ACIP_STRING_RELEASE: Self = Self(6023);
    pub const ACIP_PARTICIPANT_LIST: Self = Self(6050);
    pub const ACIP_RING_COLLECT: Self = Self(6051);
    pub const ACIP_NETWORK_QUALITY: Self = Self(6060);
    pub const ACIP_HOST_ANNOUNCEMENT: Self = Self(6061);
    pub const ACIP_HOST_DESIGNATED: Self = Self(6062);
    pub const ACIP_SETTINGS_SYNC: Self = Self(6063);
    pub const ACIP_SETTINGS_ACK: Self = Self(6064);
    pub const ACIP_HOST_LOST: Self = Self(6065);
    pub const ACIP_FUTURE_HOST_ELECTED: Self = Self(6066);
    pub const ACIP_PARTICIPANT_JOINED: Self = Self(6067);
    pub const ACIP_PARTICIPANT_LEFT: Self = Self(6068);
    pub const ACIP_BANDWIDTH_TEST: Self = Self(6070);
    pub const ACIP_BANDWIDTH_RESULT: Self = Self(6071);
    pub const ACIP_BROADCAST_ACK: Self = Self(6075);
    pub const RING_MEMBERS: Self = Self(6100);
    pub const STATS_COLLECTION_START: Self = Self(6101);
    pub const STATS_UPDATE: Self = Self(6102);
    pub const RING_ELECTION_RESULT: Self = Self(6103);
    pub const STATS_ACK: Self = Self(6104);
    pub const ACIP_DISCOVERY_PING: Self = Self(6190);
    pub const ACIP_ERROR: Self = Self(6199);

    pub fn name(self) -> &'static str {
        let name = unsafe { acip_packet_type_name(self.0) };
        if name.is_null() {
            return "UNKNOWN";
        }
        unsafe { CStr::from_ptr(name) }
            .to_str()
            .unwrap_or("UNKNOWN")
    }
}

/// A parsed ACIP packet borrowing the payload from verified wire bytes.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct Packet<'a> {
    pub kind: PacketType,
    pub client_id: u32,
    pub checksum: u32,
    pub payload: &'a [u8],
}

impl<'a> Packet<'a> {
    pub fn parse(wire: &'a [u8]) -> Result<Self, Error> {
        let (mut kind, mut client_id, mut checksum, mut length) = (0, 0, 0, 0);
        check("packet parse", unsafe {
            asciichat_rust_v1_packet_parse(
                wire.as_ptr(),
                wire.len(),
                &mut kind,
                &mut client_id,
                &mut checksum,
                &mut length,
            )
        })?;
        let header_length = wire
            .len()
            .checked_sub(length)
            .ok_or(Error::InvalidOptions)?;
        Ok(Self {
            kind: PacketType(kind),
            client_id,
            checksum,
            payload: &wire[header_length..],
        })
    }

    /// Serialize and checksum one packet.
    pub fn encode(kind: PacketType, client_id: u32, payload: &[u8]) -> Result<Vec<u8>, Error> {
        let capacity = unsafe { asciichat_rust_v1_packet_capacity(payload.len()) };
        if capacity == 0 {
            return Err(Error::InvalidOptions);
        }
        let mut packet = vec![0; capacity];
        let mut written = 0;
        check("packet encode", unsafe {
            asciichat_rust_v1_packet_encode(
                kind.0,
                client_id,
                payload.as_ptr(),
                payload.len(),
                packet.as_mut_ptr(),
                packet.len(),
                &mut written,
            )
        })?;
        packet.truncate(written);
        Ok(packet)
    }
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum FrameEncoding {
    Plain,
    Compressed { original_size: usize },
}

/// Metadata accompanying rendered ASCII text from a server.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct FrameMetadata<'a> {
    pub columns: u32,
    pub rows: u32,
    pub checksum: u32,
    pub encoding: FrameEncoding,
    /// Serialized render contract, when present.
    pub contract: Option<&'a [u8]>,
}

/// Native ACIP checksum over the uncompressed text bytes.
pub fn frame_checksum(text: &[u8]) -> u32 {
    unsafe { asciichat_crc32_hw(text.as_ptr().cast(), text.len()) }
}

/// Validate the checksum, render contract, and terminal cell geometry.
///
/// Uncompressed text borrows its input. Compressed text is decompressed into
/// owned storage bounded by the protocol's maximum frame size.
pub fn decode_frame<'a>(bytes: &'a [u8], meta: FrameMetadata<'_>) -> Result<Cow<'a, str>, Error> {
    decode_frame_with(bytes, meta, |text, contract| {
        check("frame validation", unsafe {
            asciichat_rust_v1_validate_frame(
                text.as_ptr(),
                text.len(),
                meta.columns,
                meta.rows,
                meta.checksum,
                contract.as_ptr().cast(),
                contract.len(),
            )
        })
    })
}

pub(crate) fn decode_frame_with<'a>(
    bytes: &'a [u8],
    meta: FrameMetadata<'_>,
    validate: impl FnOnce(&[u8], &[u8]) -> Result<(), Error>,
) -> Result<Cow<'a, str>, Error> {
    let contract = meta.contract.unwrap_or_default();
    if bytes.is_empty()
        || bytes.len() > MAX_FRAME_BYTES
        || contract.len() > MAX_CONTRACT_BYTES
        || meta.contract.is_some_and(<[u8]>::is_empty)
        || meta.columns == 0
        || meta.rows == 0
    {
        return Err(Error::InvalidOptions);
    }
    let text = match meta.encoding {
        FrameEncoding::Plain => Cow::Borrowed(bytes),
        FrameEncoding::Compressed { original_size } => {
            if !(1..=MAX_FRAME_BYTES).contains(&original_size) {
                return Err(Error::InvalidOptions);
            }
            let mut decoded = vec![0; original_size];
            // The decoder writes at most the exact declared length.
            check("frame decompression", unsafe {
                decompress_data_exact(
                    bytes.as_ptr().cast(),
                    bytes.len(),
                    decoded.as_mut_ptr().cast(),
                    decoded.len(),
                )
            })?;
            Cow::Owned(decoded)
        }
    };
    validate(&text, contract)?;
    match text {
        Cow::Borrowed(bytes) => std::str::from_utf8(bytes)
            .map(Cow::Borrowed)
            .map_err(Error::InvalidText),
        Cow::Owned(bytes) => String::from_utf8(bytes)
            .map(Cow::Owned)
            .map_err(|err| Error::InvalidText(err.utf8_error())),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn packets_round_trip_and_reject_damaged_input() {
        let wire = Packet::encode(PacketType::PING, 29, &[]).unwrap();
        let packet = Packet::parse(&wire).unwrap();
        assert_eq!(packet.kind, PacketType::PING);
        assert_eq!(packet.client_id, 29);
        assert!(packet.payload.is_empty());
        assert!(Packet::parse(&wire[..wire.len() - 1]).is_err());
        assert!(version().major > 0);
        assert!(PacketType::PING.name().contains("PING"));
    }

    #[test]
    fn validates_checksum_and_geometry_without_copying_plain_text() {
        let bytes = b"@#\n#@\n";
        let meta = FrameMetadata {
            columns: 2,
            rows: 2,
            checksum: frame_checksum(bytes),
            encoding: FrameEncoding::Plain,
            contract: None,
        };
        assert_eq!(
            decode_frame(bytes, meta).unwrap(),
            Cow::Borrowed("@#\n#@\n")
        );
        assert!(decode_frame(bytes, FrameMetadata { columns: 3, ..meta }).is_err());
        assert!(decode_frame(b"##\n#@\n", meta).is_err());
    }
}
