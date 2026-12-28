import { act, cleanup, fireEvent, render, screen, waitFor } from "@testing-library/react";
import { reportCameraFrame, reportCameraTrack } from "ascii-chat/capture/cameraRate";
import { useMirrorRenderLoop } from "ascii-chat/video";
import { useCallback, useRef, useState } from "react";
import { afterEach, beforeEach, expect, test, vi } from "vite-plus/test";
import type { AsciiChatSettingsState } from "../../src/components/shared/BinarySettings";
import { MediaSourceType } from "../../src/hooks/useClientLike";
import { MirrorPage } from "../../src/pages/Mirror";
import { DEFAULT_SETTINGS } from "../../src/utils/defaultSettings";

const backend = vi.hoisted(() => ({
  applySettings: vi.fn(),
  ready: false,
  file: false,
  loading: false,
  cameraReady: null as Promise<void> | null,
  suspended: vi.fn(),
  cancelStart: vi.fn(),
  start: vi.fn(),
  stop: vi.fn(),
}));
vi.mock("ascii-chat/video", () => ({
  useMirrorRenderLoop: vi.fn(),
  useTestPattern: () => ({ enabled: false }),
  useCanvasCapture: () => ({ captureFrame: vi.fn() }),
}));
vi.mock("ascii-chat/wasm", async (importOriginal) => ({
  ...(await importOriginal<typeof import("ascii-chat/wasm")>()),
  getMirrorModule: () => null,
  initMirrorWasm: vi.fn(),
  createWasmModule: vi.fn(),
  isWasmReady: () => true,
}));
vi.mock("../../src/components/shared/BinarySettings", () => ({
  BinarySettings: ({
    config,
    onChange,
  }: {
    config: AsciiChatSettingsState;
    onChange: (config: AsciiChatSettingsState) => void;
  }) => (
    <>
      <button
        aria-pressed={!!config.flipX}
        onClick={() => onChange({ ...config, flipX: !config.flipX })}
      >
        Horizontal
      </button>
      <button
        aria-pressed={!!config.flipY}
        onClick={() => onChange({ ...config, flipY: !config.flipY })}
      >
        Vertical
      </button>
    </>
  ),
}));
vi.mock("ascii-chat/react", () => ({
  AsciiRenderer: ({ uiLoading }: { uiLoading: boolean }) => (
    <div data-testid="renderer">{uiLoading ? "splash" : "frame"}</div>
  ),
}));
vi.mock("../../src/components/AsciiChatWebHead", () => ({
  AsciiChatWebHead: () => null,
}));
vi.mock("../../src/components/VideoUploadModal", () => ({
  VideoUploadModal: () => null,
}));
vi.mock("../../src/components/PageLayout", () => ({
  PageLayout: ({
    header,
    renderer,
  }: {
    header: React.ReactNode;
    renderer: React.ReactNode;
  }) => (
    <>
      {header}
      {renderer}
    </>
  ),
}));
vi.mock("../../src/components/ModeHeader", () => ({
  ModeHeader: ({
    settingsPanel,
    controlBar,
  }: {
    settingsPanel: React.ReactNode;
    controlBar: {
      onStartWebcam: () => void;
      onStopWebcam: () => void;
      statusControls: React.ReactNode;
      fps: number;
    };
  }) => (
    <>
      {settingsPanel}
      <button onClick={controlBar.onStartWebcam}>Start</button>
      <button onClick={controlBar.onStopWebcam}>Stop</button>
      {controlBar.statusControls}
      <span data-testid="fps">{controlBar.fps}</span>
    </>
  ),
}));
vi.mock("../../src/hooks/useWasmOptions", () => ({
  applyMirrorWasmSettings: backend.applySettings,
  setMirrorWasmDimensions: vi.fn(),
}));
vi.mock("../../src/hooks/useClientLike", async (importOriginal) => ({
  ...(await importOriginal<typeof import("../../src/hooks/useClientLike")>()),
  useClientLike: () => {
    const [running, setRunning] = useState(backend.file);
    const [source, setSource] = useState<symbol | null>(
      backend.file ? MediaSourceType.FILE : null,
    );
    const [settings, setSettings] = useState(DEFAULT_SETTINGS);
    const ref = useRef(null);
    return {
      videoRef: ref,
      canvasRef: ref,
      rendererRef: ref,
      streamRef: ref,
      objectUrlRef: ref,
      lastFrameTimeRef: ref,
      frameIntervalRef: ref,
      debugCountRef: ref,
      firstFrameTimeRef: ref,
      isWebcamRunning: running,
      setIsWebcamRunning: setRunning,
      mediaSource: source,
      setMediaSource: setSource,
      settings,
      setSettings,
      receiveSettings: setSettings,
      terminalDimensions: {
        cols: backend.ready ? 80 : 0,
        rows: backend.ready ? 40 : 0,
      },
      wasmInitialized: backend.ready,
      setFps: vi.fn(),
      fps: 66,
      stopWebcam: useCallback(() => {
        backend.stop();
        setRunning(false);
      }, []),
    };
  },
}));
vi.mock("../../src/hooks/useMirrorWebcam", () => ({
  useMirrorWebcam: ({
    setIsWebcamRunning,
    setMediaSource,
  }: {
    setIsWebcamRunning: (value: boolean) => void;
    setMediaSource: (value: symbol) => void;
  }) => ({
    startWebcam: async () => {
      backend.start();
      await backend.cameraReady;
      setMediaSource(MediaSourceType.WEBCAM);
      setIsWebcamRunning(true);
      return true;
    },
    cancelStart: backend.cancelStart,
  }),
}));
vi.mock("../../src/hooks/useMirrorFile", () => ({
  useMirrorFile: ({ stopWebcam }: { stopWebcam: () => void }) => ({
    kind: backend.file ? "video" : null,
    subtitles: [],
    loading: backend.loading,
    setSuspended: backend.suspended,
    stop: stopWebcam,
  }),
}));
beforeEach(() => {
  vi.clearAllMocks();
  const tracks = Object.assign(new EventTarget(), { length: 0, getTrackById: () => null });
  vi.spyOn(HTMLMediaElement.prototype, "textTracks", "get").mockReturnValue(tracks as unknown as TextTrackList);
  backend.ready = false;
  backend.file = false;
  backend.loading = false;
  backend.cameraReady = null;
  history.replaceState({}, "", "/mirror");
});
afterEach(() => {
  cleanup();
  vi.restoreAllMocks();
});

test("refresh resumes once after WASM and dimensions are ready, and Stop clears intent", async () => {
  history.replaceState({}, "", "/mirror?playing=true");
  const view = render(<MirrorPage />);
  expect(backend.start).not.toHaveBeenCalled();
  backend.ready = true;
  view.rerender(<MirrorPage />);
  await waitFor(() => expect(backend.start).toHaveBeenCalledOnce());
  view.rerender(<MirrorPage />);
  expect(backend.start).toHaveBeenCalledOnce();
  fireEvent.click(screen.getByText("Stop"));
  expect(new URLSearchParams(location.search).has("playing")).toBe(false);
});

test("manual playback is recorded for the next refresh", async () => {
  backend.ready = true;
  const view = render(<MirrorPage />);
  expect(backend.start).not.toHaveBeenCalled();
  await act(async () => fireEvent.click(screen.getByText("Start")));
  expect(new URLSearchParams(location.search).get("playing")).toBe("true");
  view.unmount();
  backend.start.mockClear();
  render(<MirrorPage />);
  await waitFor(() => expect(backend.start).toHaveBeenCalledOnce());
});

test("switching from media retains its frame while the camera opens", async () => {
  backend.ready = true;
  backend.file = true;
  let ready!: () => void;
  backend.cameraReady = new Promise<void>((resolve) => {
    ready = resolve;
  });
  render(<MirrorPage />);
  const toggle = screen.getByRole("button", { name: "Toggle Media" });
  fireEvent.click(toggle);
  expect(backend.suspended).toHaveBeenLastCalledWith(true);
  expect(screen.getByTestId("renderer").textContent).toBe("frame");
  expect(toggle.getAttribute("aria-pressed")).toBe("true");
  await act(async () => ready());
  expect(toggle.getAttribute("aria-pressed")).toBe("false");
  expect(screen.getByTestId("renderer").textContent).toBe("frame");
});

test("loading media does not report splash animation frames as video FPS", () => {
  backend.ready = true;
  backend.loading = true;
  render(<MirrorPage />);
  expect(screen.getByTestId("fps").textContent).toBe("0");
});

test("horizontal orientation is shared across sources while media vertical flip stays independent", async () => {
  backend.ready = true;
  backend.file = true;
  render(<MirrorPage />);
  const horizontal = screen.getByRole("button", { name: "Horizontal" });
  const vertical = screen.getByRole("button", { name: "Vertical" });
  expect(horizontal.getAttribute("aria-pressed")).toBe("true");
  expect(vertical.getAttribute("aria-pressed")).toBe("false");
  fireEvent.click(vertical);
  expect(backend.applySettings).toHaveBeenLastCalledWith(
    expect.objectContaining({ flipX: true, flipY: true }),
    true,
  );
  fireEvent.click(horizontal);
  expect(backend.applySettings).toHaveBeenLastCalledWith(
    expect.objectContaining({ flipX: false, flipY: true }),
    true,
  );
  await act(async () => fireEvent.click(screen.getByRole("button", { name: "Toggle Media" })));
  expect(vertical.getAttribute("aria-pressed")).toBe("false");
  expect(backend.applySettings).toHaveBeenLastCalledWith(
    expect.objectContaining({
      flipX: false,
      flipY: DEFAULT_SETTINGS.flipY,
    }),
    false,
  );
  fireEvent.click(screen.getByRole("button", { name: "Toggle Media" }));
  expect(vertical.getAttribute("aria-pressed")).toBe("true");
  expect(horizontal.getAttribute("aria-pressed")).toBe("false");
  expect(backend.applySettings).toHaveBeenLastCalledWith(
    expect.objectContaining({ flipX: false, flipY: true }),
    true,
  );
});

test("playing=true navigation starts the existing Mirror page", async () => {
  backend.ready = true;
  render(<MirrorPage />);
  expect(backend.start).not.toHaveBeenCalled();
  act(() => {
    history.replaceState({}, "", "/mirror?playing=true");
    window.dispatchEvent(new PopStateEvent("popstate"));
  });
  await waitFor(() => expect(backend.start).toHaveBeenCalledOnce());
});

test("a manual start does not launch a second camera while permission is pending", async () => {
  backend.ready = true;
  let ready!: () => void;
  backend.cameraReady = new Promise<void>((resolve) => {
    ready = resolve;
  });
  render(<MirrorPage />);
  fireEvent.click(screen.getByText("Start"));
  expect(backend.start).toHaveBeenCalledOnce();
  await act(async () => ready());
  expect(backend.start).toHaveBeenCalledOnce();
});

test("removing playing=true cancels pending startup and stops acquired media", async () => {
  backend.ready = true;
  backend.cameraReady = new Promise<void>(() => {});
  history.replaceState({}, "", "/mirror?playing=true");
  render(<MirrorPage />);
  await waitFor(() => expect(backend.start).toHaveBeenCalledOnce());
  const stops = backend.stop.mock.calls.length;
  act(() => {
    history.replaceState({}, "", "/mirror?playing=false");
    window.dispatchEvent(new PopStateEvent("popstate"));
  });
  expect(backend.cancelStart).toHaveBeenCalled();
  expect(backend.stop).toHaveBeenCalledTimes(stops + 1);
});

test("live webcam FPS fluctuations and setting tweaks do not change mediaRevision or reset digital rain", async () => {
  backend.ready = true;
  const loopMock = vi.mocked(useMirrorRenderLoop);
  loopMock.mockClear();
  render(<MirrorPage />);
  fireEvent.click(screen.getByText("Start"));
  await waitFor(() => expect(loopMock).toHaveBeenCalled());
  const initialRevision = loopMock.mock.calls.at(-1)?.[0]?.mediaRevision;
  expect(initialRevision).toBeDefined();

  // Simulate webcam cadence drifting (e.g. 60 -> 30 FPS) as reported by CameraCadence,
  // plus toggling a live display setting. Neither may change mediaRevision, which would
  // invoke cleanupRenderSession() and reset digital_rain_t to t=0.
  const fakeTrack = {
    label: "Test Webcam",
    readyState: "live",
    getCapabilities: () => ({ frameRate: { max: 60 } }),
    getSettings: () => ({ frameRate: 30 }),
  } as unknown as MediaStreamTrack;
  act(() => {
    reportCameraTrack(fakeTrack);
    for (let i = 0; i < 120; i++) {
      reportCameraFrame(i * (1000 / 30));
    }
  });
  fireEvent.click(screen.getByRole("button", { name: "Horizontal" }));

  const updatedRevision = loopMock.mock.calls.at(-1)?.[0]?.mediaRevision;
  expect(updatedRevision).toBe(initialRevision);
});
