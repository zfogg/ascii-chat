import { supportedVideoDecoders } from "./AnnexBVideoDecoder.js";
import { VideoUploadEncoder } from "./VideoUploadEncoder.js";

/** Probe the exact Annex B encoder configuration for both codecs. */
export async function supportedVideoEncoders(width: number, height: number, fps: number) {
  const results = await Promise.all(
    (["hevc", "h264"] as const).map(async (codec) =>
      await VideoUploadEncoder.supports(VideoUploadEncoder.configuration(codec, width, height, fps)) ? codec : null
    ),
  );
  return results.filter((codec) => codec !== null);
}

/** Probe real Annex B decoding and the requested encoding configuration. */
export async function probeVideoCodecs(width: number, height: number, fps: number) {
  const [encode, decode] = await Promise.all([
    supportedVideoEncoders(width, height, fps),
    supportedVideoDecoders(),
  ]);
  return { encode, decode };
}
