//! Lifecycle helpers shared by audio and video sessions.

use std::{num::NonZeroU32, ptr::NonNull};

use crate::Error;

enum NativeAvState {}

unsafe extern "C" {
    fn session_av_state_create() -> *mut NativeAvState;
    fn session_av_state_destroy(state: *mut NativeAvState);
    fn session_av_state_generation(state: *const NativeAvState) -> u32;
    fn session_av_state_begin(state: *mut NativeAvState) -> u32;
    fn session_av_state_complete(state: *mut NativeAvState, generation: u32) -> bool;
    fn session_av_state_is_current(state: *mut NativeAvState, generation: u32) -> bool;
    fn session_av_state_is_active(state: *mut NativeAvState) -> bool;
    fn session_av_state_begin_stop(state: *mut NativeAvState);
    fn session_av_state_finish_stop(state: *mut NativeAvState);
}

/// Startup generation for a particular [AvState].
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct Generation(NonZeroU32);

/// Guards an audio or video stream against late asynchronous completions.
pub struct AvState(NonNull<NativeAvState>);

impl AvState {
    pub fn new() -> Result<Self, Error> {
        NonNull::new(unsafe { session_av_state_create() })
            .map(Self)
            .ok_or(Error::Native {
                operation: "audio/video state creation",
                code: -1,
            })
    }

    /// Most recently issued generation, including after a stop.
    pub fn generation(&self) -> Option<Generation> {
        NonZeroU32::new(unsafe { session_av_state_generation(self.0.as_ptr()) }).map(Generation)
    }

    /// Begin a new startup from the idle state.
    pub fn begin(&mut self) -> Option<Generation> {
        NonZeroU32::new(unsafe { session_av_state_begin(self.0.as_ptr()) }).map(Generation)
    }

    /// Activate the stream after a successful startup with this generation.
    pub fn complete(&mut self, generation: Generation) -> bool {
        unsafe { session_av_state_complete(self.0.as_ptr(), generation.0.get()) }
    }

    pub fn is_current(&self, generation: Generation) -> bool {
        unsafe { session_av_state_is_current(self.0.as_ptr(), generation.0.get()) }
    }

    pub fn is_active(&self) -> bool {
        unsafe { session_av_state_is_active(self.0.as_ptr()) }
    }

    /// Invalidate pending startup before joining and releasing stream resources.
    pub fn begin_stop(&mut self) {
        unsafe { session_av_state_begin_stop(self.0.as_ptr()) };
    }

    /// Return to idle once the owner's shutdown has settled.
    pub fn finish_stop(&mut self) {
        unsafe { session_av_state_finish_stop(self.0.as_ptr()) };
    }
}

impl Drop for AvState {
    fn drop(&mut self) {
        unsafe { session_av_state_destroy(self.0.as_ptr()) };
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn stop_rejects_late_startup_completions() {
        let mut state = AvState::new().unwrap();
        assert_eq!(state.generation(), None);
        let stale = state.begin().unwrap();
        assert!(state.is_current(stale));
        assert!(state.begin().is_none());
        state.begin_stop();
        assert!(!state.complete(stale));
        state.finish_stop();
        let next = state.begin().unwrap();
        assert_eq!(state.generation(), Some(next));
        assert_ne!(next, stale);
        assert!(state.complete(next));
        assert!(state.is_active());
    }
}
