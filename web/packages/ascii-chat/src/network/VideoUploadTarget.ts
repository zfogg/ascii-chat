import type { VideoUploadTarget } from "../video/index.js";
import { VIDEO_MAX_HEIGHT, VIDEO_MAX_WIDTH } from "../video/limits.js";

/** VIDEO_UPLOAD_TARGET is four big-endian words, matching video_upload_target_packet_t. */
export function parseVideoUploadTarget(
  payload: Uint8Array,
): VideoUploadTarget | undefined {
  if (payload.byteLength !== 16) return;
  const view = new DataView(
    payload.buffer,
    payload.byteOffset,
    payload.byteLength,
  );
  const width = view.getUint32(0);
  const height = view.getUint32(4);
  const fit = view.getUint32(8);
  const generation = view.getUint32(12);
  if (
    width > VIDEO_MAX_WIDTH
    || height > VIDEO_MAX_HEIGHT
    || fit > 1
    || !generation
    || !width !== !height
    || (!width && fit)
  ) {
    return;
  }
  return { width, height, cover: fit === 1, generation };
}
