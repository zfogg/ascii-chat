//! Native codec and generation tracking for discovery handoff.

use crate::{Error, check, protocol::PacketType};

const HEADER_SIZE: usize = 64;
const PROBE_SIZE: usize = 65_536;

pub const PACKET_TYPE: PacketType = PacketType(6090);

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
#[repr(u8)]
pub enum Kind {
    SampleStart = 1,
    SampleData = 2,
    Prepare = 3,
    Ready = 4,
    Plan = 5,
    Commit = 6,
    Reject = 7,
    Failed = 8,
    SampleAck = 9,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct Action {
    pub kind: Kind,
    pub participant: [u8; 16],
    pub generation: u32,
    pub sequence: u32,
}

#[repr(C)]
#[derive(Default)]
struct NativeMessage {
    kind: u8,
    session: [u8; 16],
    participant: [u8; 16],
    generation: u32,
    sequence: u32,
    upload_kbps: u32,
    rtt_ms: u32,
    capabilities: u8,
    nat_tier: u8,
    port: u16,
}

unsafe extern "C" {
    fn consensus_handoff_encode(message: &NativeMessage, out: &mut [u8; HEADER_SIZE]);
    fn consensus_handoff_decode(data: *const u8, length: usize, message: &mut NativeMessage)
    -> i32;
}

/// The start and data payloads for one measured upload probe.
#[derive(Debug)]
pub struct Probe {
    pub sequence: u32,
    pub start: [u8; HEADER_SIZE],
    pub data: Vec<u8>,
}

/// Tracks handoff generations for a single session membership.
pub struct Handoff {
    session: [u8; 16],
    participant: [u8; 16],
    generation: u32,
    sequence: u32,
}

impl Handoff {
    pub fn new(session: [u8; 16], participant: [u8; 16]) -> Self {
        Self {
            session,
            participant,
            generation: 0,
            sequence: 0,
        }
    }

    pub fn sample(&mut self) -> Probe {
        self.sequence = self.sequence.wrapping_add(1).max(1);
        let start = self.encode(Kind::SampleStart, 0, self.sequence);
        let mut data = vec![0; HEADER_SIZE + PROBE_SIZE];
        data[..HEADER_SIZE].copy_from_slice(&self.encode(Kind::SampleData, 0, self.sequence));
        Probe {
            sequence: self.sequence,
            start,
            data,
        }
    }

    /// Encode a reply for the indicated handoff generation and sequence.
    pub fn encode(&self, kind: Kind, generation: u32, sequence: u32) -> [u8; HEADER_SIZE] {
        let message = NativeMessage {
            kind: kind as u8,
            session: self.session,
            participant: self.participant,
            generation,
            sequence,
            capabilities: 2,
            nat_tier: 255,
            ..NativeMessage::default()
        };
        let mut output = [0; HEADER_SIZE];
        unsafe { consensus_handoff_encode(&message, &mut output) };
        output
    }

    /// Decode one handoff payload, ignoring another session or a stale generation.
    pub fn receive(&mut self, payload: &[u8]) -> Result<Option<Action>, Error> {
        let mut message = NativeMessage::default();
        check("handoff decode", unsafe {
            consensus_handoff_decode(payload.as_ptr(), payload.len(), &mut message)
        })?;
        if message.session != self.session || message.generation < self.generation {
            return Ok(None);
        }
        let kind = match message.kind {
            1 => Kind::SampleStart,
            2 => Kind::SampleData,
            3 => Kind::Prepare,
            4 => Kind::Ready,
            5 => Kind::Plan,
            6 => Kind::Commit,
            7 => Kind::Reject,
            8 => Kind::Failed,
            9 => Kind::SampleAck,
            _ => return Err(Error::InvalidDiscovery),
        };
        self.generation = message.generation;
        Ok(Some(Action {
            kind,
            participant: message.participant,
            generation: message.generation,
            sequence: message.sequence,
        }))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn encodes_probe_and_ignores_old_generations() {
        let mut handoff = Handoff::new([1; 16], [2; 16]);
        let probe = handoff.sample();
        assert_eq!(probe.data.len(), HEADER_SIZE + PROBE_SIZE);
        assert_eq!(
            handoff.receive(&probe.start).unwrap().unwrap().sequence,
            probe.sequence
        );
        let commit = handoff.encode(Kind::Commit, 2, 7);
        assert_eq!(
            handoff.receive(&commit).unwrap().unwrap().kind,
            Kind::Commit
        );
        let stale = handoff.encode(Kind::Ready, 1, 9);
        assert_eq!(handoff.receive(&stale).unwrap(), None);
        assert!(handoff.receive(&[0]).is_err());
    }
}
