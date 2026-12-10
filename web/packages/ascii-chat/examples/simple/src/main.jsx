import Convert from "ansi-to-html";
import {
  CanvasRenderer,
  ColorFilter,
  ColorMode,
  paletteTypes,
  renderAscii,
  RenderMode,
  TextRenderer,
} from "ascii-chat";
import { AsciiChatProvider, AsciiChatSettingsModal, useAsciiChatContext } from "ascii-chat/react";
import {
  configureFaceFollow,
  disposeFaceFollow,
  drawFaceFollow,
} from "ascii-chat/capture/faceFollow";
import "ascii-chat/modals.css";
import rendererUrl from "ascii-chat/renderer.js?url";
import rendererWasm from "ascii-chat/renderer.wasm?url";
import {
  AnnexBVideoDecoder,
  prepareVisualizationAudio,
  useVideoCodecs,
  useVideoSource,
  VideoUploadEncoder,
} from "ascii-chat/video";
import React, { useEffect, useRef, useState } from "react";
import { createRoot } from "react-dom/client";
import "./style.css";

const ansi = new Convert({ escapeXML: true });

const init = {
  moduleUrl: rendererUrl,
  locateFile: (name, prefix) => (name.endsWith(".wasm") ? rendererWasm : prefix + name),
  pthreadPoolSize: 0,
};
const initialOptions = {
  width: 64,
  height: 24,
  fps: 30,
  color_mode: ColorMode.None,
  color_filter: ColorFilter.None,
  palette_type: paletteTypes.standard,
  palette_explicit: false,
  stabilize: true,
  renderer: TextRenderer.Glyph,
  render_mode: RenderMode.Foreground,
};

function App() {
  const { source, start, stop, error: captureError } = useVideoSource();
  const [settingsOpen, setSettingsOpen] = useState(false);
  const { options: uiSettings, setOptions: setUiSettings } = useAsciiChatContext();
  const [codec, setCodec] = useState("raw");
  const [error, setError] = useState(null);
  const [snapshot, setSnapshot] = useState("");
  const output = useRef(null);
  const rendererRef = useRef(null);
  const captureRef = useRef(null);
  const capabilities = useVideoCodecs(source?.video.videoWidth, source?.video.videoHeight, 30);
  const settings = {
    ...uiSettings,
    width: uiSettings.width === 0 ? 64 : Math.max(20, uiSettings.width),
    height: uiSettings.height === 0 ? 24 : Math.max(10, uiSettings.height),
  };
  const visualizingAudio = !!(uiSettings.waveform || uiSettings.fft);

  useEffect(() => {
    if (!source || !visualizingAudio) return;
    let active = true;
    let stream, context, tap;
    void (async () => {
      try {
        stream = await navigator.mediaDevices.getUserMedia({ audio: true });
        if (!active) {
          stream.getTracks().forEach((track) => track.stop());
          return;
        }
        context = new AudioContext({ sampleRate: 48000 });
        const input = context.createMediaStreamSource(stream);
        tap = prepareVisualizationAudio(context, input, (samples) => {
          rendererRef.current?.submitAudio(samples, "microphone");
        });
        await tap.ready;
        await context.resume();
      } catch (error) {
        tap?.dispose();
        stream?.getTracks().forEach((track) => track.stop());
        if (context && context.state !== "closed") void context.close();
        if (active) setError(`Microphone visualization: ${String(error)}`);
      }
    })();
    return () => {
      active = false;
      tap?.dispose();
      stream?.getTracks().forEach((track) => track.stop());
      if (context && context.state !== "closed") void context.close();
    };
  }, [source, visualizingAudio]);

  useEffect(() => {
    if (!source) return;
    let active = true;
    let renderer, encoder, decoder, handle;
    const canvas = document.createElement("canvas");
    canvas.width = source.video.videoWidth;
    canvas.height = source.video.videoHeight;
    const context = canvas.getContext("2d", { willReadFrequently: true });
    if (!context) {
      setError("Video capture requires a 2D canvas");
      return;
    }
    configureFaceFollow(canvas, { faceFollow: !!settings.face_follow });
    const capture = () => {
      drawFaceFollow(context, source.video, canvas);
      const { data } = context.getImageData(0, 0, canvas.width, canvas.height);
      return { pixels: data, width: canvas.width, height: canvas.height };
    };
    captureRef.current = capture;
    const fail = (error) => {
      if (active) setError(String(error));
    };
    const draw = ({ pixels, width, height }) => {
      if (!active) return;
      delete output.current.dataset.visualization;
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
      rendererRef.current = renderer;
      renderer.configure(settings);
      if (codec !== "raw") {
        decoder = new AnnexBVideoDecoder(draw, fail);
        encoder = new VideoUploadEncoder((chunk) => decoder.decode(codec, chunk), codec);
        await encoder.initialize(source.video.videoWidth, source.video.videoHeight, uiSettings.fps);
      }
      let lastFrame = 0;
      function tick(time = performance.now()) {
        if (!active || source.video.ended) return;
        handle = requestAnimationFrame(tick);
        if (
          source.video.readyState < HTMLMediaElement.HAVE_CURRENT_DATA ||
          time - lastFrame < 1000 / uiSettings.fps
        )
          return;
        lastFrame = time - ((time - lastFrame) % (1000 / uiSettings.fps));
        try {
          if (visualizingAudio) {
            output.current.innerHTML = ansi.toHtml(
              renderer.renderAudio(settings.width, settings.height, "microphone"),
            );
            output.current.dataset.visualization = uiSettings.waveform ? "waveform" : "fft";
          } else if (encoder) {
            capture();
            const frame = new VideoFrame(canvas, {
              timestamp: Math.round(performance.now() * 1000),
            });
            try {
              encoder.encode(frame);
            } finally {
              frame.close();
            }
          } else draw(capture());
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
      if (captureRef.current === capture) captureRef.current = null;
      disposeFaceFollow(canvas);
      if (rendererRef.current === renderer) rendererRef.current = null;
      renderer?.dispose();
    };
  }, [source, codec, uiSettings]);

  async function takeSnapshot() {
    if (!source) return;
    try {
      if (visualizingAudio) {
        if (!rendererRef.current) throw new Error("Renderer is not ready");
        setSnapshot(rendererRef.current.renderAudio(settings.width, settings.height, "microphone"));
        return;
      }
      if (!captureRef.current) throw new Error("Capture is not ready");
      const { pixels, width, height } = captureRef.current();
      setSnapshot(await renderAscii(pixels, width, height, { init, options: settings }));
    } catch (error) {
      setError(String(error));
    }
  }

  return (
    <main>
      <h1>ascii-chat media example</h1>
      <button onClick={() => setSettingsOpen(true)}>Settings</button>
      <AsciiChatSettingsModal open={settingsOpen} onClose={() => setSettingsOpen(false)} mode={2} />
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
      {visualizingAudio && <p>Audio visualizations use the microphone.</p>}
      <label>
        Codec
        <select value={codec} onChange={(event) => setCodec(event.target.value)}>
          <option value="raw">Raw pixels</option>
          {["h264", "hevc"].map((candidate) => (
            <option
              key={candidate}
              value={candidate}
              disabled={
                !capabilities?.encode.includes(candidate) ||
                !capabilities?.decode.includes(candidate)
              }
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
          value={uiSettings.renderer}
          onChange={(e) => {
            const value = Number(e.target.value);
            setUiSettings((current) => ({
              ...current,
              renderer: value,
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
          value={uiSettings.render_mode}
          onChange={(e) => {
            const value = Number(e.target.value);
            setUiSettings((current) => ({ ...current, render_mode: value }));
          }}
        >
          <option value={RenderMode.Foreground}>Foreground</option>
          <option value={RenderMode.Background}>Background</option>
          <option value={RenderMode.HalfBlock}>Half block</option>
        </select>
      </label>
      <button disabled={!source} onClick={takeSnapshot}>
        Render one frame
      </button>
      {(error || captureError) && <p role="alert">{String(error || captureError)}</p>}
      <pre aria-label="Live ASCII" ref={output} />
      <pre aria-label="Snapshot" dangerouslySetInnerHTML={{ __html: ansi.toHtml(snapshot) }} />
    </main>
  );
}

createRoot(document.getElementById("root")).render(
  <AsciiChatProvider initialOptions={initialOptions}>
    <App />
  </AsciiChatProvider>,
);
