use std::ffi::{c_char, c_int};

pub(crate) enum NativeRenderer {}
pub(crate) enum NativeRaster {}

#[repr(C)]
pub(crate) struct NativeOptions {
    pub cols: i32,
    pub rows: i32,
    pub renderer: i32,
    pub color: i32,
    pub mode: i32,
    pub fit: i32,
    pub filter: i32,
    pub backend: i32,
    pub zalgo: i32,
    pub dither: bool,
    pub stabilize: bool,
    pub matrix: bool,
}

unsafe extern "C" {
    pub fn asciichat_rust_v1_new() -> *mut NativeRenderer;
    pub fn asciichat_rust_v1_destroy(renderer: *mut NativeRenderer);
    pub fn asciichat_rust_v1_configure(
        renderer: *mut NativeRenderer,
        opts: &NativeOptions,
        builtin: c_int,
        custom: *const c_char,
    ) -> c_int;
    pub fn asciichat_rust_v1_reset_history(renderer: *mut NativeRenderer);
    pub fn asciichat_rust_v1_render(
        renderer: *mut NativeRenderer,
        pixels: *const u8,
        width: c_int,
        height: c_int,
        timestamp: u64,
        decorate: bool,
        text: &mut *const u8,
        length: &mut usize,
    ) -> c_int;
    pub fn asciichat_rust_v1_raster_new(
        cols: c_int,
        rows: c_int,
        points: f64,
        theme: c_int,
        font: *const c_char,
        data: *const u8,
        size: usize,
        out: &mut *mut NativeRaster,
    ) -> c_int;
    pub fn asciichat_rust_v1_raster_feed(
        raster: *mut NativeRaster,
        text: *const u8,
        length: usize,
        zalgo: c_int,
        rgba: &mut *const u8,
        width: &mut c_int,
        height: &mut c_int,
        stride: &mut c_int,
    ) -> c_int;
    pub fn asciichat_rust_v1_raster_destroy(raster: *mut NativeRaster);
}
