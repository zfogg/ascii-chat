import { Heading } from "@ascii-chat/shared/components";
import { AsciiChatDeviceSetupModal } from "@ascii-chat/shared/components/AsciiChatDeviceSetupModal";
import { acquireMediaStream } from "@ascii-chat/shared/devices/acquireMediaStream";
import {
  applyAudioOutputDevice,
  cameraConstraints,
  getMediaDevicePreferences,
  MEDIA_DEVICE_PREFERENCES_CHANGED,
  type MediaDevicePreferencesChange,
  microphoneConstraints,
} from "@ascii-chat/shared/devices/mediaDevicePreferences";
import { playMedia } from "@ascii-chat/shared/devices/playMedia";
import { useCameraExposure } from "@ascii-chat/shared/hooks/useCameraExposure";
import { type MediaSource, MediaSourceType } from "@ascii-chat/shared/utils";
import { reportCameraTrack } from "ascii-chat/capture/cameraRate";
import type { AsciiChatOptions } from "ascii-chat/options";
import { AudioSource } from "ascii-chat/options";
import type { AsciiRendererHandle } from "ascii-chat/react";
import { AsciiChatProvider, useAsciiChatContext } from "ascii-chat/react";
import { AsciiRenderer as AsciiCanvas } from "ascii-chat/react";
import { captureVisualizationAudio, useCanvasCapture } from "ascii-chat/video";
import {
  cleanupMirrorWasm,
  colorFilterValues,
  colorModeValues,
  convertFrameToAscii,
  createWasmModule,
  defaultBrowserSettings,
  getMirrorModule,
  initMirrorWasm,
  isWasmReady,
  type MirrorModule,
  paletteTypes,
  renderAudioVisualization,
  runtimeOptions,
  submitAudioVisualizationSamples,
  TextRenderer,
} from "ascii-chat/wasm";
import { useCallback, useEffect, useLayoutEffect, useRef, useState } from "react";
import { registerActiveDemo, unregisterActiveDemo } from "./activeDemo";
import type { DemoOption } from "./types";

interface MirrorDemoWidgetProps {
  webcamOnly?: boolean;
  demoVideo?: { src: string; title: string; href: string };
  demoOptions?: DemoOption[];
  defaultOptionIndex?: number;
  height?: string;
  minHeight?: number;
  showHeader?: boolean;
  showDebugLogs?: boolean;
  /** Contain preserves the full source; cover crops to fill the viewport. Defaults to contain. */
  contentFit?: "contain" | "cover";
  columns?: number;
  rows?: number;
}

function formatPlaybackTime(seconds: number): string {
  const total = Math.max(0, Math.floor(seconds));
  return `${Math.floor(total / 60)}:${String(total % 60).padStart(2, "0")}`;
}

let lastMatrixRain = false;

function activeDemoOptions() {
  const module = getMirrorModule();
  if (!module) throw new Error("WASM renderer is not initialized");
  return runtimeOptions(module);
}
function applyDemoOption(
  option: DemoOption,
  sourceFlipX: boolean,
  onMatrixRainChange?: (matrixMode: boolean) => void,
  onSetMatrixMode?: (mode: boolean) => void,
  onOptions?: (options: AsciiChatOptions) => void,
): void {
  const settings = option.settings;
  const matrixRainNow = settings.matrix_rain ?? false;
  const fft = settings.fft ?? false;
  const waveform = !fft && (settings.waveform ?? false);
  const options: AsciiChatOptions = {
    color_mode: settings.color_mode ?? colorModeValues[defaultBrowserSettings.colorMode],
    color_filter: settings.color_filter ?? colorFilterValues[defaultBrowserSettings.colorFilter],
    render_mode: settings.render_mode ?? defaultBrowserSettings.renderMode,
    renderer: settings.renderer
      ?? (defaultBrowserSettings.renderer === "glyph" ? TextRenderer.Glyph : TextRenderer.Luminance),
    stabilize: settings.stabilize ?? defaultBrowserSettings.stabilize,
    palette_type: settings.palette_custom !== undefined
      ? paletteTypes.custom
      : (settings.palette_type ?? paletteTypes[defaultBrowserSettings.palette]),
    ...(settings.palette_custom !== undefined ? { palette_custom: settings.palette_custom } : {}),
    matrix_rain: matrixRainNow && !fft && !waveform,
    waveform,
    fft,
    flip_x: settings.flip_x ?? sourceFlipX,
    flip_y: settings.flip_y ?? false,
    ...(settings.fps !== undefined ? { fps: settings.fps } : {}),
    face_follow: settings.face_follow ?? false,
    zalgo: settings.zalgo ?? 0,
  };
  if (onOptions) onOptions(options);
  else activeDemoOptions().applyPatch(options);
  onSetMatrixMode?.(matrixRainNow);
  if (matrixRainNow !== lastMatrixRain) {
    lastMatrixRain = matrixRainNow;
    onMatrixRainChange?.(matrixRainNow);
  }
}

export default function MirrorDemoWidget(props: MirrorDemoWidgetProps) {
  const initialOptions = props.demoOptions?.[props.defaultOptionIndex ?? 0]?.settings;
  return (
    <AsciiChatProvider
      initialOptions={initialOptions ?? {}}
      initialDevicePreferences={getMediaDevicePreferences}
    >
      <MirrorDemoWidgetContent {...props} />
    </AsciiChatProvider>
  );
}

function MirrorDemoWidgetContent({
  webcamOnly = false,
  demoVideo = {
    src: "/assets/demo-video-white-knuckles.webm",
    title: "OK Go — White Knuckles",
    href: "https://www.youtube.com/watch?v=nHlJODYBLKs",
  },
  demoOptions,
  defaultOptionIndex = 0,
  height = "400px",
  minHeight = 200,
  showHeader = true,
  showDebugLogs = import.meta.env.MODE !== "production",
  contentFit = "contain",
  columns,
  rows,
}: MirrorDemoWidgetProps) {
  const { options, setOptions, devicePreferences, setDevicePreferences } = useAsciiChatContext();
  const devicePreferencesRef = useRef(devicePreferences);
  const lastStoredPreferencesRef = useRef(getMediaDevicePreferences());
  useLayoutEffect(() => {
    devicePreferencesRef.current = devicePreferences;
  }, [devicePreferences]);
  const currentDevicePreferences = useCallback(() => {
    const stored = getMediaDevicePreferences();
    const previous = lastStoredPreferencesRef.current;
    if (
      stored.cameraId !== previous.cameraId
      || stored.microphoneId !== previous.microphoneId
      || stored.speakerId !== previous.speakerId
    ) {
      lastStoredPreferencesRef.current = stored;
      devicePreferencesRef.current = stored;
      setDevicePreferences(stored);
    }
    return devicePreferencesRef.current;
  }, [setDevicePreferences]);
  const [deviceSetupOpen, setDeviceSetupOpen] = useState(false);
  const [cameraTrack, setCameraTrack] = useState<MediaStreamTrack | null>(null);
  useCameraExposure(cameraTrack);
  const acquisitionRef = useRef<AbortController | null>(null);
  const [source, setSource] = useState<MediaSource>(null);
  const [loading, setLoading] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [wasmReady, setWasmReady] = useState(false);
  const [muted, setMuted] = useState(false);
  const [paused, setPaused] = useState(false);
  const [elapsedSeconds, setElapsedSeconds] = useState(0);
  const [durationSeconds, setDurationSeconds] = useState(0);
  const [termDims, setTermDims] = useState({ cols: 0, rows: 0 });
  const termDimsRef = useRef(termDims);
  const [debugLogs, setDebugLogs] = useState<string[]>([]);
  const [selectedOptionId, setSelectedOptionId] = useState<string | null>(
    demoOptions?.[defaultOptionIndex]?.id ?? null,
  );
  const [matrixMode, setMatrixMode] = useState(false);

  const rendererRef = useRef<AsciiRendererHandle>(null);
  const videoRef = useRef<HTMLVideoElement>(null);
  const canvasRef = useRef<HTMLCanvasElement>(null);
  const streamRef = useRef<MediaStream | null>(null);
  const frameIntervalRef = useRef<ReturnType<typeof setInterval> | null>(null);
  const sourceRef = useRef<MediaSource>(null);
  const frameCountRef = useRef(0);
  const audioContextRef = useRef<AudioContext | null>(null);
  const audioInputRef = useRef<GainNode | null>(null);
  const disposeAudioCaptureRef = useRef<(() => void) | null>(null);
  const mediaElementSourceRef = useRef<MediaElementAudioSourceNode | null>(null);
  const microphoneSourceRef = useRef<MediaStreamAudioSourceNode | null>(null);
  const audioOutputConnectedRef = useRef(false);
  const audioDiagnosticLoggedRef = useRef(false);

  const selectedOption = demoOptions?.find((o) => o.id === selectedOptionId) ?? null;

  useEffect(() => {
    if (!wasmReady || !Object.keys(options).length) return;
    try {
      activeDemoOptions().applyPatch(options);
    } catch (cause) {
      setError(cause instanceof Error ? cause.message : String(cause));
    }
  }, [options, wasmReady]);

  const { captureFrame } = useCanvasCapture(videoRef, canvasRef, {
    faceFollow: options.face_follow ?? false,
    faceFollowDebug: selectedOption?.faceFollowDebug ?? false,
  });

  const addDebugLog = useCallback((msg: string) => {
    const timestamp = new Date().toLocaleTimeString();
    const logMsg = `[${timestamp}] ${msg}`;
    console.log(logMsg);
    setDebugLogs((prev) => [...prev, logMsg].slice(-15));
  }, []);

  const initWasm = useCallback(async () => {
    if (isWasmReady()) {
      setWasmReady(true);
      return;
    }

    addDebugLog("Loading WASM module...");

    // Build the initial options from the first demo option's settings.
    const initialOptions: Record<string, number | boolean> = {};
    const initialOption = selectedOption ?? demoOptions?.[defaultOptionIndex];
    if (initialOption?.settings?.matrix_rain) {
      initialOptions["matrix_rain"] = true;
    }
    if (initialOption?.settings?.waveform || initialOption?.settings?.fft) {
      initialOptions["audio_source"] = AudioSource.Media;
    }
    if (initialOption?.settings?.waveform) initialOptions["waveform"] = true;
    if (initialOption?.settings?.fft) initialOptions["fft"] = true;

    await initMirrorWasm((overrides) => createWasmModule<MirrorModule>("mirror", overrides), {
      initialOptions,
      pthreadPoolSize: 0,
    });

    setWasmReady(true);
  }, [addDebugLog, demoOptions, defaultOptionIndex, selectedOption]);

  const stop = useCallback(() => {
    acquisitionRef.current?.abort();
    acquisitionRef.current = null;
    setCameraTrack(null);
    setLoading(false);
    if (frameIntervalRef.current) {
      clearInterval(frameIntervalRef.current);
      frameIntervalRef.current = null;
    }
    if (streamRef.current) {
      streamRef.current.getTracks().forEach((t) => t.stop());
      streamRef.current = null;
    }
    microphoneSourceRef.current?.disconnect();
    microphoneSourceRef.current = null;
    if (videoRef.current) {
      videoRef.current.pause();
      videoRef.current.srcObject = null;
      videoRef.current.src = "";
    }
    rendererRef.current?.clear();
    setSource(null);
    sourceRef.current = null;
    setMuted(false);
    setPaused(false);
  }, []);

  const applySelectedOption = useCallback(
    (sourceFlipX: boolean) => {
      if (selectedOption && isWasmReady()) {
        applyDemoOption(
          selectedOption,
          sourceFlipX,
          () => {
            rendererRef.current?.recreateRenderer();
          },
          setMatrixMode,
          setOptions,
        );
      }
    },
    [selectedOption, setOptions],
  );

  const startWebcam = useCallback(async () => {
    stop();
    const owner = new AbortController();
    acquisitionRef.current = owner;
    rendererRef.current?.clear();
    setLoading(true);
    setError(null);
    try {
      registerActiveDemo(stop);
      await initWasm();
      owner.signal.throwIfAborted();

      const preferences = currentDevicePreferences();
      const stream = await acquireMediaStream(
        {
          video: cameraConstraints(preferences.cameraId, {
            width: { ideal: 640 },
            height: { ideal: 480 },
            facingMode: "user",
          }),
          audio: false,
        },
        owner.signal,
      );

      streamRef.current = stream;
      if (videoRef.current) {
        videoRef.current.srcObject = stream;
        await playMedia(videoRef.current, owner.signal);
        if (canvasRef.current) {
          canvasRef.current.width = videoRef.current.videoWidth;
          canvasRef.current.height = videoRef.current.videoHeight;
        }
      }
      owner.signal.throwIfAborted();
      const track = stream.getVideoTracks()[0];
      if (track) {
        reportCameraTrack(track);
        setCameraTrack(track);
      }

      const sourceFlipX = true;
      activeDemoOptions().applyPatch({ flip_x: sourceFlipX, flip_y: false });
      applySelectedOption(sourceFlipX);

      if (termDims.cols > 0 && termDims.rows > 0) {
        activeDemoOptions().applyPatch({
          width: termDims.cols,
          height: termDims.rows,
        });
      }

      sourceRef.current = MediaSourceType.WEBCAM;
      setSource(MediaSourceType.WEBCAM);
    } catch (err) {
      if (owner.signal.aborted) return;
      streamRef.current?.getTracks().forEach((track) => track.stop());
      streamRef.current = null;

      setError(`Camera access failed: ${err instanceof Error ? err.message : String(err)}`);
    } finally {
      if (acquisitionRef.current === owner) setLoading(false);
    }
  }, [initWasm, stop, applySelectedOption, termDims]);

  const ensureAudioCapture = useCallback(async (playThrough: boolean) => {
    let audioContext = audioContextRef.current;
    if (!audioContext) {
      audioContext = new AudioContext({ sampleRate: 48000 });
      const analyser = audioContext.createGain();
      disposeAudioCaptureRef.current = captureVisualizationAudio(
        audioContext,
        analyser,
        (samples) => {
          const source = sourceRef.current;
          if (
            !isWasmReady()
            || !source
            || (source === MediaSourceType.FILE && videoRef.current?.paused)
          ) {
            return;
          }
          submitAudioVisualizationSamples(
            samples,
            source === MediaSourceType.MICROPHONE ? "microphone" : "media",
          );
        },
      );
      audioContextRef.current = audioContext;
      audioInputRef.current = analyser;
    }
    const analyser = audioInputRef.current!;
    if (playThrough && !audioOutputConnectedRef.current) {
      analyser.connect(audioContext.destination);
      audioOutputConnectedRef.current = true;
    } else if (!playThrough && audioOutputConnectedRef.current) {
      analyser.disconnect(audioContext.destination);
      audioOutputConnectedRef.current = false;
    }
    await applyAudioOutputDevice(audioContext, currentDevicePreferences().speakerId);
    await audioContext.resume();
  }, []);

  const startAudioAnalysis = useCallback(async () => {
    const video = videoRef.current;
    if (!video) throw new Error("Demo video is not ready");
    await ensureAudioCapture(true);
    if (!mediaElementSourceRef.current) {
      const mediaSource = audioContextRef.current!.createMediaElementSource(video);
      mediaSource.connect(audioInputRef.current!);
      mediaElementSourceRef.current = mediaSource;
    }
  }, [ensureAudioCapture]);

  const startMicrophone = useCallback(async () => {
    stop();
    const owner = new AbortController();
    acquisitionRef.current = owner;
    rendererRef.current?.clear();
    setLoading(true);
    setError(null);
    setDebugLogs([]);
    try {
      registerActiveDemo(stop);
      await initWasm();
      owner.signal.throwIfAborted();
      const stream = await acquireMediaStream(
        {
          audio: microphoneConstraints(currentDevicePreferences().microphoneId),
          video: false,
        },
        owner.signal,
      );
      streamRef.current = stream;
      await ensureAudioCapture(false);
      owner.signal.throwIfAborted();
      microphoneSourceRef.current = audioContextRef.current!.createMediaStreamSource(stream);
      microphoneSourceRef.current.connect(audioInputRef.current!);
      applySelectedOption(false);
      if (termDims.cols > 0 && termDims.rows > 0) {
        activeDemoOptions().applyPatch({
          width: termDims.cols,
          height: termDims.rows,
        });
      }
      sourceRef.current = MediaSourceType.MICROPHONE;
      setSource(MediaSourceType.MICROPHONE);
    } catch (err) {
      if (owner.signal.aborted) return;
      streamRef.current?.getTracks().forEach((track) => track.stop());
      streamRef.current = null;
      setError(`Microphone access failed: ${err instanceof Error ? err.message : String(err)}`);
    } finally {
      if (acquisitionRef.current === owner) setLoading(false);
    }
  }, [stop, initWasm, ensureAudioCapture, applySelectedOption, termDims]);

  const startDemo = useCallback(async () => {
    stop();
    rendererRef.current?.clear();
    setLoading(true);
    setError(null);
    setDebugLogs([]);
    audioDiagnosticLoggedRef.current = false;
    addDebugLog("Starting demo...");
    try {
      registerActiveDemo(stop);
      addDebugLog("Initializing WASM...");
      await initWasm();
      addDebugLog("WASM initialized");

      if (videoRef.current) {
        addDebugLog("Setting up video element");
        videoRef.current.src = demoVideo.src;
        // Don't set crossOrigin for same-domain resources
        // (production server doesn't provide CORS headers)
        videoRef.current.loop = true;
        videoRef.current.muted = true;
        videoRef.current.playsInline = true;

        await new Promise<void>((resolve, reject) => {
          const loadedMetadataHandler = () => {
            addDebugLog(
              `Video metadata loaded: ${videoRef.current!.videoWidth}x${videoRef.current!.videoHeight}`,
            );
            if (canvasRef.current) {
              // Set canvas to video dimensions to preserve aspect ratio
              canvasRef.current.width = videoRef.current!.videoWidth;
              canvasRef.current.height = videoRef.current!.videoHeight;
            }
            resolve();
          };

          const errorHandler = () => {
            const video = videoRef.current!;
            const errorCode = video.error?.code;
            const errorMsg = video.error?.message || "Unknown error";
            const videoSrc = video.src;
            const errorText = `Video error code ${errorCode}: ${errorMsg} (src: ${videoSrc})`;
            addDebugLog(errorText);
            // Always log to console for production debugging
            console.error("[MirrorDemoWidget]", errorText);
            reject(new Error(errorText));
          };

          addDebugLog("Waiting for video metadata...");
          videoRef.current!.addEventListener("loadedmetadata", loadedMetadataHandler, {
            once: true,
          });
          videoRef.current!.addEventListener("error", errorHandler, {
            once: true,
          });

          // Add timeout for debugging
          const timeout = setTimeout(() => {
            videoRef.current!.removeEventListener("loadedmetadata", loadedMetadataHandler);
            videoRef.current!.removeEventListener("error", errorHandler);
            addDebugLog("Video load timeout - metadata not received");
            reject(new Error("Video metadata load timeout"));
          }, 5000);

          // Store reference to clear timeout on success
          const originalResolve = resolve;
          resolve = () => {
            clearTimeout(timeout);
            originalResolve();
          };
        });

        if (selectedOption?.settings.waveform || selectedOption?.settings.fft) {
          // The analyzer receives the media element's WebAudio output. Keep the
          // element unmuted before connecting it to the graph.
          videoRef.current!.muted = false;
          await startAudioAnalysis();
          addDebugLog("Audio analyzer connected to WASM visualization input");
        }

        addDebugLog("Playing video...");
        await applyAudioOutputDevice(videoRef.current, currentDevicePreferences().speakerId);
        await videoRef.current.play();
        addDebugLog("Video playing, unmuting...");
        videoRef.current.muted = false;
      }

      const sourceFlipX = false;
      activeDemoOptions().applyPatch({ flip_x: sourceFlipX, flip_y: false });
      applySelectedOption(sourceFlipX);

      // Re-sync terminal dimensions now that the video is playing,
      // in case xterm measured dimensions before the layout settled
      if (termDims.cols > 0 && termDims.rows > 0) {
        activeDemoOptions().applyPatch({
          width: termDims.cols,
          height: termDims.rows,
        });
      }

      sourceRef.current = MediaSourceType.FILE;
      addDebugLog("Demo started successfully");
      setSource(MediaSourceType.FILE);
      if (selectedOption?.settings.waveform || selectedOption?.settings.fft) {
        if (frameIntervalRef.current) clearInterval(frameIntervalRef.current);
        frameIntervalRef.current = setInterval(() => {
          const analyser = audioInputRef.current;
          const renderer = rendererRef.current;
          if (!analyser || !renderer || !isWasmReady()) return;
          try {
            const dims = termDimsRef.current;
            const frame = renderAudioVisualization(dims.cols, dims.rows, "media");
            if (frame) renderer.writeFrame(frame);
          } catch (error) {
            if (!audioDiagnosticLoggedRef.current) {
              addDebugLog(
                `Waveform render error: ${error instanceof Error ? error.message : String(error)}`,
              );
              audioDiagnosticLoggedRef.current = true;
            }
          }
        }, 1000 / 24);
      }
    } catch (err) {
      const errorMsg = err instanceof Error ? err.message : String(err);
      addDebugLog(`ERROR: ${errorMsg}`);
      setError(`Demo failed: ${errorMsg}`);
    } finally {
      setLoading(false);
    }
  }, [
    initWasm,
    stop,
    applySelectedOption,
    addDebugLog,
    termDims,
    selectedOption,
    startAudioAnalysis,
    demoVideo.src,
  ]);

  const togglePause = useCallback(() => {
    if (videoRef.current) {
      if (videoRef.current.paused) {
        void videoRef.current.play();
        setPaused(false);
      } else {
        videoRef.current.pause();
        setPaused(true);
      }
    }
  }, []);

  const restart = useCallback(() => {
    if (videoRef.current) {
      videoRef.current.currentTime = 0;
      void videoRef.current.play();
      setPaused(false);
    }
  }, []);

  const toggleMute = useCallback(() => {
    if (videoRef.current) {
      videoRef.current.muted = !videoRef.current.muted;
      setMuted(videoRef.current.muted);
    }
  }, []);

  const switchOption = useCallback(
    (option: DemoOption) => {
      setSelectedOptionId(option.id);
      if (!isWasmReady() || !source) setOptions(option.settings);
      if (isWasmReady() && source) {
        const sourceFlipX = source === MediaSourceType.WEBCAM;
        applyDemoOption(
          option,
          sourceFlipX,
          () => {
            rendererRef.current?.recreateRenderer();
          },
          setMatrixMode,
          setOptions,
        );
        if (source === MediaSourceType.FILE && (option.settings.waveform || option.settings.fft)) {
          void startAudioAnalysis().catch((err: unknown) => {
            setError(err instanceof Error ? err.message : String(err));
          });
        }
      }
    },
    [source, startAudioAnalysis, setOptions],
  );

  useEffect(() => {
    if (wasmReady && termDims.cols > 0 && termDims.rows > 0) {
      try {
        activeDemoOptions().applyPatch({
          width: termDims.cols,
          height: termDims.rows,
        });
      } catch (err) {
        console.error("[MirrorDemoWidget] Failed to sync dimensions:", err);
      }
    }
  }, [termDims, wasmReady]);

  useEffect(() => {
    if (source !== null && sourceRef.current !== source) {
      stop();
      setError("The previous demo source stopped. Start a source to continue.");
    }
  }, [source, stop]);

  useEffect(() => {
    if (!source || !wasmReady) return;
    if (termDims.cols <= 0 || termDims.rows <= 0) return;
    if (
      (selectedOption?.settings.waveform || selectedOption?.settings.fft)
      && frameIntervalRef.current
    ) {
      return;
    }

    const interval = setInterval(() => {
      if (!isWasmReady() || !rendererRef.current || !canvasRef.current || !videoRef.current) {
        return;
      }

      if (selectedOption?.settings.waveform || selectedOption?.settings.fft) {
        const analyser = audioInputRef.current;
        if (analyser) {
          const audioSource = source === MediaSourceType.MICROPHONE ? "microphone" : "media";
          const audioFrame = renderAudioVisualization(termDims.cols, termDims.rows, audioSource);
          if (audioFrame) rendererRef.current.writeFrame(audioFrame);
          return;
        }
      }

      const frame = captureFrame();
      if (!frame) return;

      const expectedSize = frame.width * frame.height * 4;
      if (frame.data.length !== expectedSize) return;

      try {
        const ascii = convertFrameToAscii(frame.data, frame.width, frame.height, contentFit);
        if (ascii) {
          frameCountRef.current++;

          // Log raw output for debugging UTF-8 rendering
          if (frameCountRef.current % 30 === 0) {
            // Log every 30 frames to avoid spam
            // Find a chunk with non-ASCII to inspect
            let sampleIdx = 0;
            for (let i = 0; i < Math.min(500, ascii.length); i++) {
              if (ascii.charCodeAt(i) > 127) {
                sampleIdx = i;
                break;
              }
            }

            const sample = ascii.substring(sampleIdx, Math.min(sampleIdx + 50, ascii.length));
            const bytes = Array.from(sample)
              .map((c) => c.charCodeAt(0).toString(16).padStart(2, "0"))
              .join(" ");
            // eslint-disable-next-line no-control-regex
            const visible = sample.replace(/[\0-\u001f\u007f-\u009f]/gu, ".");

            console.log(`[UTF8 RENDER] Frame ${frameCountRef.current}:`);
            console.log(`  Sample text: "${visible}"`);
            console.log(`  Byte values: ${bytes}`);
            console.log(`  First 200 chars:`, ascii.substring(0, 200));
          }

          rendererRef.current.writeFrame(ascii);
        }
      } catch (err) {
        console.error("[MirrorDemoWidget] Render error:", err);
      }
    }, 1000 / 24);

    frameIntervalRef.current = interval;
    return () => {
      clearInterval(interval);
      if (frameIntervalRef.current === interval) {
        frameIntervalRef.current = null;
      }
    };
  }, [source, wasmReady, termDims, captureFrame, selectedOption, addDebugLog, contentFit]);

  useEffect(() => {
    const changed = (event: Event) => {
      const detail = (event as CustomEvent<MediaDevicePreferencesChange>).detail;
      const keys = detail?.changedKeys;
      if (sourceRef.current === MediaSourceType.WEBCAM && (!keys || keys.includes("cameraId"))) {
        void startWebcam();
      } else if (
        sourceRef.current === MediaSourceType.MICROPHONE
        && (!keys || keys.includes("microphoneId"))
      ) {
        void startMicrophone();
      }
      if (!keys || keys.includes("speakerId")) {
        const target = audioContextRef.current ?? videoRef.current;
        if (target) {
          void applyAudioOutputDevice(target, currentDevicePreferences().speakerId).catch((cause) =>
            setError(String(cause))
          );
        }
      }
    };
    const stored = (event: StorageEvent) => {
      if (event.key === "ascii-chat.media-devices" || event.key === null) {
        changed(event);
      }
    };
    window.addEventListener(MEDIA_DEVICE_PREFERENCES_CHANGED, changed);
    window.addEventListener("storage", stored);
    return () => {
      window.removeEventListener(MEDIA_DEVICE_PREFERENCES_CHANGED, changed);
      window.removeEventListener("storage", stored);
    };
  }, [startWebcam, startMicrophone]);

  useEffect(() => {
    const stopFn = stop;
    return () => {
      stopFn();
      disposeAudioCaptureRef.current?.();
      disposeAudioCaptureRef.current = null;
      void audioContextRef.current?.close();
      audioContextRef.current = null;
      audioInputRef.current = null;
      unregisterActiveDemo(stopFn);
      cleanupMirrorWasm();
    };
  }, [stop]);

  const handleDimensionsChange = useCallback((dims: { cols: number; rows: number }) => {
    termDimsRef.current = dims;
    setTermDims(dims);
  }, []);

  const hasOptions = demoOptions && demoOptions.length > 0;
  const isAudioVisualization = options.waveform || options.fft;

  return (
    <div className="mb-8" data-demo-widget>
      {showHeader && (
        <Heading level={3} className="heading-3 text-green-300 mb-3">
          🎮 Try it right now
        </Heading>
      )}
      <div
        style={{
          position: "fixed",
          bottom: 0,
          right: 0,
          width: "1px",
          height: "1px",
          overflow: "hidden",
          pointerEvents: "none",
        }}
      >
        <video
          ref={videoRef}
          onTimeUpdate={(event) => setElapsedSeconds(Math.floor(event.currentTarget.currentTime))}
          onDurationChange={(event) => {
            const duration = event.currentTarget.duration;
            setDurationSeconds(Number.isFinite(duration) ? duration : 0);
          }}
          autoPlay
          muted
          playsInline
          style={{ width: "640px", height: "480px" }}
        />
        <canvas ref={canvasRef} />
      </div>

      <div
        className="relative bg-[#0c0c0c] overflow-hidden demo-widget-container"
        style={{
          "--demo-widget-height": height,
          "--demo-widget-min-height": `${minHeight}px`,
        } as unknown as React.CSSProperties}
      >
        <div className="demo-widget-inner">
          <AsciiCanvas
            clientLikeKind="mirror"
            ref={rendererRef}
            contentFit={contentFit}
            {...(columns === undefined ? {} : { columns })}
            {...(rows === undefined ? {} : { rows })}
            keyboardEnabled={false}
            splashEnabled={false}
            onDimensionsChange={handleDimensionsChange}
            showFps={false}
            wasmModuleReady={wasmReady}
            matrixMode={matrixMode}
            zalgo={options.zalgo ?? 0}
          />
        </div>

        {/* Overlay container - explicitly sized to avoid iOS layout issues */}
        <div
          className="absolute pointer-events-none"
          style={{
            top: 0,
            left: 0,
            right: 0,
            bottom: 0,
            width: "100%",
            height: "100%",
          }}
        >
          {source === MediaSourceType.FILE && durationSeconds > 0 && (
            <span
              className="absolute top-2 left-3 z-10 rounded bg-neutral-500/40 px-2 py-1 font-mono text-sm tabular-nums text-white/80 select-none"
              style={{ textShadow: "0 1px 3px #000, 0 0 6px #000" }}
              aria-label="Video playback time"
            >
              {formatPlaybackTime(elapsedSeconds)} / {formatPlaybackTime(durationSeconds)}
            </span>
          )}
          {!source && (
            <div className="absolute inset-0 flex flex-col items-center justify-center gap-3 pointer-events-auto">
              <p className="text-gray-200 text-sm sm:text-base bg-gray-800 px-2 py-1 rounded">
                Select an option
              </p>
              {hasOptions && (
                <div className="flex flex-wrap gap-2 justify-center px-4 max-w-full">
                  {demoOptions.map((opt) => (
                    <button
                      key={opt.id}
                      aria-pressed={selectedOptionId === opt.id}
                      onClick={() => switchOption(opt)}
                      className={`px-3 py-1 rounded text-xs font-medium transition-colors cursor-pointer ${
                        selectedOptionId === opt.id
                          ? "bg-green-700 hover:bg-green-600 text-white"
                          : "bg-gray-700 text-gray-300 hover:bg-gray-600 hover:scale-110 transform transition-transform"
                      }`}
                    >
                      {opt.label}
                    </button>
                  ))}
                </div>
              )}
              {hasOptions && selectedOption?.description && (
                <p className="text-gray-200 text-xs text-center px-2 py-1 bg-gray-800 rounded">
                  {selectedOption.description}
                </p>
              )}
              <div className="flex gap-3">
                {isAudioVisualization
                  ? (
                    <button
                      onClick={startMicrophone}
                      disabled={loading}
                      className="px-4 py-2 rounded bg-cyan-600 hover:bg-cyan-500 hover:scale-110 transform transition-transform cursor-pointer text-white text-sm font-medium disabled:cursor-not-allowed disabled:opacity-50"
                    >
                      {loading ? "Loading..." : "Microphone"}
                    </button>
                  )
                  : (
                    <button
                      onClick={startWebcam}
                      disabled={loading}
                      className="px-4 py-2 rounded bg-cyan-600 hover:bg-cyan-500 hover:scale-110 transform transition-transform cursor-pointer text-white text-sm font-medium disabled:cursor-not-allowed disabled:opacity-50"
                    >
                      {loading ? "Loading..." : "Webcam"}
                    </button>
                  )}
                {!webcamOnly && (
                  <button
                    onClick={startDemo}
                    disabled={loading}
                    className="px-4 py-2 rounded bg-purple-600 hover:bg-purple-500 hover:scale-110 transform transition-transform cursor-pointer text-white text-sm font-medium disabled:cursor-not-allowed disabled:opacity-50"
                  >
                    {loading ? "Loading..." : isAudioVisualization ? "Demo Audio" : "Demo Video"}
                  </button>
                )}
              </div>
              {error && <p className="text-red-400 text-xs mt-1">{error}</p>}
            </div>
          )}

          {source && (
            <>
              {source === MediaSourceType.FILE && (
                <div className="absolute bottom-2 right-2 flex gap-2 z-10 pointer-events-auto">
                  <button
                    onClick={togglePause}
                    className={`px-3 py-1 rounded text-xs font-medium transition-colors ${
                      paused
                        ? "bg-green-700/80 hover:bg-green-600 text-white"
                        : "bg-gray-800/80 hover:bg-gray-700 text-gray-300"
                    } cursor-pointer`}
                  >
                    {paused ? "Play" : "Pause"}
                  </button>
                  <button
                    onClick={restart}
                    className="px-3 py-1 rounded text-xs font-medium transition-colors bg-gray-800/80 hover:bg-gray-700 text-gray-300 cursor-pointer"
                  >
                    Restart
                  </button>
                  <button
                    onClick={toggleMute}
                    className={`px-3 py-1 rounded text-xs font-medium transition-colors ${
                      muted
                        ? "bg-green-700/80 hover:bg-green-600 text-white"
                        : "bg-gray-800/80 hover:bg-gray-700 text-gray-300"
                    } cursor-pointer`}
                  >
                    {muted ? "Unmute" : "Mute"}
                  </button>
                </div>
              )}
              {hasOptions && (
                <div className="absolute bottom-2 left-2 right-2 flex flex-wrap gap-1 z-10 pointer-events-auto max-w-[65%]">
                  {demoOptions.map((opt) => (
                    <button
                      key={opt.id}
                      aria-pressed={selectedOptionId === opt.id}
                      onClick={() => switchOption(opt)}
                      className={`px-2 py-0.5 rounded text-xs font-medium transition-colors cursor-pointer ${
                        selectedOptionId === opt.id
                          ? "bg-green-700/80 hover:bg-green-600 text-white"
                          : "bg-gray-800/80 text-gray-400 hover:bg-gray-700 hover:scale-110 transform transition-transform"
                      }`}
                    >
                      {opt.label}
                    </button>
                  ))}
                </div>
              )}
            </>
          )}
        </div>

        {/* Stop button - floats directly over canvas */}
        {source && (
          <button
            onClick={stop}
            className="absolute top-2 right-2 px-3 py-1 rounded bg-red-700/80 hover:bg-red-600 text-white text-xs font-medium transition-colors cursor-pointer z-20"
          >
            Stop
          </button>
        )}
      </div>

      {/* Debug logs panel (dev only) */}
      {showDebugLogs && debugLogs.length > 0 && (
        <div className="mt-2 bg-gray-950 border border-gray-700 rounded p-2 max-h-32 overflow-y-auto">
          <p className="text-gray-500 text-xs font-medium mb-1">Debug Logs:</p>
          {debugLogs.map((log, i) => (
            <div
              key={i}
              className={`text-xs font-mono ${log.includes("ERROR") ? "text-red-400" : "text-green-400"}`}
            >
              {log}
            </div>
          ))}
        </div>
      )}

      {!webcamOnly && (
        <p className="text-gray-600 text-xs mt-2 sm:text-right">
          {isAudioVisualization ? "Demo audio:" : "Demo video:"}{" "}
          <a
            href={demoVideo.href}
            className="text-gray-500 hover:text-gray-400 underline"
            target="_blank"
            rel="noopener noreferrer"
          >
            {demoVideo.title}
          </a>
        </p>
      )}
      <p className="mt-2 text-xs sm:text-right">
        <button
          type="button"
          className="cursor-pointer text-gray-200 underline hover:text-white"
          onClick={() => setDeviceSetupOpen(true)}
        >
          Device setup
        </button>
      </p>
      <AsciiChatDeviceSetupModal
        open={deviceSetupOpen}
        onClose={() => setDeviceSetupOpen(false)}
        preferences={devicePreferences}
        onPreferencesChange={setDevicePreferences}
      />
    </div>
  );
}
