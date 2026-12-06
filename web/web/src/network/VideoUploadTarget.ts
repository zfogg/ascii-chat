export interface VideoUploadTarget {
  width: number;
  height: number;
  cover: boolean;
  generation: number;
}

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
    width > 3840
    || height > 2160
    || fit > 1
    || !generation
    || !width !== !height
    || (!width && fit)
  ) {
    return;
  }
  return { width, height, cover: fit === 1, generation };
}

/** Fit the source proportionally within a grid tile or cover a single-source view. */
export function videoUploadDimensions(
  width: number,
  height: number,
  target?: VideoUploadTarget,
) {
  if (!target?.width || !target.height) return { width, height };
  const widthLimits = target.width * height <= target.height * width;
  if (widthLimits !== target.cover) {
    if (target.width >= width) return { width, height };
    return {
      width: target.width,
      height: Math.ceil((height * target.width) / width),
    };
  }
  if (target.height >= height) return { width, height };
  return {
    width: Math.ceil((width * target.height) / height),
    height: target.height,
  };
}
