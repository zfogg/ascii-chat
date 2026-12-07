//! Native synthetic video sources and borrowed output frames.

use std::{ptr, ptr::NonNull, slice, time::Duration};

use crate::{Error, RgbFrame, RgbaFrame, check, options::Pattern};

enum NativePattern {}

impl RgbaFrame<'_> {
    /// Copy RGB channels into a reusable packed buffer for [crate::RenderContext].
    ///
    /// Alpha remains available in the original frame for callers that need
    /// custom compositing.
    pub fn rgb_into<'a>(&self, output: &'a mut Vec<u8>) -> Result<RgbFrame<'a>, Error> {
        let row_bytes = rgba_row_bytes(self.pixels.len(), self.width, self.height, self.stride)?;
        output.clear();
        output.reserve(self.width as usize * self.height as usize * 3);
        for row in 0..self.height as usize {
            let start = row * self.stride;
            let (pixels, _) = self.pixels[start..start + row_bytes].as_chunks::<4>();
            for pixel in pixels {
                output.extend_from_slice(&pixel[..3]);
            }
        }
        RgbFrame::new(output, self.width, self.height)
    }
}

/// Reorient an RGBA buffer in place, preserving row padding and alpha.
pub fn flip_rgba(
    pixels: &mut [u8],
    width: u32,
    height: u32,
    stride: usize,
    horizontal: bool,
    vertical: bool,
) -> Result<(), Error> {
    rgba_row_bytes(pixels.len(), width, height, stride)?;
    let (width, height) = (width as usize, height as usize);
    for y in 0..height {
        let target_y = if vertical { height - 1 - y } else { y };
        for x in 0..width {
            let target_x = if horizontal { width - 1 - x } else { x };
            let start = y * stride + x * 4;
            let target = target_y * stride + target_x * 4;
            if start < target {
                for channel in 0..4 {
                    pixels.swap(start + channel, target + channel);
                }
            }
        }
    }
    Ok(())
}

fn rgba_row_bytes(length: usize, width: u32, height: u32, stride: usize) -> Result<usize, Error> {
    dimensions(width, height)?;
    let row_bytes = width as usize * 4;
    let used = (height as usize - 1)
        .checked_mul(stride)
        .and_then(|start| start.checked_add(row_bytes));
    if stride < row_bytes || used.is_none_or(|used| used > length) {
        return Err(Error::InvalidPixels);
    }
    Ok(row_bytes)
}

#[repr(C)]
struct NativeImage {
    width: i32,
    height: i32,
    pixels: *const u8,
}

unsafe extern "C" {
    fn test_pattern_create(width: i32, height: i32, out: *mut *mut NativePattern) -> i32;
    fn test_pattern_destroy(pattern: *mut NativePattern);
    fn test_pattern_resize(pattern: *mut NativePattern, width: i32, height: i32) -> i32;
    fn test_pattern_render(
        pattern: *mut NativePattern,
        index: i32,
        elapsed_ms: f64,
        cadence: bool,
    ) -> i32;
    fn test_pattern_image(pattern: *mut NativePattern) -> *const NativeImage;
    fn test_pattern_rgba(pattern: *mut NativePattern) -> *const u8;
}

/// A reusable native source for the standard gradient and animated test pattern.
pub struct TestPattern {
    handle: NonNull<NativePattern>,
}

impl TestPattern {
    pub fn new(width: u32, height: u32) -> Result<Self, Error> {
        let (width, height) = dimensions(width, height)?;
        let mut out = ptr::null_mut();
        // The input dimensions fit the native image limits.
        check("test pattern creation", unsafe {
            test_pattern_create(width, height, &mut out)
        })?;
        Ok(Self {
            handle: NonNull::new(out).expect("successful pattern creation returns a handle"),
        })
    }

    pub fn resize(&mut self, width: u32, height: u32) -> Result<(), Error> {
        let (width, height) = dimensions(width, height)?;
        check("test pattern resize", unsafe {
            test_pattern_resize(self.handle.as_ptr(), width, height)
        })
    }

    /// Draw into the source's reusable buffer. The result borrows this source
    /// until it is rendered, resized, or dropped.
    pub fn render(
        &mut self,
        pattern: Pattern,
        elapsed: Duration,
        cadence: bool,
    ) -> Result<RgbFrame<'_>, Error> {
        self.draw(pattern, elapsed, cadence)?;
        // A successful draw supplies a packed, initialized RGB image.
        let image = unsafe { &*test_pattern_image(self.handle.as_ptr()) };
        let (width, height) = (image.width as u32, image.height as u32);
        let pixels =
            unsafe { slice::from_raw_parts(image.pixels, width as usize * height as usize * 3) };
        RgbFrame::new(pixels, width, height)
    }

    /// Draw into the source and expose the corresponding packed RGBA pixels.
    pub fn render_rgba(
        &mut self,
        pattern: Pattern,
        elapsed: Duration,
        cadence: bool,
    ) -> Result<RgbaFrame<'_>, Error> {
        self.draw(pattern, elapsed, cadence)?;
        // Both the image metadata and the RGBA buffer belong to this source.
        let image = unsafe { &*test_pattern_image(self.handle.as_ptr()) };
        let (width, height) = (image.width as u32, image.height as u32);
        let stride = width as usize * 4;
        let pixels = unsafe { test_pattern_rgba(self.handle.as_ptr()) };
        if pixels.is_null() {
            return Err(Error::InvalidPixels);
        }
        Ok(RgbaFrame {
            pixels: unsafe { slice::from_raw_parts(pixels, stride * height as usize) },
            width,
            height,
            stride,
        })
    }

    fn draw(&mut self, pattern: Pattern, elapsed: Duration, cadence: bool) -> Result<(), Error> {
        check("test pattern render", unsafe {
            test_pattern_render(
                self.handle.as_ptr(),
                pattern.native_index(),
                elapsed.as_secs_f64() * 1_000.0,
                cadence,
            )
        })
    }
}

impl Drop for TestPattern {
    fn drop(&mut self) {
        unsafe { test_pattern_destroy(self.handle.as_ptr()) };
    }
}

fn dimensions(width: u32, height: u32) -> Result<(i32, i32), Error> {
    if !(1..=3840).contains(&width) || !(1..=2160).contains(&height) {
        return Err(Error::InvalidPixels);
    }
    Ok((width as i32, height as i32))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn rgba_flip_then_pack_rgb_preserves_channels() {
        let mut rgba = [
            1, 2, 3, 4, 5, 6, 7, 8, 99, 99, 9, 10, 11, 12, 13, 14, 15, 16,
        ];
        flip_rgba(&mut rgba, 2, 2, 10, true, true).unwrap();
        assert_eq!(&rgba[..10], &[13, 14, 15, 16, 9, 10, 11, 12, 99, 99]);
        let frame = RgbaFrame {
            pixels: &rgba,
            width: 2,
            height: 2,
            stride: 10,
        };
        let mut rgb = Vec::new();
        assert_eq!(
            frame.rgb_into(&mut rgb).unwrap().pixels(),
            &[13, 14, 15, 9, 10, 11, 5, 6, 7, 1, 2, 3]
        );
        assert!(flip_rgba(&mut rgba, 2, 2, 11, true, false).is_err());
    }

    #[test]
    fn raster_matches_rgb() {
        let mut source = TestPattern::new(33, 25).unwrap();
        let elapsed = Duration::from_millis(450);
        let rgb = source
            .render(Pattern::Standard, elapsed, false)
            .unwrap()
            .pixels()
            .to_vec();
        let rgba = source
            .render_rgba(Pattern::Standard, elapsed, false)
            .unwrap();
        assert_eq!((rgba.width, rgba.height, rgba.stride), (33, 25, 132));
        assert_eq!(rgba.pixels.len(), 33 * 25 * 4);
        assert!(
            rgba.pixels
                .as_chunks::<4>()
                .0
                .iter()
                .zip(rgb.as_chunks::<3>().0)
                .all(|(rgba, rgb)| rgba[..3] == *rgb && rgba[3] == 255)
        );
    }

    #[test]
    fn resize_and_animate() {
        assert!(TestPattern::new(0, 10).is_err());
        let mut source = TestPattern::new(32, 24).unwrap();
        assert!(source.resize(3841, 12).is_err());
        source.resize(48, 32).unwrap();
        let first = source
            .render(Pattern::Animated, Duration::ZERO, true)
            .unwrap();
        assert_eq!(
            (first.width(), first.height(), first.stride()),
            (48, 32, 144)
        );
        let first = first.pixels().to_vec();
        let later = source
            .render(Pattern::Animated, Duration::from_secs(1), true)
            .unwrap();
        assert_ne!(first, later.pixels());
    }
}
