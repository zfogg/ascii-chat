//! Drive discovery signaling over an application-supplied connection.

use std::{
    collections::VecDeque,
    ffi::{CStr, c_char, c_void},
    ptr::{self, NonNull},
    slice,
};

use crate::{
    Error, check,
    protocol::{Packet, PacketType},
};

enum NativeProtocol {}

#[repr(C)]
struct NativeView {
    name: *const c_char,
    error: *const c_char,
    address: *const c_char,
    turn_user: *const c_char,
    turn_password: *const c_char,
    webtransport_url: *const c_char,
    session: [u8; 16],
    participant: [u8; 16],
    host: [u8; 16],
    port: u16,
    quic_port: u16,
    session_type: u8,
    terminal: bool,
}

type Send = unsafe extern "C" fn(*mut c_void, i32, *const u8, usize) -> i32;

unsafe extern "C" {
    fn asciichat_rust_v1_acds_new(send: Send, context: *mut c_void) -> *mut NativeProtocol;
    fn asciichat_rust_v1_acds_destroy(protocol: *mut NativeProtocol);
    fn asciichat_rust_v1_acds_view(protocol: *const NativeProtocol, view: &mut NativeView) -> i32;
    fn acds_protocol_enter(
        protocol: *mut NativeProtocol,
        create: bool,
        name: *const c_char,
        password: *const c_char,
    ) -> i32;
    fn acds_protocol_receive(
        protocol: *mut NativeProtocol,
        kind: i32,
        payload: *const u8,
        len: usize,
    ) -> i32;
    fn acds_protocol_leave(protocol: *mut NativeProtocol) -> i32;
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum State {
    Idle,
    Creating,
    LookingUp,
    Joining,
    Created,
    Found,
    Joined,
    Ended,
    Failed,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum SessionType {
    DirectTcp,
    WebRtc,
}

/// A discovery membership, borrowing the signaling state.
#[derive(Clone, Copy)]
pub struct Membership<'a> {
    pub session: [u8; 16],
    pub participant: [u8; 16],
    pub host: [u8; 16],
    pub address: &'a str,
    pub port: u16,
    pub quic_port: u16,
    pub webtransport_url: &'a str,
    pub session_type: SessionType,
    pub turn_username: &'a str,
    pub turn_password: &'a str,
}

#[derive(Clone, Copy)]
pub struct Status<'a> {
    pub state: State,
    pub terminal: bool,
    pub name: &'a str,
    pub error: Option<&'a str>,
    pub membership: Option<Membership<'a>>,
}

#[derive(Debug, Eq, PartialEq)]
pub struct Signal {
    pub kind: PacketType,
    pub payload: Vec<u8>,
}

/// Discovery signaling state. Network I/O is driven by the caller.
pub struct Signaling {
    handle: NonNull<NativeProtocol>,
    outgoing: NonNull<VecDeque<Signal>>,
}

impl Signaling {
    pub fn new() -> Result<Self, Error> {
        super::initialize_native()?;
        let outgoing = NonNull::from(Box::leak(Box::new(VecDeque::new())));
        let handle = unsafe { asciichat_rust_v1_acds_new(queue_signal, outgoing.as_ptr().cast()) };
        let Some(handle) = NonNull::new(handle) else {
            unsafe { drop(Box::from_raw(outgoing.as_ptr())) };
            return Err(Error::InvalidDiscovery);
        };
        Ok(Self { handle, outgoing })
    }

    pub fn create(&mut self, password: Option<&CStr>) -> Result<(), Error> {
        self.enter(None, password)
    }

    pub fn join(&mut self, name: &str, password: Option<&CStr>) -> Result<(), Error> {
        self.enter(Some(super::nonempty_c_string(name)?.as_c_str()), password)
    }

    fn enter(&mut self, name: Option<&CStr>, password: Option<&CStr>) -> Result<(), Error> {
        check("discovery signaling enter", unsafe {
            acds_protocol_enter(
                self.handle.as_ptr(),
                name.is_none(),
                name.unwrap_or(c"").as_ptr(),
                password.unwrap_or(c"").as_ptr(),
            )
        })
    }

    pub fn receive(&mut self, packet: Packet<'_>) -> Result<(), Error> {
        check("discovery signaling receive", unsafe {
            acds_protocol_receive(
                self.handle.as_ptr(),
                i32::from(packet.kind.0),
                packet.payload.as_ptr(),
                packet.payload.len(),
            )
        })
    }

    pub fn leave(&mut self) -> Result<(), Error> {
        check("discovery signaling leave", unsafe {
            acds_protocol_leave(self.handle.as_ptr())
        })
    }

    pub fn take_output(&mut self) -> Option<Signal> {
        unsafe { self.outgoing.as_mut() }.pop_front()
    }

    pub fn status(&self) -> Result<Status<'_>, Error> {
        let mut view = NativeView {
            name: ptr::null(),
            error: ptr::null(),
            address: ptr::null(),
            turn_user: ptr::null(),
            turn_password: ptr::null(),
            webtransport_url: ptr::null(),
            session: [0; 16],
            participant: [0; 16],
            host: [0; 16],
            port: 0,
            quic_port: 0,
            session_type: 0,
            terminal: false,
        };
        let state = match unsafe { asciichat_rust_v1_acds_view(self.handle.as_ptr(), &mut view) } {
            0 => State::Idle,
            1 => State::Creating,
            2 => State::LookingUp,
            3 => State::Joining,
            4 => State::Created,
            5 => State::Found,
            6 => State::Joined,
            7 => State::Ended,
            8 => State::Failed,
            _ => return Err(Error::InvalidDiscovery),
        };
        // Each pointer refers to a NUL-terminated field inside the live owner.
        let text = |pointer| {
            unsafe { CStr::from_ptr(pointer) }
                .to_str()
                .map_err(Error::InvalidText)
        };
        let error = text(view.error)?;
        let membership = if state == State::Joined {
            let session_type = match view.session_type {
                0 => SessionType::DirectTcp,
                1 => SessionType::WebRtc,
                _ => return Err(Error::InvalidDiscovery),
            };
            Some(Membership {
                session: view.session,
                participant: view.participant,
                host: view.host,
                address: text(view.address)?,
                port: view.port,
                quic_port: view.quic_port,
                webtransport_url: text(view.webtransport_url)?,
                session_type,
                turn_username: text(view.turn_user)?,
                turn_password: text(view.turn_password)?,
            })
        } else {
            None
        };
        Ok(Status {
            state,
            terminal: view.terminal,
            name: text(view.name)?,
            error: (!error.is_empty()).then_some(error),
            membership,
        })
    }
}

impl Drop for Signaling {
    fn drop(&mut self) {
        unsafe {
            asciichat_rust_v1_acds_destroy(self.handle.as_ptr());
            drop(Box::from_raw(self.outgoing.as_ptr()));
        }
    }
}

unsafe extern "C" fn queue_signal(
    context: *mut c_void,
    kind: i32,
    bytes: *const u8,
    len: usize,
) -> i32 {
    let outgoing = unsafe { &mut *context.cast::<VecDeque<Signal>>() };
    let data = if len == 0 {
        &[]
    } else {
        unsafe { slice::from_raw_parts(bytes, len) }
    };
    outgoing.push_back(Signal {
        kind: PacketType(kind as u16),
        payload: data.to_vec(),
    });
    0
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn join_queues_lookup_and_reports_state() {
        let mut discovery = Signaling::new().unwrap();
        assert_eq!(discovery.status().unwrap().state, State::Idle);
        discovery.join("one-two-three", None).unwrap();
        let status = discovery.status().unwrap();
        assert_eq!(status.state, State::LookingUp);
        assert_eq!(status.name, "one-two-three");
        assert!(status.membership.is_none());
        assert!(!discovery.take_output().unwrap().payload.is_empty());
        assert!(discovery.take_output().is_none());
    }
}
