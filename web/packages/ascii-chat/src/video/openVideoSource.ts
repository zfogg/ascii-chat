import type { VideoPixels } from "./AnnexBVideoDecoder.js";

export type VideoSourceInput =
  | { kind: "camera"; options?: MediaStreamConstraints }
  | { kind: "screen"; options?: DisplayMediaStreamOptions }
  | { kind: "file"; file: Blob; loop?: boolean };

export interface VideoSource {
  readonly video: HTMLVideoElement;
  /** The caller owns the returned frame and must close it. */
  frame(timestamp?: number): VideoFrame;
  pixels(): VideoPixels;
  close(): void;
}

/** Open a local video file, webcam, or screen. Start screen capture from a user gesture. */
export async function openVideoSource(input: VideoSourceInput): Promise<VideoSource> {
  const video = document.createElement("video");
  video.muted = true;
  video.playsInline = true;
  let stream: MediaStream | undefined;
  let objectUrl: string | undefined;
  let closed = false;
  function close() {
    if (closed) return;
    closed = true;
    video.pause();
    video.srcObject = null;
    video.removeAttribute("src");
    video.load();
    stream?.getTracks().forEach((track) => track.stop());
    if (objectUrl) URL.revokeObjectURL(objectUrl);
  }
  try {
    if (input.kind === "file") {
      objectUrl = URL.createObjectURL(input.file);
      video.src = objectUrl;
      video.loop = input.loop ?? false;
    } else {
      stream = await (input.kind === "screen"
        ? navigator.mediaDevices.getDisplayMedia(input.options ?? { video: true })
        : navigator.mediaDevices.getUserMedia(input.options ?? { video: true }));
      video.srcObject = stream;
      const track = stream.getVideoTracks()[0];
      if (!track) throw new Error("Capture did not provide a video track");
      track.addEventListener("ended", close, { once: true });
    }
    await video.play();
  } catch (error) {
    close();
    throw error;
  }
  const canvas = document.createElement("canvas");
  function dimensions() {
    if (closed || video.readyState < HTMLMediaElement.HAVE_CURRENT_DATA) {
      throw new Error("Video source has no current frame");
    }
    return { width: video.videoWidth, height: video.videoHeight };
  }
  return {
    video,
    frame(timestamp = Math.round(performance.now() * 1000)) {
      dimensions();
      return new VideoFrame(video, { timestamp });
    },
    pixels() {
      const { width, height } = dimensions();
      if (canvas.width !== width || canvas.height !== height) {
        canvas.width = width;
        canvas.height = height;
      }
      const context = canvas.getContext("2d", { willReadFrequently: true });
      if (!context) throw new Error("Video capture requires a 2D canvas");
      context.drawImage(video, 0, 0);
      const { data } = context.getImageData(0, 0, width, height);
      return { pixels: new Uint8Array(data.buffer, data.byteOffset, data.byteLength), width, height };
    },
    close,
  };
}
