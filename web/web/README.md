# web.ascii-chat.com

Web-based clients for ascii-chat, providing browser access to mirror, client, and discovery modes.

## Overview

This is a React + Vite application that runs ascii-chat in the browser via WebAssembly. The core ascii-chat C code is
compiled to WASM using Emscripten, enabling real-time video chat with ASCII rendering directly in your browser.

## Stack

- **Vite+ (`vp`)** - Package manager, build tools, linting and tests
- **Vite** - Fast frontend build tool
- **React** - UI framework
- **Tailwind CSS** - Utility-first CSS
- **Emscripten** - C to WebAssembly compiler
- **TypeScript** - Type-safe JavaScript

## Development

### Screen sharing

On `/mirror`, `/client`, or `/discovery`, use **Share screen** beside **Upload
file** to choose a tab, window, or desktop. **Stop sharing** restores the
previous camera, file, or idle source. Cancelling the picker keeps the current
source; replacing it, ending capture in the browser, or leaving the page stops
the display tracks owned by that capture.

The picker requests audio. Whether an audio track is available depends on the
browser, operating system, selected source, and the picker's audio selection.
Captured audio drives the existing waveform and FFT visualizations in every
mode. Mirror never monitors captured screen audio locally, including when
speakers are enabled. Client and Discovery mix it with an optional microphone
into one C/WASM-processed Opus stream for the other participants. The microphone
and speaker controls use `MediaAudioControls` and `useMediaAudio` in all three
modes, with independent microphone, display-track, and playback ownership.

User-enabled Face Follow and its debug view remain available for display input.
C resolves automatic and explicit horizontal/vertical orientation. Local ASCII
conversion applies that choice in C; uploads use the same C option store and a
C pixel transform before either raw or compressed encoding. Canvas capture does
not mirror pixels in JavaScript.

Run the screen-sharing browser scenarios from `web/web` with
`ASCII_CHAT_TEST_BINARY` pointing to a compatible native executable:

```sh
vp exec playwright test --config tests/e2e/screen-sharing.config.ts
```

The live network scenarios use a 320x180 capture and a 15 FPS receive target
for functional media assertions; native transport tests cover throughput separately.
They use raw uploads by default. Set
`ASCII_CHAT_SCREEN_ENCODING=h264` to exercise the same two-participant checks
through the browser's H.264 encoder; the test verifies the selected codec.
This requires a browser/device that supports the requested WebCodecs configuration;
bundled Chromium on the current Windows validation host rejects that configuration.

The tests replace only the picker with real canvas/video and Web Audio streams.
They exercise the C renderer, audio worker/Opus processing, native servers, and
two browser participants per network mode. Screenshots and initialization/audio JSON
evidence are test artifacts, not tracked repository assets. The browser CI suite
also exercises display Face Follow using fixtures generated from the repository
root with `uv run --project tests/ascii_chat_tests --frozen python tests/scripts/create_face_follow_fixture.py`.

### Local media in Mirror

Use **Upload file** on `/mirror` to select or drop a video, animated GIF, or
still image. Files remain in the browser. The browser decodes video and plays
its synchronized audio; captured pixels go through the same C/WASM ASCII
renderer as the webcam. Videos play once and hold their last frame; GIFs retain their looping animation.
Pause/Play and Restart control the file. Toggle Media Playback (or `[`) switches
to the webcam/animation and back, preserving the file position and pause intent.
Video also has mute and volume controls. Stop, replacement, and navigation
release the media and cancel pending conversion. Files are not restored after
refresh; select the file again.

Video conversion streams fragmented MP4 into the browser's media buffer. Playback
starts once a conservative reserve is ready (at least three seconds, or the
whole clip for shorter media). The reserve grows when measured conversion is
slower than realtime. If conversion later slows, video and audio pause together
and resume after refilling. The UI shows seconds ready while conversion continues.
This cannot guarantee uninterrupted playback on every device or scene complexity.
The completed output is retained for explicit restart, capped at 128 MB; browsers
without compatible MediaSource support or files with unknown duration use the
complete-file conversion path.

MP4 and WebM audio tracks are inspected locally before playback. Known supported
audio codecs play directly; unknown or unsupported audio is converted to AAC.
This inspection also loads the converter and has the same 256 MB input limit. AVI, MKV, MOV,
MPEG, WMV, FLV, and other unsupported browser codecs use a lazy-loaded,
same-origin FFmpeg WASM worker to convert the first video and optional first
audio track to H.264/AAC MP4. This includes MPEG-4 Part 2/MP3 and MJPEG/PCM
AVI files. Conversion finishes before playback, can be cancelled, and is
limited to 256 MB input because it uses browser memory. Large files are better
converted to MP4/WebM locally. The converter fits video within 1280x720;
file capture scales to the ASCII grid (four input pixels per column, bounded
between 320 and 1280 pixels). Video-frame notifications drive capture, capped by
the configured FPS; the counter measures presented media frames, excluding UI
redraws. Actual throughput is limited by the browser and device. Corrupt files or
codecs missing from the decoder produce an error, not a silent fallback.

PNG, JPEG, WebP, AVIF, and BMP use browser image decoding. GIF uses explicit
frame timing and disposal/compositing (drawing an animated HTML image to a
canvas would freeze at its first frame). Transparent images composite onto
black. GIF logical dimensions are limited to 16 megapixels.

Synthetic fixtures in `tests/fixtures/media` contain moving patterns and a
440 Hz audio tone. Regenerate them with `node tests/fixtures/media/generate.mjs`
using native FFmpeg. The converter is `@ffmpeg/ffmpeg` (MIT) with the pinned
`@ffmpeg/core` build (GPL-2.0-or-later); upstream source and build instructions:
https://github.com/ffmpegwasm/ffmpeg.wasm/tree/n0.12.10.

### Setup

```bash
vp install
```

### Running Locally

```bash
vp dev
# It will print the dev url then livereload and refresh the page as you hack
```

### Building

```bash
vp run build
```

Builds the application to `dist/` for production.

### WASM Building

The WASM modules (mirror-web and client-web) are built automatically during the main build process:

```bash
vp run wasm:build
```

This invokes Emscripten to compile `src/web/mirror.c` and the browser client/network sources to WebAssembly modules and places them in
`src/wasm/dist/`.

**Prerequisites:** Emscripten must be installed (`brew install emscripten` on macOS, `pacman -S emscripten` on Arch,
etc).

Activate the Emscripten SDK environment, then configure from the repository root:

```bash
cmake --preset default -B build -DBUILD_WASM=ON
cmake --build build --target mirror-web client-web
```

All platforms use the same CMake targets and default `../../build` directory.
CMake keeps the Emscripten build in `build/web`, separate from the native
compiler's cache. The activated SDK must supply its matching LLVM, Binaryen,
Python, and Node tools. `ASCII_CHAT_WASM_BUILD_DIR` overrides the configured
build directory when needed.

PCRE2 and Opus use their upstream CMake projects as targets in the WASM
Ninja build. They inherit the Emscripten toolchain and build static libraries
without running Autotools or GNU Make. Their source trees are separate from
the Autotools sources used by other build variants; objects and generated
headers live in the configured build directory.

Libsodium uses an out-of-source Autotools build driven by CMake. On Windows,
install MSYS2 and run `pacman -S --needed base-devel` in its shell. CMake finds
MSYS2 in its default installation, Scoop, vcpkg's downloaded tools, or PATH.
For another location, pass `-DASCIICHAT_MSYS2_ROOT=D:/tools/msys64` to CMake,
or set the `MSYS2_ROOT` environment variable.
Configure, build, and install all use Bash and Make from that installation,
with its Unix tools first on PATH and the selected Emscripten compiler next.
There is no `SHELL` override. Linux and macOS use their system Autotools tools.

To check the dependency integration independently of the browser, build and
run its smoke test from the repository root:

```bash
cmake --build build/web --target wasm-dependencies --parallel
ctest --test-dir build/web -R '^wasm-dependencies$' --output-on-failure
```

For a separate, clean dependency build, use the same test as a standalone
project with the repository's Emscripten toolchain file (CMake 3.30 or newer).
There is no need to invoke `emcmake` or `emmake` from the shell:

```bash
cmake -S tests/wasm/dependencies -B build/wasm-dependencies -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/toolchains/Emscripten.cmake"
cmake --build build/wasm-dependencies --parallel
ctest --test-dir build/wasm-dependencies --output-on-failure
```

The test runs libsodium hashing against a known BLAKE2b digest, a Unicode
PCRE2 capture, and an Opus audio encode/decode round trip under Node via
CMake's Emscripten emulator.

Local builds copy both modules into `src/wasm/dist` and `public/wasm`.
Publish updated site modules from the repository root with
`bash scripts/web-release-assets.sh --update`. Vercel downloads the verified
bundle from the GitHub [build-tools release](https://github.com/zfogg/ascii-chat/releases/tag/build-tools).
For local use, run `node web/web/scripts/wasm-build.mjs --download-release`
from the repository root. A SHA-256 manifest checks artifact bytes, binding
declarations, and the local C sources. Commit binding declaration changes when
the bindings change and keep regenerated site modules out of Git commits.

The web client and its workers load a versioned artifact directory derived
from the manifest. Previous artifact sets remain in `public/wasm` across local
rebuilds so an open page keeps using matching JavaScript and WASM files.

## Network video encoding

Both `/client` (WebSocket) and `/discovery` (WebRTC) accept `?codec=`:

- `hevc`: require browser HEVC/H.265 encoding. `h265` is an alias.
  If the browser/device cannot encode the requested configuration, capture stops
  with a visible error and a suggestion to use `?codec=raw`. It never silently
  sends raw frames for an explicit HEVC request.
- `h.264`: require browser AVC/H.264 encoding. `h264`, `avc`, and `x264` are aliases (case-insensitive). The native host must include the H.264 network decoder from this change.
- `raw`: send RGB24 pixel frames without invoking WebCodecs.
- `auto` (default): try HEVC, then H.264, then raw pixels. Runtime encoder failures advance through the same order. Explicit codec choices never silently fall back.

Examples: `/client?codec=hevc` and `/discovery?codec=raw&session=blue-mountain-tiger`.
Invalid values show an error. Mirror mode is local and does not use this setting.
Compressed-video support is detected with `VideoEncoder.isConfigSupported` for the actual
size/frame rate and Annex B output; having HEVC playback support is insufficient.
The browser sends compressed camera pixels to the native host, which decodes
and renders ASCII. Return traffic remains ASCII frames.

Device setup includes a **Video encoding** selector containing the codecs this browser can encode. It initially selects the best available codec. `useVideoEncodings()` shares capability probing, the supported list, the best/current selection, and encoder creation between the connection, capture, and modal paths.

Selection precedence is `?codec=` > saved preference > automatic. Pressing **Done** after changing the selector saves `ascii-chat.video-encoding` in local storage and updates the URL. Opening the modal, accepting its unchanged selection, cancelling, and visiting a URL override do not save an encoding. Removing the query override restores the saved preference. A saved or forced codec that becomes unavailable produces an error instead of silently changing the preference.

Live browser video uses WebCodecs to encode and decode H.264 and HEVC. Browser
discovery hosts probe decoder support separately and advertise the formats they
can receive. Native hosts decode Annex B streams with FFmpeg. The ascii-chat
WASM modules link no software video codecs. The separate Mirror file converter
described above loads its own FFmpeg WASM only for local media processing.

The upload encoder requests keyframes on startup, every 60 encoded frames, and
when recreated for a size/frame-rate change. Transport congestion skips input
frames before encoding; encoded delta frames stay ordered. Camera restart or
reconnection creates a fresh encoder. Unsupported browsers retain raw uploads.

For real Chrome/native integration coverage, configure a native binary and run:

```powershell
$env:ASCII_CHAT_TEST_BINARY = 'C:/path/to/ascii-chat.exe'
# Select a reachable LAN interface for local native WebRTC on Windows.
$env:ASCII_CHAT_TEST_HOST = '192.168.1.100'
vp exec playwright test --config playwright.encoding.config.ts
```

The suite starts its own native server and discovery service, uses moving
synthetic camera input with real codecs/transports, and checks changing returned
ASCII and actual canvas pixels, packet types, upload volume, restart, resize,
HEVC/H.264/raw fallback, startup/runtime errors, and modal/URL/storage precedence.
HEVC tests require a device with an available HEVC encoder and do not skip when
it is unavailable. Failure tests deliberately remove WebCodecs, reject its
configuration probe, or inject an encoder failure.

## Discovery and WebRTC

Open `/discovery`, enter a native host's session name, and join. Connection
settings include STUN/TURN URLs, Connection route (Automatic or Relay only),
and optional TURN username/password overrides. The discovery WebSocket URL is
shown beside the session name. Leave both TURN credential fields blank to use
credentials supplied by discovery; custom credentials take precedence. Relay
only requires an authenticated TURN server and prohibits direct ICE paths.

Native discovery supports the same settings through `--webrtc-relay-only`,
`--turn-servers`, `--turn-username`, and `--turn-credential`, with corresponding
`ASCII_CHAT_*` environment variables and config fields. Omit
`--webrtc-relay-only` for automatic routing. Relay-only discovery never falls
back to TCP. Native servers support TURN overrides and relay-only mode when
started with `--discovery`; direct TCP client mode cannot use relay-only routing.
Credentials default to empty in both debug and release builds; native overrides
must supply both values, each at most 127 UTF-8 bytes. TURN authentication does
not change the session password. Credentials are kept out of browser URLs and
browser persistent storage.

The client signs
its ACDS join with an ephemeral identity, exchanges SDP and ICE candidates, and
sends ACIP video and Opus audio over an ordered WebRTC data channel. Enable the
microphone separately; disconnect stops camera and microphone tracks.

Plain `ws://` connections use ascii-chat encryption by default. `wss://` uses
TLS by default, and WebRTC uses DTLS. Transport encryption does not replace
password or identity authentication. Sessions requiring a verified long-term
browser identity are currently rejected with an explanatory error.

Phone access requires HTTPS, WSS signaling, and COOP/COEP headers for shared
WASM memory. Serve `Cross-Origin-Opener-Policy: same-origin` and
`Cross-Origin-Embedder-Policy: require-corp`. Configure reachable STUN/TURN
services and native host ICE settings. If TLS terminates at a proxy forwarding
to a plain native WS listener, configure that trusted upstream consistently:
the native listener otherwise expects the custom handshake. A direct native
WSS listener automatically uses TLS-only for sessions without password/key
requirements. Avoid caching fixed-name WASM files across deployments.

The native integration test uses a running host and discovery service:
`ASCII_CHAT_TEST_SESSION=<session> vp exec playwright test tests/e2e/webrtc-native.spec.ts`.
Its local signaling endpoint is `ws://127.0.0.1:28227`; it tests frames,
microphone controls, sustained connection and disconnect with fake media.

## Project Structure

```
src/               # Website source code
├── pages/              # Route pages (Mirror, Client, Discovery)
├── components/         # Reusable React components
├── wasm/               # WASM module integration and types
├── hooks/              # Custom React hooks
├── styles/             # Tailwind CSS + custom styles
└── App.tsx             # Main application component
scripts/            # Build and deployment scripts
└── build.sh            # Builds WASM, runs type checking, linting, and Vite
```

## Deployment

The application deploys to Vercel through the `deploy-web-web` release branch.

Run `dprint fmt .` to format the app and `vp check --no-fmt` to check types and
lint. The optional repository pre-commit hook checks dprint formatting on
staged files. Vite validates the WASM bundle when serving or building the app.

## Shared Dependencies

This project uses the `@ascii-chat/shared` package from `../packages/shared` for common types and utilities.

## Browser Support

Modern browsers with WebAssembly support (Chrome, Firefox, Safari, Edge).

## Troubleshooting

Q: **WASM build fails with "emcc: command not found"**?
A: Install Emscripten.

## License

Same as ascii-chat (see root repository).

Connection encryption and authentication follow the [shared C security policy](../../docs/crypto-policy.md). Keys with explicit no-encrypt authenticate without ACIP payload encryption. Passwords enable ACIP encryption by default, including over WSS.
