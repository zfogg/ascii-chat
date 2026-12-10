# Media capture and rendering example

This React example captures a webcam, a local video file, or the screen with
`useVideoSource`. It renders raw pixels with `CanvasRenderer` and uses
`renderAscii` for snapshots. Select Glyph or Luminance in the options, and use
`useVideoCodecs` to find supported H.264 and HEVC configurations. Choosing a
codec sends frames through an Annex B encoder and decoder before rendering
the decoded pixels.

Build and pack the current ascii-chat package, then install that tarball before
starting this example. The published 0.2.2 release does not include the modal
exports used here.

```sh
npm install
npm install --no-save /path/to/ascii-chat-package.tgz
npm run dev
```

Use Chromium and grant the requested capture permission.

```sh
npx playwright install chromium
npm test
```

The tests cover webcam pixels, local file decoding, simulated screen capture,
the one-shot renderer, and H.264 and HEVC round trips on supported devices.
`CHROME_PATH` can select a system Chromium.
