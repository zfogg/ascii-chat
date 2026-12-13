/** Keep these bounds in sync with IMAGE_MAX_WIDTH and IMAGE_MAX_HEIGHT. */
export const VIDEO_MAX_WIDTH = 7680;
export const VIDEO_MAX_HEIGHT = 4320;

export function videoCodecString(codec: "h264" | "hevc", width: number, height: number): string {
  const above4k = width > 3840 || height > 2160;
  return codec === "hevc"
    ? above4k ? "hev1.1.6.L186.B0" : "hev1.1.6.L120.B0"
    : above4k
    ? "avc1.42E03E"
    : "avc1.42E01F";
}
