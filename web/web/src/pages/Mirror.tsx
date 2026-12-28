import { SITES } from "@ascii-chat/shared/utils";
import { AsciiRenderer as AsciiCanvas } from "ascii-chat/react";
import { useMirrorRenderLoop } from "ascii-chat/video";
import { useTestPattern } from "ascii-chat/video";
import { submitAudioVisualizationSamples } from "ascii-chat/wasm";
import { createWasmModule, getMirrorModule, initMirrorWasm, isWasmReady, type MirrorModule } from "ascii-chat/wasm";
import { useLayoutEffect } from "react";
import { useCallback, useEffect, useMemo, useRef, useState } from "react";
import { attachMediaCaptions } from "../captions/mediaAudio";
import type { AsciiChatSettingsState } from "../components";
import { AsciiChatWebHead } from "../components/AsciiChatWebHead";
import { CaptionControls } from "../components/CaptionControls";
import { MediaAudioControls } from "../components/MediaAudioControls";
import { ModeHeader } from "../components/ModeHeader";
import { PageLayout } from "../components/PageLayout";
import { RecordingControls } from "../components/RecordingControls";
import { ScreenShareControls } from "../components/ScreenShareControls";
import { BinarySettings } from "../components/shared/BinarySettings";
import { useCameraFrameRate } from "../hooks/useCameraFrameRate";
import { useCaptions } from "../hooks/useCaptions";
import { MediaSourceType } from "../hooks/useClientLike";
import { useClientLike } from "../hooks/useClientLike";
import { useDisplayCapture } from "../hooks/useDisplayCapture";
import { useEngineSettings } from "../hooks/useEngineSettings";
import { useMediaAudio } from "../hooks/useMediaAudio";
import { useMediaTextTrack } from "../hooks/useMediaTextTrack";
import { useMirrorFile } from "../hooks/useMirrorFile";
import { useMirrorWebcam } from "../hooks/useMirrorWebcam";
import { useSessionRecording } from "../hooks/useSessionRecording";
import { useUrlState } from "../hooks/useUrlState";
import { applyMirrorWasmSettings, setMirrorWasmDimensions } from "../hooks/useWasmOptions";
import { AsciiChatMode } from "../utils";
import { sessionUiMedia } from "../utils/sessionUi";
import { initClientWasm } from "../wasm/client";

export function MirrorPage() {
  const testPattern = useTestPattern();
  const [requestedFit, setContentFit] = useUrlState("fit", "contain");
  const contentFit = requestedFit === "cover" ? "cover" : "contain";
  const [playing, setPlaying] = useUrlState("playing", false);
  const resumePending = useRef(playing);
  const previousStartupPlaying = useRef(playing);
  const playingRef = useRef(playing);
  useLayoutEffect(() => {
    playingRef.current = playing;
  }, [playing]);
  const [wasmModule, setWasmModule] = useState(() => {
    return getMirrorModule();
  });

  // Memoize WASM callbacks to prevent infinite re-render loops.
  // These are module-level functions that never change, so empty deps are correct.
  const initWasm = useCallback(() => {
    const t0 = performance.now();
    console.log(`[Mirror] initWasm start at ${t0.toFixed(1)}ms`);
    const promise = initMirrorWasm((options) => createWasmModule<MirrorModule>("mirror", options));
    promise
      .then(() => {
        setWasmModule(getMirrorModule());
        const t1 = performance.now();
        console.log(
          `[Mirror] initWasm complete at ${t1.toFixed(1)}ms (took ${(t1 - t0).toFixed(1)}ms)`,
        );
      })
      .catch((err) => {
        console.error(
          `[Mirror] initWasm error at ${performance.now().toFixed(1)}ms:`,
          err,
        );
      });
    return promise;
  }, []);

  const fileVideoRef = useRef<HTMLVideoElement>(null);
  const fileCanvasRef = useRef<HTMLCanvasElement>(null);
  const ignoreMediaFps = useCallback(() => {}, []);
  const [mediaFlipY, setMediaFlipY] = useUrlState("mediaFlipY", false);

  const setWasmDimensions = useCallback((cols: number, rows: number) => {
    setMirrorWasmDimensions(cols, rows);
  }, []);

  const optionsManager = useClientLike({
    initWasm,
    isWasmReady,
    setWasmDimensions,
  });

  const {
    videoRef,
    canvasRef,
    rendererRef,
    streamRef,
    lastFrameTimeRef,
    frameIntervalRef,
    isWebcamRunning,
    setIsWebcamRunning,
    mediaSource,
    setMediaSource,
    error,
    setError,
    terminalDimensions,
    fps,
    setFps,
    wasmInitialized,
    wasmError,
    showSettings,
    setShowSettings,
    settings,
    setSettings,
    receiveSettings,
    handleDimensionsChange,
    stopWebcam,
    debugCountRef,
    firstFrameTimeRef,
  } = optionsManager;

  const captions = useCaptions("mirror");
  const mediaAudio = useMediaAudio(() => ({
    localOnly: true,
    onError: (cause) => setError(cause.message),
    onMicrophoneSamples: (samples) => {
      if (mediaSource !== MediaSourceType.FILE) captions.push(samples, 1, 48000);
      if (isWasmReady()) submitAudioVisualizationSamples(samples, "microphone");
    },
  }));
  const {
    audioRef: audio,
    audioEnabled: speakersEnabled,
    micEnabled: microphoneEnabled,
    audioLevels,
    ensureAudio,
    clearDisplayAudio,
  } = mediaAudio;
  const toggleMicrophone = () =>
    mediaAudio.toggleMicrophone(async () => {
      await initClientWasm({ width: 80, height: 24 });
      return true;
    });
  const toggleSpeakers = async () => {
    await mediaAudio.toggleSpeakers();
    if (fileVideoRef.current) fileVideoRef.current.muted = speakersEnabled;
  };

  const applyWasmSettings = useCallback(
    (next: AsciiChatSettingsState) => {
      const file = mediaSource === MediaSourceType.FILE;
      applyMirrorWasmSettings(
        file
          ? {
            ...next,
            flipY: mediaFlipY,
            animationEnabled: !!next.animationEnabled && next.animation === "matrix",
            matrixRain: !!next.animationEnabled && next.animation === "matrix",
          }
          : next,
        file || mediaSource === MediaSourceType.SCREEN,
      );
    },
    [mediaSource, mediaFlipY],
  );
  const handleSettingsChange = useCallback(
    (next: AsciiChatSettingsState) => {
      if (mediaSource === MediaSourceType.FILE) {
        setMediaFlipY(!!next.flipY);
        setSettings({ ...next, flipY: settings.flipY ?? false });
      } else setSettings(next);
    },
    [mediaSource, setSettings, setMediaFlipY, settings.flipY],
  );
  const receiveEngineSettings = useCallback(
    (next: AsciiChatSettingsState) => {
      if (mediaSource === MediaSourceType.FILE) {
        setMediaFlipY(!!next.flipY);
        receiveSettings({ ...next, flipY: settings.flipY ?? false });
      } else receiveSettings(next);
    },
    [mediaSource, receiveSettings, setMediaFlipY, settings.flipY],
  );
  useEngineSettings(
    wasmInitialized,
    settings,
    receiveEngineSettings,
    applyWasmSettings,
  );

  // Webcam start logic and auto-start effects
  const pendingWebcamSwitch = useRef<object | null>(null);
  const {
    startWebcam,
    cancelStart: cancelWebcamStart,
    isStarting,
  } = useMirrorWebcam({
    captureAudio: false,
    settings,
    videoRef,
    canvasRef,
    streamRef,
    lastFrameTimeRef,
    setIsWebcamRunning,
    setMediaSource,
    setError,
    wasmInitialized,
    mediaSource,
    isWebcamRunning,
    terminalDimensions,
  });

  const cancelStart = useCallback(() => {
    pendingWebcamSwitch.current = null;
    cancelWebcamStart();
  }, [cancelWebcamStart]);

  const {
    enabled: captionsEnabled,
    push: pushCaptionAudio,
    restart: restartCaptions,
    finish: finishCaptions,
    fail: failCaptions,
  } = captions;
  const attachFileCaptions = useCallback((element: HTMLVideoElement) => {
    restartCaptions();
    return attachMediaCaptions(element, pushCaptionAudio, restartCaptions, finishCaptions, failCaptions);
  }, [pushCaptionAudio, restartCaptions, finishCaptions, failCaptions]);

  const fileMedia = useMirrorFile({
    attachFileCaptions: captionsEnabled ? attachFileCaptions : undefined,
    subtitleLocale: captions.locale,
    settings,
    videoRef: fileVideoRef,
    captureWidth: terminalDimensions.cols * 4,
    canvasRef: fileCanvasRef,
    stopWebcam,
    cancelStart,
    setIsWebcamRunning,
    setMediaSource,
    setError,
  });

  const { start: startFile, stop: stopFile } = fileMedia;
  const screenRestore = useRef({ mediaSource, isWebcamRunning });
  const screenCapture = useDisplayCapture({
    setError,
    onStart: async (stream, current) => {
      if (mediaSource !== MediaSourceType.SCREEN) {
        screenRestore.current = { mediaSource, isWebcamRunning };
      }
      cancelStart();
      fileMedia.setSuspended(true);
      resumePending.current = false;
      await ensureAudio().setDisplayStream(stream);
      if (!current()) {
        await audio.current?.setDisplayStream(null);
        return false;
      }
      return startWebcam(stream);
    },
    onStop: () => {
      void audio.current?.setDisplayStream(null);
      if (
        screenRestore.current.mediaSource === MediaSourceType.FILE
        && fileMedia.kind
      ) {
        stopWebcam(true);
        setMediaSource(MediaSourceType.FILE);
        setIsWebcamRunning(true);
        restartCaptions();
        fileMedia.setSuspended(false);
      } else if (screenRestore.current.isWebcamRunning) {
        // Keep the microphone alive while replacing the display video.
        void startWebcam();
      } else stopWebcam();
    },
  });

  const { release: releaseDisplay } = screenCapture;
  const releaseScreen = useCallback(() => {
    clearDisplayAudio();
    releaseDisplay();
  }, [clearDisplayAudio, releaseDisplay]);
  const { stop: stopScreen } = screenCapture;
  useEffect(() => {
    getMirrorModule()?.SessionUiBinding.setAudio(
      Number(speakersEnabled || microphoneEnabled || screenCapture.active),
    );
  }, [speakersEnabled, microphoneEnabled, screenCapture.active]);
  const fileActive = mediaSource === MediaSourceType.FILE;
  useMediaTextTrack(
    fileVideoRef,
    fileActive && fileMedia.kind === "video",
    fileMedia.subtitles,
    captions.language,
    captions.setAuthoredText,
  );
  useEffect(() => {
    if (!fileActive && !fileMedia.loading) restartCaptions();
  }, [fileActive, fileMedia.loading, mediaSource, screenCapture.revision, restartCaptions]);
  const cameraFps = useCameraFrameRate(
    settings,
    setSettings,
    isWebcamRunning
      && !fileActive
      && !screenCapture.active
      && !(
        settings.animationEnabled
        && (settings.animation === "waveform" || settings.animation === "fft")
      ),
  );
  const contentSettings = useMemo(
    () => (fileActive ? { ...settings, flipY: mediaFlipY } : settings),
    [fileActive, settings, mediaFlipY],
  );
  const fileContentSettings = fileActive ? contentSettings : null;
  const captureRevision = useMemo(
    () => ({
      mediaSource,
      screenRevision: screenCapture.revision,
      fileRevision: fileMedia.revision,
      fileActive,
      // Only include display settings when rendering an uploaded file so paused
      // video/image stills repaint on setting changes; live webcam FPS updates
      // and setting tweaks must not tear down capture or reset digital rain.
      ...(fileContentSettings ? { contentSettings: fileContentSettings } : {}),
    }),
    [
      mediaSource,
      screenCapture.revision,
      fileMedia.revision,
      fileActive,
      fileContentSettings,
    ],
  );
  const toggleMedia = useCallback(() => {
    if (!fileMedia.kind) {
      stopScreen();
      return;
    }
    releaseScreen();
    if (fileActive && !pendingWebcamSwitch.current) {
      const request = {};
      pendingWebcamSwitch.current = request;
      fileMedia.setSuspended(true);
      // Keep the file frame on screen until the camera can supply a frame.
      // Starting the camera commits the source switch only after video.play().
      void startWebcam().then((started) => {
        if (pendingWebcamSwitch.current !== request) return;
        pendingWebcamSwitch.current = null;
        if (!started) fileMedia.setSuspended(false);
      });
    } else {
      cancelStart();
      stopWebcam(true);
      setMediaSource(MediaSourceType.FILE);
      setIsWebcamRunning(true);
      fileMedia.setSuspended(false);
    }
  }, [
    fileMedia,
    releaseScreen,
    stopScreen,
    fileActive,
    startWebcam,
    cancelStart,
    stopWebcam,
    setMediaSource,
    setIsWebcamRunning,
  ]);

  // Animations can paint while hardware permission and capture are pending.
  const renderActive = isWebcamRunning || (playing && !!settings.animationEnabled && !fileActive);
  const recording = useSessionRecording({
    rendererRef,
    ensureAudio,
    enabled: renderActive,
    fileElement: () => (fileActive ? fileVideoRef.current : null),
    sourceRevision: `${String(mediaSource)}:${fileMedia.fileName}`,
  });

  // Render loop that captures and converts frames to ASCII
  useMirrorRenderLoop({
    externalAudio: true,
    cameraVideoRef: videoRef,
    isWebcamRunning: renderActive,
    terminalDimensions,
    onMediaFps: setFps,
    fileActive,
    contentFit,
    mediaRevision: captureRevision,
    captureFrame: fileActive
      ? fileMedia.captureFrame
      : optionsManager.captureFrame,
    mediaVideoRef: fileActive && fileMedia.kind === "video" ? fileVideoRef : undefined,
    canvasRef,
    rendererRef,
    debugCountRef,
    firstFrameTimeRef,
    frameIntervalRef,
    streamRef,
    animation: settings.animation ?? "matrix",
    animationEnabled: settings.animationEnabled ?? false,
  });

  useEffect(() => {
    // URL navigation can reuse the mounted page rather than initialize refs.
    if (playing !== previousStartupPlaying.current) {
      resumePending.current = playing;
      if (!playing) {
        cancelStart();
        stopWebcam();
      }
    }
    previousStartupPlaying.current = playing;
  }, [playing, cancelStart, stopWebcam]);

  useEffect(() => {
    if (
      !resumePending.current
      || isWebcamRunning
      || !wasmInitialized
      || terminalDimensions.cols <= 0
      || terminalDimensions.rows <= 0
    ) {
      return;
    }
    resumePending.current = false;
    // Synthetic test input already has its own startup path.
    if (!testPattern.enabled) void startWebcam();
  }, [
    playing,
    wasmInitialized,
    terminalDimensions,
    startWebcam,
    testPattern.enabled,
    isWebcamRunning,
  ]);

  useEffect(() => {
    if (isWebcamRunning && mediaSource === MediaSourceType.WEBCAM) {
      setPlaying(true);
    }
  }, [isWebcamRunning, mediaSource, setPlaying]);

  const stopPlayback = useCallback(() => {
    releaseScreen();
    resumePending.current = false;
    setPlaying(false);
    stopFile();
  }, [setPlaying, stopFile, releaseScreen]);

  const handleVideoFileSelect = useCallback(
    (file: File) => {
      releaseScreen();
      // A browser File cannot be reopened from a URL after refresh.
      resumePending.current = false;
      setPlaying(false);
      void startFile(file);
    },
    [startFile, setPlaying, releaseScreen],
  );

  // Sync terminal dimensions to WASM module when they change
  useEffect(() => {
    if (
      wasmInitialized
      && terminalDimensions.cols > 0
      && terminalDimensions.rows > 0
    ) {
      try {
        setWasmDimensions(terminalDimensions.cols, terminalDimensions.rows);
        // Reapply all settings after resize to keep C side in sync with JS cache
        applyWasmSettings(settings);
      } catch (err) {
        console.error("Failed to sync dimensions to WASM:", err);
      }
    }
  }, [
    terminalDimensions,
    wasmInitialized,
    setWasmDimensions,
    settings,
    applyWasmSettings,
  ]);

  // Cleanup on unmount
  useEffect(() => {
    return () => {
      // Fast Refresh preserves refs but stops the stream through this cleanup.
      // Re-arm the saved intent so the replacement effects can resume playback.
      resumePending.current = playingRef.current;
      stopWebcam();
    };
  }, [stopWebcam]);

  return (
    <>
      <video ref={fileVideoRef} playsInline style={{ display: "none" }} />
      <canvas ref={fileCanvasRef} style={{ display: "none" }} />
      <AsciiChatWebHead
        title="Mirror Mode - ascii-chat Web Client"
        description="Test your webcam with real-time ASCII art rendering. See yourself in terminal-style graphics."
        url={`${SITES.WEB}/mirror`}
      />
      <PageLayout
        captions={
          <CaptionControls
            {...captions}
            available={(fileActive && fileMedia.kind === "video") || screenCapture.active || microphoneEnabled}
          />
        }
        loading={!wasmInitialized}
        loadingError={wasmError}
        videoRef={videoRef}
        canvasRef={canvasRef}
        header={
          <ModeHeader
            showSettings={showSettings}
            settingsPanel={
              <BinarySettings
                cameraFps={cameraFps}
                captions={captions}
                config={contentSettings}
                onChange={handleSettingsChange}
                mode={AsciiChatMode.MIRROR}
                contentFit={contentFit}
                onContentFitChange={setContentFit}
              />
            }
            controlBar={{
              title: testPattern.enabled
                ? "Mirror mode (synthetic test input)"
                : "Mirror mode",
              dimensions: terminalDimensions,
              fps: fileMedia.loading ? 0 : fps,
              targetFps: settings.targetFps,
              showBandwidth: false,
              isWebcamRunning: renderActive || isStarting,
              webcamActionLabels: isStarting
                ? { start: "Start Webcam", stop: "Cancel startup" }
                : undefined,
              mediaSource,
              onStartWebcam: screenCapture.active
                ? undefined
                : () => {
                  releaseScreen();
                  stopFile();
                  // This click already starts capture; its URL update must not
                  // start a second acquisition while permission is pending.
                  previousStartupPlaying.current = true;
                  resumePending.current = false;
                  setPlaying(true);
                  void startWebcam();
                },
              onStopWebcam: screenCapture.active ? undefined : stopPlayback,
              onFileSelect: handleVideoFileSelect,
              videoRef: undefined,
              status: isStarting
                ? "Starting webcam..."
                : fileMedia.status
                ? `${fileMedia.status} ${fileMedia.fileName}`
                : fileMedia.fileName,
              uploadControls: (
                <ScreenShareControls
                  capture={screenCapture}
                  disabled={!wasmInitialized || isStarting || fileMedia.loading}
                />
              ),
              statusControls: (
                <>
                  <RecordingControls
                    recording={recording}
                    disabled={!wasmInitialized || !renderActive}
                  />
                  <MediaAudioControls
                    speakers={speakersEnabled}
                    microphone={microphoneEnabled}
                    onSpeakers={() => void toggleSpeakers()}
                    onMicrophone={() => void toggleMicrophone()}
                    levels={audioLevels}
                  />
                  {fileMedia.loading && <button onClick={stopPlayback}>Cancel</button>}
                  {fileActive
                    && fileMedia.kind
                    && fileMedia.kind !== "image" && (
                    <>
                      <button
                        className={`px-3 py-2 text-black rounded ${
                          fileMedia.ended || fileMedia.paused
                            ? "bg-green-500 hover:bg-green-600"
                            : "bg-orange-500 hover:bg-orange-600"
                        }`}
                        onClick={fileMedia.ended
                          ? fileMedia.restart
                          : fileMedia.togglePause}
                      >
                        {fileMedia.ended
                          ? "Restart"
                          : fileMedia.paused
                          ? "Play"
                          : "Pause"}
                      </button>
                      {!fileMedia.ended && (
                        <button
                          className="px-3 py-2 bg-terminal-8 rounded"
                          onClick={fileMedia.restart}
                        >
                          Restart
                        </button>
                      )}
                    </>
                  )}
                  {fileMedia.kind === "video" && (
                    <>
                      <button
                        className="px-3 py-2 bg-terminal-8 rounded"
                        onClick={() => {
                          if (fileVideoRef.current) {
                            fileVideoRef.current.muted = !fileVideoRef.current.muted;
                          }
                        }}
                      >
                        {fileMedia.muted ? "Unmute" : "Mute"}
                      </button>
                      <label className="flex items-center gap-2 text-xs">
                        Volume
                        <input
                          aria-label="Volume"
                          type="range"
                          min="0"
                          max="1"
                          step="0.05"
                          value={fileMedia.volume}
                          onChange={(event) => {
                            if (fileVideoRef.current) {
                              fileVideoRef.current.volume = Number(
                                event.target.value,
                              );
                            }
                          }}
                          className="w-20"
                        />
                      </label>
                    </>
                  )}
                  {fileMedia.kind && (
                    <button
                      className="px-3 py-2 bg-terminal-8 rounded"
                      aria-pressed={fileActive}
                      onClick={toggleMedia}
                    >
                      Toggle Media
                    </button>
                  )}
                </>
              ),
              onSettingsClick: () => setShowSettings(!showSettings),
              showConnectionButton: false,
              showSettingsButton: true,
              settingsOpen: showSettings,
            }}
          />
        }
        renderer={(() => {
          return (
            <AsciiCanvas
              clientLikeKind="mirror"
              ref={rendererRef}
              contentFit={contentFit}
              uiLoading={!renderActive}
              uiMessage={error
                || (fileMedia.status
                  ? `${fileMedia.status} ${fileMedia.fileName}`
                  : "Choose a camera or media file to begin")}
              onUiAction={(event) => {
                if (event.key === "[") toggleMedia();
                else if (event.action === 6 && fileActive) {
                  fileMedia.togglePause();
                } else {
                  sessionUiMedia(
                    event,
                    fileActive ? fileVideoRef.current : videoRef.current,
                  );
                }
                if (event.action === 3) stopPlayback();
              }}
              zalgo={settings.zalgo ?? 0}
              columns={settings.width}
              rows={settings.height}
              onDimensionsChange={handleDimensionsChange}
              onFpsChange={fileMedia.loading || (fileActive && fileMedia.kind === "video")
                ? ignoreMediaFps
                : setFps}
              error={error}
              showFps
              wasmModuleReady={!!wasmModule}
              matrixMode={!fileActive && (settings.matrixRain ?? false)}
            />
          );
        })()}
      />
    </>
  );
}
