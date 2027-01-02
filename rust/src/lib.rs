//! Native ascii-chat rendering, media, and session bindings.
//!
//! Keep one [RenderContext] per stream. Update it with [RenderContext::set_options]
//! between frames and write the returned ANSI text or use the RGBA framebuffer.

pub mod audio;
mod catalog;
pub mod client;
pub mod diagnostics;
pub mod discovery;
pub mod face;
mod ffi;
pub mod host;
pub mod keys;
pub mod options;
pub mod peer;
pub mod protocol;
pub mod session;
pub mod terminal;
pub mod video;

use std::{ffi::CString, fmt, ptr, ptr::NonNull, slice, sync::Arc, time::Instant};

use ffi::*;

/// Renderer for text cells. Half-block mode uses its dedicated renderer.
#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
#[repr(i32)]
pub enum Renderer {
    Luminance = catalog::ASCII_RENDERER_LUMINANCE,
    #[default]
    Glyph = catalog::ASCII_RENDERER_GLYPH,
}

/// ANSI color depth for text and raster output.
#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
#[repr(i32)]
pub enum Color {
    /// Use the native terminal's detected color depth.
    Auto = -1,
    #[default]
    None = catalog::TERM_COLOR_NONE,
    Ansi16 = catalog::TERM_COLOR_16,
    Ansi256 = catalog::TERM_COLOR_256,
    TrueColor = catalog::TERM_COLOR_TRUECOLOR,
}

/// Which part of a cell receives the source color, or two pixels per cell.
#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
#[repr(i32)]
pub enum Mode {
    #[default]
    Foreground = catalog::RENDER_MODE_FOREGROUND,
    Background = catalog::RENDER_MODE_BACKGROUND,
    HalfBlock = catalog::RENDER_MODE_HALF_BLOCK,
}

/// How source pixels fill the cell viewport. Contain and cover use 2:1 cells.
#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
#[repr(i32)]
pub enum Fit {
    Stretch = 0,
    #[default]
    Contain = 1,
    Cover = 2,
}

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
#[repr(i32)]
pub enum Filter {
    #[default]
    None = catalog::COLOR_FILTER_NONE,
    Black = catalog::COLOR_FILTER_BLACK,
    White = catalog::COLOR_FILTER_WHITE,
    Green = catalog::COLOR_FILTER_GREEN,
    Magenta = catalog::COLOR_FILTER_MAGENTA,
    Fuchsia = catalog::COLOR_FILTER_FUCHSIA,
    Orange = catalog::COLOR_FILTER_ORANGE,
    Teal = catalog::COLOR_FILTER_TEAL,
    Cyan = catalog::COLOR_FILTER_CYAN,
    Pink = catalog::COLOR_FILTER_PINK,
    Red = catalog::COLOR_FILTER_RED,
    Yellow = catalog::COLOR_FILTER_YELLOW,
    Rainbow = catalog::COLOR_FILTER_RAINBOW,
}

/// Use native SIMD detection, or force the portable scalar implementation.
#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
#[repr(i32)]
pub enum Backend {
    #[default]
    Auto = 0,
    Scalar = 1,
}

#[derive(Clone, Debug, Default, Eq, PartialEq)]
pub enum Palette {
    /// Use the selected renderer's native default.
    #[default]
    Default,
    Standard,
    Blocks,
    Digital,
    Minimal,
    Cool,
    Braille,
    /// Single-cell glyphs in dark-to-light order for luminance. Glyph matching
    /// requires a built-in shape mask for each character.
    Custom(String),
}

/// Settings applied as a unit to the next rendered frame.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct Options {
    pub columns: u32,
    pub rows: u32,
    pub renderer: Renderer,
    pub color: Color,
    pub mode: Mode,
    pub fit: Fit,
    pub palette: Palette,
    pub filter: Filter,
    pub backend: Backend,
    /// Enable luminance dithering.
    pub dither: bool,
    /// Maintain temporal history for consecutive frames from the same source.
    pub stabilize: bool,
    /// Apply the native digital rain effect to the rendered cells.
    pub matrix: bool,
    /// Mirror source pixels horizontally or vertically before fitting.
    pub flip_x: bool,
    pub flip_y: bool,
    /// Animated combining marks, from 0 (off) to 10.
    pub zalgo: u8,
}

impl Default for Options {
    fn default() -> Self {
        Self {
            columns: catalog::DEFAULT_WEB_TERMINAL_WIDTH,
            rows: catalog::DEFAULT_WEB_TERMINAL_HEIGHT,
            renderer: Renderer::default(),
            color: Color::default(),
            mode: Mode::default(),
            fit: Fit::default(),
            palette: Palette::default(),
            filter: Filter::default(),
            backend: Backend::default(),
            dither: false,
            stabilize: false,
            matrix: catalog::DEFAULT_MATRIX_RAIN,
            flip_x: false,
            flip_y: catalog::DEFAULT_FLIP_Y,
            zalgo: 0,
        }
    }
}

#[derive(Clone, Copy, Debug, Default, PartialEq)]
#[repr(i32)]
pub enum Theme {
    #[default]
    Dark = 0,
    Light = 1,
    Auto = 2,
}

#[derive(Clone, Debug, Default, PartialEq)]
pub enum Font {
    #[default]
    Bundled,
    /// A system family name, path, or ascii-chat bundled font name.
    NameOrPath(String),
    /// FreeType font data. The renderer keeps the allocation alive.
    Bytes(Arc<[u8]>),
}

/// Settings for rasterizing terminal cells to pixels.
#[derive(Clone, Debug, PartialEq)]
pub struct RasterOptions {
    pub font: Font,
    /// Font size in points. Zero selects the default 12-point size.
    pub points: f64,
    pub theme: Theme,
}

impl Default for RasterOptions {
    fn default() -> Self {
        Self {
            font: Font::Bundled,
            points: 12.0,
            theme: Theme::Dark,
        }
    }
}

#[derive(Debug)]
pub enum Error {
    InvalidPixels,
    InvalidOptions,
    InvalidFont,
    InvalidAudio,
    InvalidKey,
    InvalidDiscovery,
    InvalidTerminalInput,
    Native { operation: &'static str, code: i32 },
    InvalidText(std::str::Utf8Error),
}

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::InvalidPixels => write!(f, "invalid pixel dimensions, stride, or buffer length"),
            Self::InvalidOptions => write!(f, "invalid render dimensions, palette, or Zalgo level"),
            Self::InvalidFont => write!(f, "invalid font data, name, or point size"),
            Self::InvalidAudio => write!(f, "invalid audio configuration, frame, or buffer"),
            Self::InvalidKey => write!(f, "invalid key input or encoding"),
            Self::InvalidDiscovery => write!(
                f,
                "invalid discovery endpoint, session, or capture settings"
            ),
            Self::InvalidTerminalInput => write!(f, "invalid terminal input or viewport"),
            Self::Native { operation, code } => write!(
                f,
                "ascii-chat {operation} failed: {} ({code})",
                diagnostics::description(*code)
            ),
            Self::InvalidText(error) => write!(f, "ascii-chat returned invalid UTF-8: {error}"),
        }
    }
}

impl std::error::Error for Error {}

/// Borrowed RGB888 pixels in top-to-bottom row order.
#[derive(Clone, Copy, Debug)]
pub struct RgbFrame<'a> {
    pixels: &'a [u8],
    width: u32,
    height: u32,
    stride: usize,
}

impl<'a> RgbFrame<'a> {
    /// Bytes backing this frame, including any row padding.
    pub fn pixels(&self) -> &'a [u8] {
        self.pixels
    }

    pub fn width(&self) -> u32 {
        self.width
    }

    pub fn height(&self) -> u32 {
        self.height
    }

    pub fn stride(&self) -> usize {
        self.stride
    }

    /// Construct a tightly packed frame.
    pub fn new(pixels: &'a [u8], width: u32, height: u32) -> Result<Self, Error> {
        let stride = (width as usize)
            .checked_mul(3)
            .ok_or(Error::InvalidPixels)?;
        Self::with_stride(pixels, width, height, stride)
    }

    /// Construct a frame with optional padding between rows, in bytes.
    pub fn with_stride(
        pixels: &'a [u8],
        width: u32,
        height: u32,
        stride: usize,
    ) -> Result<Self, Error> {
        if width == 0 || height == 0 || width > 3840 || height > 2160 {
            return Err(Error::InvalidPixels);
        }
        let row_bytes = width as usize * 3;
        let used = (height as usize - 1)
            .checked_mul(stride)
            .and_then(|offset| offset.checked_add(row_bytes));
        if stride < row_bytes || used.is_none_or(|length| length > pixels.len()) {
            return Err(Error::InvalidPixels);
        }
        Ok(Self {
            pixels,
            width,
            height,
            stride,
        })
    }
}

/// Borrowed RGBA8888 output. `stride` is the number of bytes between rows.
#[derive(Debug)]
pub struct RgbaFrame<'a> {
    pub pixels: &'a [u8],
    pub width: u32,
    pub height: u32,
    pub stride: usize,
}

/// Rasterizes complete ANSI frames using the native terminal renderer.
pub struct TerminalRasterizer {
    handle: NonNull<NativeRaster>,
    columns: u32,
    rows: u32,
    matrix: bool,
    options: RasterOptions,
}

impl TerminalRasterizer {
    /// Create a rasterizer for a viewport measured in terminal cells.
    pub fn new(
        columns: u32,
        rows: u32,
        matrix: bool,
        options: &RasterOptions,
    ) -> Result<Self, Error> {
        let (cols, lines) = (
            i32::try_from(columns).map_err(|_| Error::InvalidOptions)?,
            i32::try_from(rows).map_err(|_| Error::InvalidOptions)?,
        );
        if cols == 0 || lines == 0 {
            return Err(Error::InvalidOptions);
        }
        if !options.points.is_finite() || options.points < 0.0 {
            return Err(Error::InvalidFont);
        }
        let name = match &options.font {
            Font::Bundled => {
                let name = if matrix { "matrix" } else { "default" };
                Some(CString::new(name).expect("literal has no NUL"))
            }
            Font::NameOrPath(name) => {
                Some(CString::new(name.as_str()).map_err(|_| Error::InvalidFont)?)
            }
            Font::Bytes(bytes) if bytes.is_empty() => return Err(Error::InvalidFont),
            Font::Bytes(_) => None,
        };
        let bytes = match &options.font {
            Font::Bytes(bytes) => bytes.as_ref(),
            _ => &[],
        };
        let mut out = ptr::null_mut();
        // The caller's options live through this call. We retain the font's
        // allocation for FreeType before returning the newly created raster.
        let code = unsafe {
            asciichat_rust_v1_raster_new(
                cols,
                lines,
                options.points,
                options.theme as i32,
                name.as_ref().map_or(ptr::null(), |name| name.as_ptr()),
                if bytes.is_empty() {
                    ptr::null()
                } else {
                    bytes.as_ptr()
                },
                bytes.len(),
                &mut out,
            )
        };
        check("raster creation", code)?;
        Ok(Self {
            handle: NonNull::new(out).expect("successful raster creation returns a handle"),
            columns,
            rows,
            matrix,
            options: options.clone(),
        })
    }

    /// Rasterize a complete ANSI frame. The pixels borrow the rasterizer.
    pub fn render(&mut self, text: &str, zalgo: u8) -> Result<RgbaFrame<'_>, Error> {
        self.render_bytes(text.as_bytes(), zalgo)
    }

    fn render_bytes(&mut self, text: &[u8], zalgo: u8) -> Result<RgbaFrame<'_>, Error> {
        if zalgo > 10 {
            return Err(Error::InvalidOptions);
        }
        let (mut pixels, mut width, mut height, mut stride) = (ptr::null(), 0, 0, 0);
        let code = unsafe {
            asciichat_rust_v1_raster_feed(
                self.handle.as_ptr(),
                text.as_ptr(),
                text.len(),
                i32::from(zalgo),
                &mut pixels,
                &mut width,
                &mut height,
                &mut stride,
            )
        };
        check("raster rendering", code)?;
        if pixels.is_null() || width <= 0 || height <= 0 || i64::from(stride) < i64::from(width) * 4
        {
            return Err(Error::InvalidPixels);
        }
        let length = (stride as usize)
            .checked_mul(height as usize)
            .filter(|length| *length <= isize::MAX as usize)
            .ok_or(Error::InvalidPixels)?;
        Ok(RgbaFrame {
            // These bytes live in the raster handle and borrow self.
            pixels: unsafe { slice::from_raw_parts(pixels, length) },
            width: width as u32,
            height: height as u32,
            stride: stride as usize,
        })
    }
}

impl Drop for TerminalRasterizer {
    fn drop(&mut self) {
        // Destroy the FreeType face before releasing its borrowed font bytes.
        unsafe { asciichat_rust_v1_raster_destroy(self.handle.as_ptr()) };
    }
}

/// Reusable, single-owner renderer with per-stream native workspaces.
///
/// Construct one on the thread that will own the render loop. Send new
/// [Options] to that thread over a channel if another thread handles UI input.
pub struct RenderContext {
    handle: NonNull<NativeRenderer>,
    options: Options,
    start: Instant,
    packed_rgb: Vec<u8>,
    raster: Option<TerminalRasterizer>,
}

impl RenderContext {
    pub fn new(options: Options) -> Result<Self, Error> {
        // The handle owns all allocation on the native side of the boundary.
        let handle = NonNull::new(unsafe { asciichat_rust_v1_new() }).ok_or(Error::Native {
            operation: "renderer creation",
            code: -1,
        })?;
        let renderer = Self {
            handle,
            options,
            start: Instant::now(),
            packed_rgb: Vec::new(),
            raster: None,
        };
        renderer.configure(&renderer.options)?;
        Ok(renderer)
    }

    pub fn options(&self) -> &Options {
        &self.options
    }

    /// Validate a complete update. A rejected update leaves the current options
    /// and stabilization history intact. Successful changes affect the next frame.
    pub fn set_options(&mut self, options: Options) -> Result<(), Error> {
        if options != self.options {
            self.configure(&options)?;
            self.options = options;
        }
        Ok(())
    }

    /// Call when switching sources or seeking within a stream.
    pub fn reset_history(&mut self) {
        unsafe { asciichat_rust_v1_reset_history(self.handle.as_ptr()) };
    }

    /// Render UTF-8 text, with ANSI control sequences for color modes.
    pub fn render(&mut self, frame: RgbFrame<'_>) -> Result<&str, Error> {
        let (text, len) = self.render_raw(frame, true)?;
        // The returned buffer belongs to this renderer and is valid until the
        // next mutable borrow or drop. The native length excludes the NUL.
        std::str::from_utf8(unsafe { slice::from_raw_parts(text, len) }).map_err(Error::InvalidText)
    }

    /// Render the same cells into the native terminal rasterizer. Changes to
    /// viewport, font, or theme recreate the raster before drawing the frame.
    pub fn render_rgba(
        &mut self,
        frame: RgbFrame<'_>,
        options: &RasterOptions,
    ) -> Result<RgbaFrame<'_>, Error> {
        let Options {
            columns,
            rows,
            matrix,
            zalgo,
            ..
        } = self.options;
        if self.raster.as_ref().is_none_or(|raster| {
            raster.columns != columns
                || raster.rows != rows
                || raster.matrix != matrix
                || raster.options != *options
        }) {
            self.raster = Some(TerminalRasterizer::new(columns, rows, matrix, options)?);
        }
        let (text, len) = self.render_raw(frame, false)?;
        let raster = self.raster.as_mut().expect("raster was configured");
        // The text belongs to the separate render handle for the duration of the feed.
        raster.render_bytes(unsafe { slice::from_raw_parts(text, len) }, zalgo)
    }

    fn configure(&self, options: &Options) -> Result<(), Error> {
        let fields = NativeOptions {
            cols: i32::try_from(options.columns).map_err(|_| Error::InvalidOptions)?,
            rows: i32::try_from(options.rows).map_err(|_| Error::InvalidOptions)?,
            renderer: options.renderer as i32,
            color: options.color as i32,
            mode: options.mode as i32,
            fit: options.fit as i32,
            filter: options.filter as i32,
            backend: options.backend as i32,
            zalgo: i32::from(options.zalgo),
            dither: options.dither,
            stabilize: options.stabilize,
            matrix: options.matrix,
        };
        if options.zalgo > 10 {
            return Err(Error::InvalidOptions);
        }
        let (builtin, custom) = match &options.palette {
            Palette::Default => (0, None),
            Palette::Standard => (1, None),
            Palette::Blocks => (2, None),
            Palette::Digital => (3, None),
            Palette::Minimal => (4, None),
            Palette::Cool => (5, None),
            Palette::Braille => (7, None),
            Palette::Custom(value) => {
                if value.len() > 256 || value.chars().any(char::is_control) {
                    return Err(Error::InvalidOptions);
                }
                (
                    0,
                    Some(CString::new(value.as_str()).map_err(|_| Error::InvalidOptions)?),
                )
            }
        };
        // Native configure copies custom palette data before this CString dies.
        let code = unsafe {
            asciichat_rust_v1_configure(
                self.handle.as_ptr(),
                &fields,
                builtin,
                custom.as_ref().map_or(ptr::null(), |value| value.as_ptr()),
            )
        };
        if code == 0 {
            Ok(())
        } else {
            Err(Error::InvalidOptions)
        }
    }

    fn render_raw(
        &mut self,
        frame: RgbFrame<'_>,
        decorate: bool,
    ) -> Result<(*const u8, usize), Error> {
        let row_bytes = frame.width as usize * 3;
        let pixels = if frame.stride == row_bytes && !self.options.flip_x && !self.options.flip_y {
            frame.pixels
        } else {
            self.packed_rgb.clear();
            self.packed_rgb.reserve(row_bytes * frame.height as usize);
            let rows = frame.height as usize;
            for y in 0..rows {
                let row = if self.options.flip_y { rows - 1 - y } else { y };
                let start = row * frame.stride;
                let pixels = &frame.pixels[start..start + row_bytes];
                if self.options.flip_x {
                    for pixel in pixels.as_chunks::<3>().0.iter().rev() {
                        self.packed_rgb.extend_from_slice(pixel);
                    }
                } else {
                    self.packed_rgb.extend_from_slice(pixels);
                }
            }
            &self.packed_rgb
        };
        let timestamp = self.start.elapsed().as_nanos() as u64;
        let (mut text, mut len) = (ptr::null(), 0);
        // Pixels are borrowed only during this call. The returned pointer
        // belongs to the renderer and is consumed before another render.
        let code = unsafe {
            asciichat_rust_v1_render(
                self.handle.as_ptr(),
                pixels.as_ptr(),
                frame.width as i32,
                frame.height as i32,
                timestamp,
                decorate,
                &mut text,
                &mut len,
            )
        };
        check("ASCII rendering", code)?;
        Ok((text, len))
    }
}

impl Drop for RenderContext {
    fn drop(&mut self) {
        unsafe { asciichat_rust_v1_destroy(self.handle.as_ptr()) };
    }
}

fn check(operation: &'static str, code: i32) -> Result<(), Error> {
    if code == 0 {
        Ok(())
    } else {
        Err(Error::Native { operation, code })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn monochrome_output_contains_only_palette_bytes_and_line_breaks() {
        let mut pixels = vec![0; 16 * 8 * 3];
        for row in pixels.as_chunks_mut::<{ 16 * 3 }>().0 {
            row[8 * 3..].fill(255);
        }
        let frame = RgbFrame::new(&pixels, 16, 8).unwrap();
        let mut options = Options {
            columns: 32,
            rows: 2,
            renderer: Renderer::Luminance,
            palette: Palette::Custom(" @".into()),
            fit: Fit::Stretch,
            ..Options::default()
        };
        let mut renderer = RenderContext::new(options.clone()).unwrap();
        for renderer_kind in [Renderer::Luminance, Renderer::Glyph] {
            options.renderer = renderer_kind;
            renderer.set_options(options.clone()).unwrap();
            let bytes = renderer.render(frame).unwrap().as_bytes();
            assert!(bytes.contains(&b' '), "{renderer_kind:?}: {bytes:?}");
            assert!(bytes.contains(&b'@'), "{renderer_kind:?}: {bytes:?}");
            assert!(bytes.contains(&b'\n'), "{renderer_kind:?}: {bytes:?}");
            assert_eq!(bytes.len(), 2 * 32 + 1, "{renderer_kind:?}: {bytes:?}");
            assert!(
                bytes.iter().all(|byte| b" @\n".contains(byte)),
                "{renderer_kind:?}: {bytes:?}"
            );
        }
    }
}
