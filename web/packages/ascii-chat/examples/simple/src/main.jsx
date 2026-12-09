import { CanvasRenderer, ColorMode, renderAscii, RenderMode, TextRenderer } from "ascii-chat";
import rendererUrl from "ascii-chat/renderer.js?url";
import rendererWasm from "ascii-chat/renderer.wasm?url";
import { AnnexBVideoDecoder, useVideoCodecs, useVideoSource, VideoUploadEncoder } from "ascii-chat/video";
import React, { useEffect, useRef, useState } from "react";
import { createRoot } from "react-dom/client";
import "./style.css";

const init = {
  moduleUrl: rendererUrl,
  locateFile: (name, prefix) => name.endsWith(".wasm") ? rendererWasm : prefix + name,
  pthreadPoolSize: 0,
};

function App() {
  const { source, start, stop, error: captureError } = useVideoSource();
  const [codec, setCodec] = useState("raw");
  const [rendererType, setRendererType] = useState(TextRenderer.Glyph);
  const [mode, setMode] = useState(RenderMode.Foreground);
  const [error, setError] = useState(null);
  const [snapshot, setSnapshot] = useState("");
  const output = useRef(null);
  const capabilities = useVideoCodecs(source?.video.videoWidth, source?.video.videoHeight, 30);
  const settings = { width: 64, height: 24, renderer: rendererType, render_mode: mode, color_mode: ColorMode.None };

  useEffect(() => {
    if (!source) return;
    let active = true;
    let renderer, encoder, decoder, handle;
    const fail = (error) => {
      if (active) setError(String(error));
    };
    const draw = ({ pixels, width, height }) => {
      if (!active) return;
      output.current.textContent = renderer.render(pixels, width, height);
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
      renderer.configure({
        width: 64,
        height: 24,
        renderer: rendererType,
        render_mode: mode,
        color_mode: ColorMode.None,
      });
      if (codec !== "raw") {
        decoder = new AnnexBVideoDecoder(draw, fail);
        encoder = new VideoUploadEncoder((chunk) => decoder.decode(codec, chunk), codec);
        await encoder.initialize(source.video.videoWidth, source.video.videoHeight, 30);
      }
      function tick() {
        if (!active || source.video.ended || source.video.readyState < HTMLMediaElement.HAVE_CURRENT_DATA) return;
        try {
          if (encoder) {
            const frame = source.frame();
            try {
              encoder.encode(frame);
            } finally {
              frame.close();
            }
          } else draw(source.pixels());
          handle = requestAnimationFrame(tick);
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
  }, [source, codec, rendererType, mode]);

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
        <select value={rendererType} onChange={(e) => setRendererType(Number(e.target.value))}>
          <option value={TextRenderer.Glyph}>Glyph</option>
          <option value={TextRenderer.Luminance}>Luminance</option>
        </select>
      </label>
      <label>
        Render mode{" "}
        <select value={mode} onChange={(e) => setMode(Number(e.target.value))}>
          <option value={RenderMode.Foreground}>Foreground</option>
          <option value={RenderMode.Background}>Background</option>
          <option value={RenderMode.HalfBlock}>Half block</option>
        </select>
      </label>
      <button disabled={!source} onClick={takeSnapshot}>Render one frame</button>
      {(error || captureError) && <p role="alert">{String(error || captureError)}</p>}
      <pre aria-label="Live ASCII" ref={output} />
      <pre aria-label="Snapshot">{snapshot}</pre>
    </main>
  );
}

createRoot(document.getElementById("root")).render(<App />);
