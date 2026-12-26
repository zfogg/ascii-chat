export interface VideoUploadTarget {
  width: number;
  height: number;
  cover: boolean;
  generation: number;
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
