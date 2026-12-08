# Render ascii-chat frames from Rust

`ascii-chat` borrows RGB888 pixels from Rust memory and renders them in
process with ascii-chat's native luminance and glyph renderers. Use
`RenderContext::render` for ANSI text or `RenderContext::render_rgba` for an
RGBA8888 image of the terminal cells.

## Build and link

Install the repository's native dependencies, then build the shared library
from the same checkout as this crate. Run these commands from the repository
root.

```sh
cmake --preset default -B build -DBUILD_SHARED_LIBS=ON -DASCIICHAT_ENABLE_SANITIZERS=OFF
cmake --build build --target ascii-chat-shared
```

Cargo looks for the shared library or Windows import library in `build/lib`.
Set `ASCIICHAT_LIB_DIR` to its absolute directory for a different build or
installed SDK. Put the native runtime and its dependencies on the loader path
when running your Rust program. For an in-tree build, use
`$env:PATH = "$PWD\build\bin;$env:PATH"` on Windows,
`export LD_LIBRARY_PATH="$PWD/build/lib:${LD_LIBRARY_PATH:-}"` on Linux, or
`export DYLD_LIBRARY_PATH="$PWD/build/lib:${DYLD_LIBRARY_PATH:-}"` on macOS.

In another project's `Cargo.toml`, point the dependency to this checkout:

```toml
[dependencies]
ascii-chat = { path = "../ascii-chat/rust" }
```

## Render and update settings

```rust
use ascii_chat::{Color, Options, RenderContext, Renderer, RgbFrame};

fn render_frames(
    pixels: &[u8],
    width: u32,
    height: u32,
    mut present: impl FnMut(&str),
) -> Result<(), ascii_chat::Error> {
    let mut options = Options::default();
    let mut renderer = RenderContext::new(options.clone())?;
    let frame = RgbFrame::new(pixels, width, height)?;

    present(renderer.render(frame)?);
    options.renderer = Renderer::Luminance;
    options.color = Color::TrueColor;
    renderer.set_options(options)?;
    present(renderer.render(frame)?);
    Ok(())
}
```

Keep one renderer per stream and apply changes on its owning thread before the
next render. An input thread can send new `Options` over a channel. Update the
display with each returned frame. Frame pacing and terminal writes belong to
your application. The output borrows the renderer until the next mutable call.
Packed input can be borrowed directly. For padded camera buffers use
`RgbFrame::with_stride` with the byte pitch.

Options cover viewport size, glyph and luminance renderers, the four color
depths, foreground/background/half-block rendering, built-in and custom
palettes, stretch/contain/cover, horizontal and vertical mirroring, color
filters, luminance dithering, stabilization, Matrix rain, animated Zalgo, and
automatic or scalar backend selection.
Glyph matching uses an 8-by-8 sample grid per cell and requires glyph masks
for a custom palette. Half-block mode uses its own two-row sampling and glyphs.
The viewport limits below apply independently to each axis. The sampled
RGB888 workspace must also be smaller than 4 GiB, so the two per-axis limits
cannot be combined.

| Renderer or mode | Maximum columns | Maximum rows |
| ---------------- | --------------: | -----------: |
| Glyph            |           7,680 |        4,320 |
| Luminance        |          61,440 |       34,560 |
| Half-block       |          61,440 |       17,280 |

These limits apply to rendering cells. RGBA raster dimensions also depend on
font metrics and must fit the native terminal rasterizer.

Call `reset_history` if a new source or a seek interrupts a stabilized stream.
`RasterOptions` sets the raster font, point size and theme on the next RGBA
render. Font data can come from an `Arc<[u8]>`.

## ascii-cat example

```sh
cargo run --release --manifest-path rust/Cargo.toml --example ascii-cat
cargo run --release --manifest-path rust/Cargo.toml --example ascii-cat -- --output-file output.txt
cargo run --release --manifest-path rust/Cargo.toml --example ascii-cat -- --color --output-file ascii-cat.gif
cargo run --release --manifest-path rust/Cargo.toml --example ascii-cat -- --output-file ascii-cat.jpg --encoding png
cargo test --locked --manifest-path rust/Cargo.toml --all-targets
```

The default executable is `ascii-cat.exe` on Windows and `ascii-cat` on POSIX.
With the default Cargo target directory, the release executable is under
`rust/target/release/examples/`.

Each run fetches a random image from [Cataas](https://cataas.com/cat). Terminal
and text file output default to monochrome. Use `.txt` to save the frame as UTF-8
text, or `.jpg`, `.jpeg`, `.png`, or `.gif` to save an image. With no extension
the example writes PNG. Set `--encoding text|png|jpg|jpeg|gif` to override the
format while keeping the filename. If the extension and encoding differ,
`ascii-cat` warns and asks for confirmation when stdin and stdout are
terminals. With redirected stdin or stdout, or in recognized CI and agent
sessions, it warns and proceeds. With `--color`, text includes ANSI color
sequences. An animated source contributes its first image to the output.

## ascii-chat-discovery-rs example

Start a discovery call with a camera or a test pattern on the host. With a
local discovery service, pass the session string printed by the host:

```sh
cargo run --release --manifest-path rust/Cargo.toml --example ascii-chat-discovery-rs -- SESSION
```

Cargo builds `ascii-chat-discovery-rs.exe` on Windows and
`ascii-chat-discovery-rs` on POSIX.

The example uses a generated camera image and joins the call over the native
encrypted discovery connection. It exits after printing one verified composite
frame. Set `--acds-host` and `--acds-port` for another TCP service, or
`--acds-url` for a WebSocket service. Add `--direct-tcp` when the host was
started with `--no-webrtc --discovery-expose-ip`.

The library's `discovery::snapshot` accepts a borrowed RGB frame from any
source and returns the validated text and its cell dimensions. For local media,
`video::TestPattern` supplies reusable RGB or RGBA buffers, and
`TerminalRasterizer` draws a complete ANSI frame into an RGBA buffer. Typed
values such as `Renderer`, `Color`, and `options::PalettePreset` support
`as_str()`, `Display`, and `FromStr`.

## SDK modules

| Task                                                                    | Rust API                               |
| ----------------------------------------------------------------------- | -------------------------------------- |
| Render borrowed pixels and update options between frames                | `RenderContext`, `Options`, `RgbFrame` |
| Rasterize an ANSI frame, generate or transform pixels, and track a face | `TerminalRasterizer`, `video`, `face`  |
| Process PCM, encode or decode Opus, and render audio visualizations     | `audio`                                |
| Drive the session UI and audio/video lifecycle                          | `terminal`, `session`                  |
| Encode wire packets, validate ASCII frames, and inspect native errors   | `protocol`, `diagnostics`              |
| Parse Ed25519 keys and secure an application transport                  | `keys`, `client`, `peer`               |
| Signal a discovery session, perform handoff, or render a hosted call    | `discovery`, `host`                    |
