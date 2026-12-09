# Media capture and rendering example

This React example captures a webcam, a local video file, or the screen with
`useVideoSource`. It renders raw pixels with `CanvasRenderer` and uses
`renderAscii` for snapshots. Select Glyph or Luminance in the options, and use
`useVideoCodecs` to find supported H.264 and HEVC configurations. Choosing a
codec sends frames through an Annex B encoder and decoder before rendering
the decoded pixels.

```sh
npm install
npm run dev
```

Use Chromium and grant the requested capture permission. To test a local
package, use `npm install --no-save /path/to/ascii-chat-0.2.2.tgz` before
starting the development server.

```sh
npx playwright install chromium
npm test
```

The tests cover webcam pixels, local file decoding, simulated screen capture,
the one-shot renderer, and H.264 and HEVC round trips on supported devices.
`CHROME_PATH` can select a system Chromium.
