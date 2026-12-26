# ascii-chat renderer for JavaScript

The `ascii-chat` package exports `CanvasRenderer`, which converts RGBA frames to ANSI ASCII art with the same
libasciichat renderer as the browser client. It also rasterizes that art to a
canvas, renders audio waveforms and FFTs, and generates animated test patterns.
It has no network connection to ascii-chat servers.

```ts
import {
  ColorMode,
  createRenderer,
  RenderMode,
  TextRenderer,
} from "ascii-chat";

const renderer = await createRenderer();
renderer.configure({
  width: 80,
  height: 40,
  color_mode: ColorMode.Truecolor,
  render_mode: RenderMode.HalfBlock,
  renderer: TextRenderer.Glyph,
  stabilize: true,
});
const rgba = renderer.testPattern(320, 240, 1, performance.now());
const art = renderer.render(rgba, 320, 240);
renderer.draw(document.querySelector("canvas")!, art, 80, 40);
// art is a JavaScript-owned ANSI string; you can instead use any terminal,
// parse it yourself, or send it to your own rendering code.
renderer.dispose();
```

## Serving the WASM asset from Node

The Node-only `ascii-chat/node` entry point loads the packaged WASM binary and
returns a response body plus headers:

```ts
import { getRendererWasm } from "ascii-chat/http/node";

const { body, headers } = await getRendererWasm();
for (const [name, value] of Object.entries(headers)) {
  response.setHeader(name, value);
}
response.end(body);
```

The helper includes `Content-Type: application/wasm`, an immutable cache policy,
the binary length, and `Cross-Origin-Resource-Policy: cross-origin` for pages
using cross-origin isolation.

Call `render` for every input frame; it accepts tightly packed RGBA bytes as a
`Uint8Array` or `Uint8ClampedArray` and copies them into WASM. Alpha is ignored.
`draw` uses libvterm and FreeType to paint to a 2D canvas; it retains its raster
renderer across calls. Pass matching output columns and rows to `draw` and the
`width` and `height` options. Pass a stable source identity as the optional fifth
argument to `render` when switching cameras or media; changing that identity
automatically clears the temporal stabilizer. Dimension, renderer, render-mode,
and palette changes also clear it. Call `reset()` after a seek or other
discontinuity within the same source. `dispose()` releases the frame,
test-pattern, raster, and Embind-owned session.
The session destructor performs the native cleanup; `dispose()` is safe to call
more than once. Each `createRenderer()`
creates an independent module. Do not use a disposed renderer.

## Settings and effects

`renderer.options.read()` returns `{revision, values}`. `configure(values)` or
`renderer.options.patch(values, expectedRevision)` applies the same validated
runtime settings used by the browser client; `expectedRevision` is optional.
The constants and palettes are also available from `ascii-chat/options`.
Patches are JavaScript objects, validated and committed atomically in C. A bad
field or stale revision leaves the entire state unchanged.
Custom palettes are limited to 255 UTF-8 bytes by the native options buffer.
Use `renderer.options.palette("custom", " .:-=+*#%@")` for a custom palette,
or select `standard`, `blocks`, `digital`, `minimal`, or `cool`. Options
include `width`, `height`, `color_mode`, `render_mode`, `renderer`,
`color_filter`, `flip_x`, `flip_y`, `stabilize`, `fps`, `matrix_rain`, `zalgo`,
`waveform`, and `fft`. `ColorMode`, `RenderMode`, `TextRenderer`, and
`ColorFilter` export the corresponding numeric constants. The options API
exposes the shared runtime option registry; options unrelated to rendering do
not add capture, media decoding, or networking to this package.

For visualizations, submit mono samples and render the selected visualization:

```ts
renderer.configure({ waveform: true, fft: false });
renderer.submitAudio(samples); // Float32Array, media source by default
const waveform = renderer.renderAudio(80, 40);
renderer.configure({ waveform: false, fft: true });
const spectrum = renderer.renderAudio(80, 40);
```

Pass `"microphone"` as the last argument to use its separate audio history.
Matrix rain and rainbow filtering advance when frames are rendered. The package
can schedule frames for you with `startRenderLoop({ fps, getFrame, onFrame })`.
`getFrame` supplies application-owned pixels and dimensions; `onFrame` receives
the rendered ANSI text. Stop the returned handle when the component unmounts.
Passing `fps: 0` follows the browser animation cadence.

## Browser requirements and hosting

The module uses WASM SIMD and pthreads. Serve the page with
`Cross-Origin-Opener-Policy: same-origin` and
`Cross-Origin-Embedder-Policy: require-corp`, and serve the WASM as
`application/wasm`. Cross-origin resources must also satisfy COEP. Use HTTPS
(or localhost) for the browser's secure-context APIs. The ESM loader resolves
`renderer.wasm` relative to its generated `renderer.js`. If a bundler or CDN
moves that asset, provide `createRenderer({ locateFile })` and return its URL
for `renderer.wasm`; make the generated JS accessible for pthread workers too.
The package targets browsers and workers, while `draw` specifically needs an
HTML canvas on the main thread.

## Building and testing

The package also exports `ascii-chat/options` for the native options contract,
`ascii-chat/react` for the canvas and raster worker, `ascii-chat/video` for
renderer and capture hooks, and `ascii-chat/wasm` for the client and mirror WASM
adapters. The client and mirror adapters load the application's matching
`client` and `mirror` bundles. The standalone `createRenderer()` API loads
the renderer WASM shipped in this package.

- [Video example](examples/simple) renders camera, screen, and file pixels and
  tests H.264 and HEVC when the browser supports those codecs.
- [Networking example](examples/network) uses `ascii-chat/network` to send an
  ACIP packet through `SocketBridge` or `WebRTCBridge`. For full ACIP sessions,
  use `ClientConnection` or `WebRTCSession`.
- [Crypto example](examples/crypto) uses `ascii-chat/crypto` to inspect Ed25519
  keys with a React hook and a WASM worker.

Bundled apps can import `ascii-chat/network.js` and `ascii-chat/network.wasm` as
asset URLs and pass them to `configureNetworkWasm` before starting a session.
Use the corresponding `ascii-chat/crypto.js` and `ascii-chat/crypto.wasm` URLs
with `configureCryptoWasm` before inspecting keys. These WASM builds use shared
memory, so serve the apps with `Cross-Origin-Opener-Policy: same-origin` and
`Cross-Origin-Embedder-Policy: require-corp`. The `ascii-chat/util` entry
exports the shared `loadWasmModule` and `WorkerRequests` helpers.

### Render a frame

```ts
import { renderAscii } from "ascii-chat";
import { ColorMode, RenderMode, TextRenderer } from "ascii-chat/options";

const text = await renderAscii(rgbaPixels, pixelWidth, pixelHeight, {
  options: {
    width: 80,
    height: 30,
    renderer: TextRenderer.Glyph,
    render_mode: RenderMode.Foreground,
    color_mode: ColorMode.Truecolor,
  },
});
```

The input is tightly packed RGBA. The same function accepts luminance, half-block
and background modes, and custom palettes through the options API. Use
`CanvasRenderer` for repeated frames and temporal stabilization.

### Capture and codecs

- `ascii-chat/video` exports `probeVideoCodecs(width, height, fps)` and
  `openVideoSource(input)` for webcam, file, and screen capture. Use
  `source.pixels()` for RGBA or `source.frame()` for WebCodecs. Close the frame
  after submitting it, and close the source to release the capture.
- `VideoUploadEncoder` produces H.264 or HEVC Annex B chunks.
  `AnnexBVideoDecoder` accepts those chunks and returns RGBA for
  `CanvasRenderer.render` or `renderAscii`. Encoding support is specific to the
  requested size and frame rate. The decode probe opens each codec with a sample.
- `ascii-chat/video` exports `useVideoCodecs` and `useVideoSource`. Start a
  screen capture directly from a user gesture.

See the [React capture example](examples/simple/README.md) for raw and compressed
video flowing into the WASM renderer.

Configure the repository's Emscripten build as described in the main WASM
build guide, then build `renderer-web`, `client-web`, and `crypto-web` (the parent build exposes these targets too). Install the root workspace dependencies with `vp install --frozen-lockfile`. In this directory:

```sh
cmake --build ../../../build-wasm --target renderer-web client-web crypto-web
# Set ASCII_CHAT_WASM_ARTIFACT_DIR to an absolute path for another build dir.
vp run build
npm test
npm run test:package
npm pack --dry-run
```

The build copies the renderer, client, and crypto WASM assets from the build tree to
ignored `dist/`, alongside compiled TypeScript and declarations. The npm pack
includes those generated files; none are committed. The package test installs the tarball in a clean
project and checks both JavaScript imports and TypeScript declarations. Tests serve the package
from an isolated local HTTP server and render a test pattern through WASM to a
canvas for 120 animation frames, in addition to mode and visualization checks.
`CHROME_PATH` can select a locally installed Chromium executable.

The project license is available in the repository. Third-party dependencies
are subject to their respective upstream licenses.

For bundlers that relocate dependencies, explicitly copy both generated assets
and pass their URLs (for example, with Vite's `?url` asset imports):

```ts
import rendererUrl from "ascii-chat/renderer.js?url";
import wasmUrl from "ascii-chat/renderer.wasm?url";
const renderer = await createRenderer({
  moduleUrl: rendererUrl,
  locateFile: (
    path,
    prefix,
  ) => (path.endsWith(".wasm") ? wasmUrl : prefix + path),
});
```

You can also pass explicit asset URLs directly:

```ts
const renderer = await createRenderer({
  moduleUrl: "/assets/renderer.js",
  wasmUrl: "/assets/renderer.wasm",
  workerUrl: "/assets/renderer.worker.js",
});
```

## Serving the WASM asset

The Node entry point provides both a standard Fetch response and adapters for
common Node-style response objects:

```ts
import {
  rendererWasmHandler,
  rendererWasmResponse,
  sendRendererWasm,
  sendRendererWasmFastify,
  setRendererWasmKoa,
  writeRendererWasm,
} from "ascii-chat/http/node";

// Fetch/Bun/Hono/Next route handlers
export const GET = rendererWasmHandler;

// node:http, or any response with setHeader() and end()
await writeRendererWasm(response);

// Express-compatible response objects
await sendRendererWasm(res);

// Fastify-compatible reply objects
await sendRendererWasmFastify(reply);

// Koa-compatible contexts
await setRendererWasmKoa(ctx);
```

Each framework subpath also exports `rendererWasmHandler`, which delegates to
the corresponding response helper and can be passed directly to route APIs.

All helpers set `Content-Type: application/wasm`, `Content-Length`, immutable
caching, and `Cross-Origin-Resource-Policy: cross-origin`.

## Settings and crypto dialogs

`AsciiChatProvider` shares native `AsciiChatOptions`, crypto settings, and device preferences between React consumers. The dialogs read and update that context when their controlled props are omitted. The provider holds state in memory; applications choose how and when to persist keys and device preferences.

```tsx
import type { CanvasRenderer } from "ascii-chat";
import {
  AsciiChatProvider,
  AsciiChatSettingsModal,
  useAsciiChatContext,
} from "ascii-chat/react";
import "ascii-chat/modals.css";

function Settings(
  { renderer, open, close }: {
    renderer: CanvasRenderer;
    open: boolean;
    close: () => void;
  },
) {
  const { setOptions } = useAsciiChatContext();
  return (
    <AsciiChatSettingsModal
      open={open}
      onClose={close}
      mode={2}
      onChange={(_next, patch) =>
        setOptions(renderer.options.patch(patch).values)}
    />
  );
}

// Wrap the application that owns the renderer:
// <AsciiChatProvider initialOptions={renderer.options.read().values}><Settings ... /></AsciiChatProvider>
```

In a Vite application, React consumers can import the ready-made dialogs from `ascii-chat/react` and their styles from `ascii-chat/modals.css`. The settings dialog can also be controlled directly: `onChange` receives the updated native options and a patch of only the edited fields. Apply the patch to any libasciichat WASM module with `Options.patch`, `RuntimeOptionsStore.applyPatch`, or `CanvasRenderer.configure`. `AsciiChatOptions` is exported from `ascii-chat`, `ascii-chat/options`, `ascii-chat/wasm`, `ascii-chat/network`, and `ascii-chat/react`; option names and numeric enum values match the native registry. Its default theme is green; use `theme="light"` or `theme="dark"` for yellow accents, or override the `--ascii-chat-*` CSS variables on the dialog.

```tsx
import type { CanvasRenderer } from "ascii-chat";
import {
  configureCryptoWasm,
  DEFAULT_CRYPTO_SETTINGS,
} from "ascii-chat/crypto";
import cryptoModuleUrl from "ascii-chat/crypto.js?url";
import cryptoWasmUrl from "ascii-chat/crypto.wasm?url";
import {
  AsciiChatCryptoModal,
  type AsciiChatOptions,
  AsciiChatSettingsModal,
} from "ascii-chat/react";
import { useState } from "react";
import "ascii-chat/modals.css";

configureCryptoWasm({
  moduleUrl: new URL(cryptoModuleUrl, location.href).href,
  wasmUrl: new URL(cryptoWasmUrl, location.href).href,
});

function Controls({ renderer }: { renderer: CanvasRenderer }) {
  const [settingsOpen, setSettingsOpen] = useState(false);
  const [cryptoOpen, setCryptoOpen] = useState(false);
  const [settings, setSettings] = useState<AsciiChatOptions>(
    () => renderer.options.read().values,
  );
  const [crypto, setCrypto] = useState(DEFAULT_CRYPTO_SETTINGS);
  return (
    <>
      <button onClick={() => setSettingsOpen(true)}>Settings</button>
      <button onClick={() => setCryptoOpen(true)}>Crypto</button>
      <AsciiChatSettingsModal
        open={settingsOpen}
        onClose={() => setSettingsOpen(false)}
        config={settings}
        onChange={(_next, patch) => {
          setSettings(renderer.options.patch(patch).values);
        }}
        mode={2}
        theme="light"
      />
      <AsciiChatCryptoModal
        open={cryptoOpen}
        onClose={() => setCryptoOpen(false)}
        settings={crypto}
        onSave={(next) => {
          setCrypto(next);
          setCryptoOpen(false);
        }}
      />
    </>
  );
}
```

The [simple example](examples/simple/) applies settings to its renderer; the [crypto example](examples/crypto/) inspects a verification key selected in the crypto dialog.
