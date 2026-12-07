//! Local face detection and crop tracking.

use std::time::Duration;

use crate::{Error, RgbFrame};

const DETECT_WIDTH: u32 = 320;
const DETECT_HEIGHT: u32 = 240;
const MAX_DETECTIONS: usize = 32;
const RESULT_BYTES: usize = 0x9000;

/// Normalized rectangle in the original video source.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
#[repr(C)]
pub struct Rect {
    pub x: f32,
    pub y: f32,
    pub width: f32,
    pub height: f32,
}

/// A face detected in the most recent input.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
#[repr(C)]
pub struct Detection {
    pub bounds: Rect,
    pub confidence: f32,
}

#[derive(Default)]
#[repr(C)]
struct NativeState {
    crop: Rect,
    target: Rect,
    face: Rect,
    last_tick: f64,
    last_seen: f64,
    pan_outside_since: f64,
    zoom_outside_since: f64,
    anchor_x: f32,
    anchor_y: f32,
    pan_direction_x: f32,
    pan_direction_y: f32,
    zoom_direction: f32,
    initialized: bool,
    tracking: bool,
    detected: bool,
    pan_pending: bool,
    zoom_pending: bool,
    misses: u32,
}

unsafe extern "C" {
    fn face_follow_init(state: *mut NativeState);
    fn face_follow_observe(
        state: *mut NativeState,
        faces: *const Detection,
        count: usize,
        now: f64,
    );
    fn face_follow_tick(state: *mut NativeState, now: f64, enabled: bool);
    fn face_follow_detect(
        results: *mut u8,
        bgr: *mut u8,
        width: i32,
        height: i32,
        faces: *mut Detection,
        capacity: usize,
        count: *mut usize,
    );
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Tracking {
    pub crop: Rect,
    pub recent_face: Option<Rect>,
    pub tracked: bool,
}

/// Maintains one tracking state and reusable detection buffers per source.
pub struct FaceTracker {
    state: NativeState,
    model_output: Vec<u8>,
    bgr: Vec<u8>,
    detections: [Detection; MAX_DETECTIONS],
}

impl FaceTracker {
    pub fn new() -> Self {
        let mut tracker = Self {
            state: NativeState::default(),
            model_output: vec![0; RESULT_BYTES],
            bgr: Vec::new(),
            detections: [Detection::default(); MAX_DETECTIONS],
        };
        tracker.reset();
        tracker
    }

    pub fn reset(&mut self) {
        unsafe { face_follow_init(&mut self.state) };
    }

    /// Detect faces in a frame up to 320 by 240 pixels. Supply elapsed time
    /// from the same monotonic clock to this method and [Self::tick].
    pub fn detect(&mut self, rgb: RgbFrame<'_>, elapsed: Duration) -> Result<&[Detection], Error> {
        if rgb.width() > DETECT_WIDTH || rgb.height() > DETECT_HEIGHT {
            return Err(Error::InvalidPixels);
        }
        let row_bytes = rgb.width() as usize * 3;
        self.bgr.clear();
        self.bgr.reserve(row_bytes * rgb.height() as usize);
        for y in 0..rgb.height() as usize {
            let start = y * rgb.stride();
            let (pixels, _) = rgb.pixels()[start..start + row_bytes].as_chunks::<3>();
            for pixel in pixels {
                self.bgr.extend_from_slice(&[pixel[2], pixel[1], pixel[0]]);
            }
        }
        let mut count = 0;
        // Buffers match the model's required result area and packed BGR input.
        unsafe {
            face_follow_detect(
                self.model_output.as_mut_ptr(),
                self.bgr.as_mut_ptr(),
                rgb.width() as i32,
                rgb.height() as i32,
                self.detections.as_mut_ptr(),
                self.detections.len(),
                &mut count,
            );
        }
        let detections = self.detections.get(..count).ok_or(Error::InvalidPixels)?;
        unsafe {
            face_follow_observe(
                &mut self.state,
                detections.as_ptr(),
                detections.len(),
                elapsed.as_secs_f64(),
            );
        }
        Ok(detections)
    }

    pub fn tick(&mut self, elapsed: Duration, enabled: bool) -> Tracking {
        let now = elapsed.as_secs_f64();
        unsafe { face_follow_tick(&mut self.state, now, enabled) };
        let age = now - self.state.last_seen;
        Tracking {
            crop: self.state.crop,
            recent_face: (self.state.detected && age < 0.3).then_some(self.state.face),
            tracked: self.state.tracking && age <= 0.7,
        }
    }
}

impl Default for FaceTracker {
    fn default() -> Self {
        Self::new()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_blank_image_leaves_the_default_crop() {
        let mut tracker = FaceTracker::new();
        let pixels = [0; 80 * 60 * 3];
        let rgb = RgbFrame::new(&pixels, 80, 60).unwrap();
        assert!(tracker.detect(rgb, Duration::ZERO).unwrap().is_empty());
        let tracking = tracker.tick(Duration::from_millis(16), true);
        assert_eq!((tracking.crop.width, tracking.crop.height), (1.0, 1.0));
        assert_eq!(tracking.recent_face, None);
        assert!(!tracking.tracked);
        tracker.reset();
        assert!(!tracker.tick(Duration::ZERO, false).tracked);
    }
}
