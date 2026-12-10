import Convert from "ansi-to-html";
import {
  CanvasRenderer,
  colorFilterValues,
  colorModeValues,
  defaultBrowserSettings,
  paletteTypes,
  renderAscii,
  RenderMode,
  TextRenderer,
} from "ascii-chat";
import { AsciiChatSettingsModal } from "ascii-chat/react";
import "ascii-chat/modals.css";
import rendererUrl from "ascii-chat/renderer.js?url";
import rendererWasm from "ascii-chat/renderer.wasm?url";
import { AnnexBVideoDecoder, useVideoCodecs, useVideoSource, VideoUploadEncoder } from "ascii-chat/video";
import React, { useEffect, useRef, useState } from "react";
import { createRoot } from "react-dom/client";
import "./style.css";

const ansi = new Convert({ escapeXML: true });

const init = {
  moduleUrl: rendererUrl,
  locateFile: (name, prefix) => name.endsWith(".wasm") ? rendererWasm : prefix + name,
  pthreadPoolSize: 0,
};

function App() {
  const { source, start, stop, error: captureError } = useVideoSource();
  const [settingsOpen, setSettingsOpen] = useState(false);
  const [uiSettings, setUiSettings] = useState({
    width: 64,
    height: 24,
    targetFps: 30,
    colorMode: "none",
    colorFilter: "none",
    palette: "standard",
    renderer: "glyph",
  });
  const [codec, setCodec] = useState("raw");
  const [rendererType, setRendererType] = useState(TextRenderer.Glyph);
  const [mode, setMode] = useState(RenderMode.Foreground);
  const [error, setError] = useState(null);
  const [snapshot, setSnapshot] = useState("");
  const output = useRef(null);
  const capabilities = useVideoCodecs(source?.video.videoWidth, source?.video.videoHeight, 30);
  const settings = {
    width: uiSettings.width,
    height: uiSettings.height,
    fps: uiSettings.targetFps,
    renderer: rendererType,
    render_mode: mode,
    color_mode: colorModeValues[uiSettings.colorMode],
    color_filter: colorFilterValues[uiSettings.colorFilter],
    palette_type: paletteTypes[uiSettings.palette],
    palette_custom: uiSettings.paletteChars ?? defaultBrowserSettings.paletteChars,
    palette_explicit: uiSettings.paletteExplicit ?? false,
    stabilize: uiSettings.stabilize ?? defaultBrowserSettings.stabilize,
    flip_x: uiSettings.flipX ?? false,
    flip_y: uiSettings.flipY ?? false,
    matrix_rain: Boolean(uiSettings.animationEnabled && uiSettings.animation === "matrix"),
    waveform: Boolean(uiSettings.animationEnabled && uiSettings.animation === "waveform"),
    fft: Boolean(uiSettings.animationEnabled && uiSettings.animation === "fft"),
    zalgo: uiSettings.zalgo ?? 0,
  };

  useEffect(() => {
    if (!source) return;
    let active = true;
    let renderer, encoder, decoder, handle;
    const fail = (error) => {
      if (active) setError(String(error));
    };
    const draw = ({ pixels, width, height }) => {
      if (!active) return;
      output.current.innerHTML = ansi.toHtml(renderer.render(pixels, width, height));
      output.current.dataset.codec = codec;
    };
    setError(null);
    void (async () => {
      const created = await CanvasRenderer.create(init);
      if (!active) {
        created.dispose();
        return;
      }
      renderer = created;
      renderer.configure(settings);
      if (codec !== "raw") {
        decoder = new AnnexBVideoDecoder(draw, fail);
        encoder = new VideoUploadEncoder((chunk) => decoder.decode(codec, chunk), codec);
        await encoder.initialize(source.video.videoWidth, source.video.videoHeight, uiSettings.targetFps);
      }
      let lastFrame = 0;
      function tick(time = performance.now()) {
        if (!active || source.video.ended) return;
        handle = requestAnimationFrame(tick);
        if (
          source.video.readyState < HTMLMediaElement.HAVE_CURRENT_DATA || time - lastFrame < 1000 / uiSettings.targetFps
        ) return;
        lastFrame = time;
        try {
          if (encoder) {
            const frame = source.frame();
            try {
              encoder.encode(frame);
            } finally {
              frame.close();
            }
          } else draw(source.pixels());
        } catch (error) {
          fail(error);
        }
      }
      tick();
    })().catch(fail);
    return () => {
      active = false;
      cancelAnimationFrame(handle);
      encoder?.destroy();
      decoder?.destroy();
      renderer?.dispose();
    };
  }, [source, codec, rendererType, mode, uiSettings]);

  async function takeSnapshot() {
    if (!source) return;
    try {
      const { pixels, width, height } = source.pixels();
      setSnapshot(await renderAscii(pixels, width, height, { init, options: settings }));
    } catch (error) {
      setError(String(error));
    }
  }

  return (
    <main>
      <h1>ascii-chat media example</h1>
      <button onClick={() => setSettingsOpen(true)}>Settings</button>
      <AsciiChatSettingsModal
        open={settingsOpen}
        onClose={() => setSettingsOpen(false)}
        config={uiSettings}
        mode={2}
        showFaceFollow={false}
        onChange={(next) => {
          setUiSettings(next);
          setMode(next.renderMode ?? RenderMode.Foreground);
          setRendererType(next.renderer === "glyph" ? TextRenderer.Glyph : TextRenderer.Luminance);
        }}
      />
      <button onClick={() => start({ kind: "camera" })}>Webcam</button>
      <button onClick={() => start({ kind: "screen" })}>Screen</button>
      <label>
        Video file{" "}
        <input
          aria-label="Video file"
          type="file"
          accept="video/*"
          onChange={(event) => {
            const file = event.target.files[0];
            if (file) void start({ kind: "file", file, loop: true });
          }}
        />
      </label>
      <button onClick={stop}>Stop</button>
      <label>
        Codec
        <select value={codec} onChange={(event) => setCodec(event.target.value)}>
          <option value="raw">Raw pixels</option>
          {["h264", "hevc"].map((candidate) => (
            <option
              key={candidate}
              value={candidate}
              disabled={!capabilities?.encode.includes(candidate) || !capabilities?.decode.includes(candidate)}
            >
              {candidate === "h264" ? "H.264" : "HEVC"}
            </option>
          ))}
        </select>
      </label>
      <p role="status">
        {capabilities
          ? `Encode: ${capabilities.encode.join(", ") || "none"} · Decode: ${capabilities.decode.join(", ") || "none"}`
          : "Checking browser codecs…"}
      </p>
      <label>
        Renderer{" "}
        <select
          value={rendererType}
          onChange={(e) => {
            const value = Number(e.target.value);
            setRendererType(value);
            setUiSettings((current) => ({
              ...current,
              renderer: value === TextRenderer.Glyph ? "glyph" : "luminance",
            }));
          }}
        >
          <option value={TextRenderer.Glyph}>Glyph</option>
          <option value={TextRenderer.Luminance}>Luminance</option>
        </select>
      </label>
      <label>
        Render mode{" "}
        <select
          value={mode}
          onChange={(e) => {
            const value = Number(e.target.value);
            setMode(value);
            setUiSettings((current) => ({ ...current, renderMode: value }));
          }}
        >
          <option value={RenderMode.Foreground}>Foreground</option>
          <option value={RenderMode.Background}>Background</option>
          <option value={RenderMode.HalfBlock}>Half block</option>
        </select>
      </label>
      <button disabled={!source} onClick={takeSnapshot}>Render one frame</button>
      {(error || captureError) && <p role="alert">{String(error || captureError)}</p>}
      <pre aria-label="Live ASCII" ref={output} />
      <pre aria-label="Snapshot" dangerouslySetInnerHTML={{ __html: ansi.toHtml(snapshot) }} />
    </main>
  );
}

createRoot(document.getElementById("root")).render(<App />);
