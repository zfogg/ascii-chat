import { type CompressedVideoEncoding, type VideoChunk, VideoUploadEncoder } from "ascii-chat/video";
import { VIDEO_CODEC_CAP_H264, VIDEO_CODEC_CAP_H265 } from "./packetBuilders";
export type VideoEncoding = "auto" | CompressedVideoEncoding | "raw";

/** Explicit HEVC requests must never silently fall back to raw pixels. */
export function getVideoEncoding(
  search = window.location.search,
): VideoEncoding {
  const value = new URLSearchParams(search).get("codec")?.toLowerCase();
  if (value === undefined || value === "auto") return "auto";
  if (value === "hevc" || value === "h265") return "hevc";
  if (["h264", "h.264", "avc", "x264"].includes(value ?? "")) return "h264";
  if (value === "raw") return "raw";
  throw new Error(
    `Unknown encoding "${value}". Use ?codec=hevc, ?codec=h.264, or ?codec=raw.`,
  );
}

/** Probe in preference order. Explicit selections never fall back. */
export async function selectVideoEncoder(
  encoding: VideoEncoding,
  width: number,
  height: number,
  fps: number,
  output: (chunk: VideoChunk, codec: CompressedVideoEncoding) => void,
  after?: CompressedVideoEncoding,
  hostCapabilities?: number,
): Promise<VideoUploadEncoder | null> {
  const candidates: CompressedVideoEncoding[] = encoding === "auto"
    ? after === "h264"
      ? []
      : after === "hevc"
      ? ["h264"]
      : ["hevc", "h264"]
    : encoding === "raw"
    ? []
    : [encoding];
  for (const codec of candidates) {
    const bit = codec === "hevc" ? VIDEO_CODEC_CAP_H265 : VIDEO_CODEC_CAP_H264;
    if (hostCapabilities !== undefined && !(hostCapabilities & bit)) {
      if (encoding !== "auto") {
        throw new Error(
          "The discovery host cannot receive "
            + (codec === "hevc" ? "HEVC" : "H.264")
            + " video.",
        );
      }
      continue;
    }
    const encoder = new VideoUploadEncoder(
      (chunk) => output(chunk, codec),
      codec,
    );
    try {
      await encoder.initialize(width, height, fps);
      return encoder;
    } catch (error) {
      encoder.destroy();
      if (encoding !== "auto") {
        const message = error instanceof Error ? error.message : String(error);
        throw new Error(`${message} Use ?codec=raw.`, { cause: error });
      }
      console.info(
        `[Client] ${encoder.label} unavailable; trying next encoding`,
        error,
      );
    }
  }
  return null;
}
