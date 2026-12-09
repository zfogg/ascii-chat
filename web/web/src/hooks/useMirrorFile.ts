import { useCanvasCapture } from "@ascii-chat/shared/hooks";
import { type RefObject, useCallback, useEffect, useRef, useState } from "react";
import { drawFaceFollow } from "../../../packages/shared/src/capture/faceFollow";
import type { BinarySettingsConfig } from "../components";
import { createGifPlayer } from "../utils/gifPlayer";
import type { MediaSubtitle } from "../utils/mediaSubtitles";
import { MAX_MEDIA_FILE_SIZE } from "../utils/mediaUpload";
import { playMedia } from "../utils/playMedia";
import type { StreamPlayback } from "../utils/streamMedia";
import type { MediaSource } from "./useClientLike";
import { MediaSourceType } from "./useClientLike";

type AttachFileCaptions = (video: HTMLVideoElement) => { ready: Promise<void>; dispose: () => void } | undefined;

interface Options {
  attachFileCaptions?: AttachFileCaptions | undefined;
  subtitleLocale?: string;
  settings?: BinarySettingsConfig;
  videoRef: RefObject<HTMLVideoElement | null>;
  captureWidth?: number;
  canvasRef: RefObject<HTMLCanvasElement | null>;
  stopWebcam: () => void;
  cancelStart: () => void;
  setIsWebcamRunning: (running: boolean) => void;
  setMediaSource: (source: MediaSource) => void;
  setError: (error: string) => void;
}

/** One owner for file URLs, pending loads, GIF timing, and audible video playback. */
export function useMirrorFile({
  attachFileCaptions,
  subtitleLocale,
  settings,
  videoRef,
  captureWidth = 640,
  canvasRef,
  stopWebcam,
  cancelStart,
  setIsWebcamRunning,
  setMediaSource,
  setError,
}: Options) {
  const [subtitles, setSubtitles] = useState<MediaSubtitle[]>([]);
  const [fileName, setFileName] = useState("");
  const [revision, setRevision] = useState(0);
  const [kind, setKind] = useState<"video" | "gif" | "image" | null>(null);
  const [loading, setLoading] = useState(false);
  const [status, setStatus] = useState("");
  const suspended = useRef(false);
  const resumePlayback = useRef(false);
  const [paused, setPaused] = useState(false);
  const [ended, setEnded] = useState(false);
  const [muted, setMuted] = useState(false);
  const [volume, setVolume] = useState(1);
  const owner = useRef<AbortController | null>(null);
  const streaming = useRef<StreamPlayback | null>(null);
  const release = useRef<(() => void) | null>(null);
  const activeVideo = useRef<HTMLVideoElement | null>(null);
  const captionTap = useRef<ReturnType<AttachFileCaptions>>(undefined);
  const attachCaptions = useRef<AttachFileCaptions | undefined>(undefined);
  useEffect(() => {
    attachCaptions.current = attachFileCaptions;
    captionTap.current?.dispose();
    const video = activeVideo.current;
    captionTap.current = video ? attachFileCaptions?.(video) : undefined;
  }, [attachFileCaptions]);
  const picture = useRef<((elapsed: number) => CanvasImageSource) | null>(null);
  const clock = useRef({ start: 0, elapsed: 0, paused: false });
  const { captureFrame: capture } = useCanvasCapture(
    videoRef,
    canvasRef,
    settings,
  );

  const dispose = useCallback(() => {
    owner.current?.abort();
    owner.current = null;
    activeVideo.current = null;
    captionTap.current?.dispose();
    captionTap.current = undefined;
    streaming.current = null;
    suspended.current = false;
    release.current?.();
    release.current = null;
    picture.current = null;
  }, []);
  useEffect(() => dispose, [dispose]);

  const stop = useCallback(() => {
    dispose();
    cancelStart();
    stopWebcam();
    setLoading(false);
    setEnded(false);
    setKind(null);
    setSubtitles([]);
    setFileName("");
    setStatus("");
  }, [dispose, cancelStart, stopWebcam]);

  const start = useCallback(
    async (file: File) => {
      if (file.size > MAX_MEDIA_FILE_SIZE) {
        setError("Files must be 8 GB or smaller.");
        return;
      }
      stop();
      const controller = new AbortController();
      owner.current = controller;
      const { signal } = controller;
      const subtitleSource = subtitleLocale === undefined ? undefined : {
        locale: subtitleLocale,
        ready(tracks: MediaSubtitle[]) {
          if (!signal.aborted) setSubtitles(tracks);
        },
      };
      setError("");
      setLoading(true);
      setStatus("Opening media...");
      setFileName(file.name);
      setRevision((value) => value + 1);
      const video = videoRef.current;
      const canvas = canvasRef.current;
      if (!video || !canvas) {
        setLoading(false);
        setError("Media renderer is not ready. Please try again.");
        return;
      }
      let url = URL.createObjectURL(file);
      const image = new Image();
      release.current = () => {
        image.removeAttribute("src");
        video.pause();
        video.srcObject = null;
        video.removeAttribute("src");
        video.load();
        URL.revokeObjectURL(url);
      };
      try {
        let width: number, height: number;
        const isGif = file.type === "image/gif" || /\.gif$/i.test(file.name);
        const isImage = file.type.startsWith("image/")
          || /\.(png|jpe?g|webp|avif|bmp)$/i.test(file.name);
        if (isGif) {
          const data = await file.arrayBuffer();
          if (signal.aborted) return;
          const gif = createGifPlayer(data);
          width = gif.width;
          height = gif.height;
          picture.current = (elapsed) => gif.draw(elapsed);
        } else if (isImage) {
          image.src = url;
          await image.decode();
          if (signal.aborted) return;
          width = image.naturalWidth;
          height = image.naturalHeight;
          picture.current = () => image;
        } else {
          video.srcObject = null;
          video.autoplay = false;
          video.loop = false;
          video.muted = false;
          video.volume = 1;
          video.playsInline = true;
          // Arm the audio tap before any native or transcoded playback starts.
          activeVideo.current = video;
          captionTap.current = attachCaptions.current?.(video);
          await captionTap.current?.ready;
          if (signal.aborted) return;
          video.src = url;
          const { transcodeMedia } = await import("../utils/transcodeMedia");
          if (signal.aborted) return;
          const allowNative = /\.(mp4|m4v|webm)$/i.test(file.name);
          // Probe audio even when the browser accepts the video track. A
          // successful play() does not guarantee that audio was decoded.
          const { streamMedia } = await import("../utils/streamMedia");
          if (signal.aborted) return;
          const progressive = await streamMedia(
            file,
            video,
            signal,
            setStatus,
            allowNative,
            setPaused,
            (error) => {
              if (!signal.aborted) {
                stop();
                setError(String(error));
              }
            },
            subtitleSource,
          );
          if (signal.aborted) return;
          if (progressive && !(progressive instanceof Blob)) {
            streaming.current = progressive;
          } else {
            const prepared = progressive
              ?? (await transcodeMedia(file, signal, setStatus, allowNative, subtitleSource));
            if (signal.aborted) return;
            if (prepared !== file) {
              URL.revokeObjectURL(url);
              url = URL.createObjectURL(prepared);
              video.src = url;
            }
            try {
              await playMedia(video, signal);
            } catch (error) {
              if (signal.aborted) return;
              if (
                prepared !== file
                || !(error instanceof DOMException)
                || error.name !== "NotSupportedError"
              ) {
                throw error;
              }
              const fallback = await streamMedia(
                file,
                video,
                signal,
                setStatus,
                false,
                setPaused,
                (error) => {
                  if (!signal.aborted) {
                    stop();
                    setError(String(error));
                  }
                },
                subtitleSource,
              );
              if (signal.aborted) return;
              if (fallback && !(fallback instanceof Blob)) {
                streaming.current = fallback;
              } else {
                const converted = await transcodeMedia(file, signal, setStatus, false, subtitleSource);
                if (signal.aborted) return;
                URL.revokeObjectURL(url);
                url = URL.createObjectURL(converted);
                video.src = url;
                await playMedia(video, signal);
              }
            }
            if (!streaming.current) setStatus("");
          }
          if (signal.aborted) return;
          width = video.videoWidth;
          height = video.videoHeight;
          if (!width || !height) {
            throw new Error("This file has no decodable video track.");
          }
          video.addEventListener(
            "error",
            () => {
              if (!signal.aborted) {
                stop();
                setError(
                  "Video decoding failed. Try MP4 (H.264/AAC) or WebM (VP8/VP9/Opus).",
                );
              }
            },
            { signal },
          );
        }
        // Bound pixel transfer to WASM while preserving the source aspect ratio.
        const scale = Math.min(
          1,
          Math.max(320, Math.min(1280, captureWidth)) / Math.max(width, height),
        );
        canvas.width = Math.max(1, Math.round(width * scale));
        canvas.height = Math.max(1, Math.round(height * scale));
        clock.current = { start: performance.now(), elapsed: 0, paused: false };
        setPaused(!picture.current && video.paused);
        setMuted(false);
        setVolume(1);
        setKind(isGif ? "gif" : isImage ? "image" : "video");
        setMediaSource(MediaSourceType.FILE);
        setIsWebcamRunning(true);
      } catch (error) {
        if (signal.aborted) return;
        stop();
        setError(
          `Cannot play "${file.name}". ${
            String(
              error,
            )
          } Try a browser-supported video such as MP4 (H.264/AAC) or WebM, or a GIF, PNG, or JPEG image.`,
        );
      } finally {
        if (!signal.aborted) setLoading(false);
      }
    },
    [
      subtitleLocale,
      stop,
      videoRef,
      canvasRef,
      captureWidth,
      setError,
      setMediaSource,
      setIsWebcamRunning,
    ],
  );

  const captureFrame = useCallback(() => {
    if (!picture.current) return capture();
    const canvas = canvasRef.current;
    const ctx = canvas?.getContext("2d", { willReadFrequently: true });
    if (!canvas || !ctx) return null;
    const timing = clock.current;
    const elapsed = timing.elapsed + (timing.paused ? 0 : performance.now() - timing.start);
    ctx.fillStyle = "black";
    ctx.fillRect(0, 0, canvas.width, canvas.height);
    drawFaceFollow(ctx, picture.current(elapsed), canvas);
    return capture(false);
  }, [canvasRef, capture]);

  const setSuspended = useCallback(
    (value: boolean) => {
      if (suspended.current === value) return;
      suspended.current = value;
      if (streaming.current) {
        streaming.current.setSuspended(value);
      } else if (picture.current) {
        const timing = clock.current;
        if (value) {
          resumePlayback.current = !timing.paused;
          if (!timing.paused) {
            timing.elapsed += performance.now() - timing.start;
          }
          timing.paused = true;
        } else {
          timing.start = performance.now();
          timing.paused = !resumePlayback.current;
        }
      } else if (videoRef.current) {
        if (value) {
          resumePlayback.current = !videoRef.current.paused;
          videoRef.current.pause();
        } else if (resumePlayback.current) {
          void videoRef.current
            .play()
            .catch((error: unknown) => setError(String(error)));
        }
      }
    },
    [videoRef, setError],
  );

  const togglePause = useCallback(() => {
    if (suspended.current) return;
    if (streaming.current) {
      streaming.current.togglePause();
      return;
    }
    if (picture.current) {
      const timing = clock.current;
      if (!timing.paused) timing.elapsed += performance.now() - timing.start;
      timing.start = performance.now();
      timing.paused = !timing.paused;
      setPaused(timing.paused);
    } else if (videoRef.current) {
      if (videoRef.current.paused) {
        void videoRef.current
          .play()
          .catch((error: unknown) => setError(String(error)));
      } else videoRef.current.pause();
    }
  }, [videoRef, setError]);

  const restart = useCallback(() => {
    setRevision((value) => value + 1);
    setEnded(false);
    if (streaming.current) {
      streaming.current.restart();
      return;
    }
    clock.current = { start: performance.now(), elapsed: 0, paused: false };
    setPaused(false);
    if (!picture.current && videoRef.current) {
      videoRef.current.currentTime = 0;
      void videoRef.current
        .play()
        .catch((error: unknown) => setError(String(error)));
    }
  }, [videoRef, setError]);

  useEffect(() => {
    const video = videoRef.current;
    if (!video) return;
    const sync = () => {
      if (picture.current) return;
      if (!streaming.current && !suspended.current) setPaused(video.paused);
      setEnded(video.ended);
      setMuted(video.muted);
      setVolume(video.volume);
    };
    const onSeek = () => setRevision((value) => value + 1);
    video.addEventListener("seeked", onSeek);
    const events = ["play", "pause", "ended", "seeked", "volumechange"];
    events.forEach((event) => video.addEventListener(event, sync));
    return () => {
      video.removeEventListener("seeked", onSeek);
      events.forEach((event) => video.removeEventListener(event, sync));
    };
  }, [videoRef]);

  return {
    start,
    stop,
    captureFrame,
    fileName,
    subtitles,
    revision,
    kind,
    loading,
    status,
    paused,
    ended,
    muted,
    volume,
    togglePause,
    restart,
    setSuspended,
  };
}
