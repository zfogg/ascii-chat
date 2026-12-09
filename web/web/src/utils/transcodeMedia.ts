import wasmURL from "@ffmpeg/core/wasm?url";
import coreURL from "@ffmpeg/core?url";
import { FFmpeg } from "@ffmpeg/ffmpeg";
import { type MediaProbe, nativeAudioSupported } from "./mediaBuffer";
import { extractMediaSubtitles, subtitleCommand, type SubtitleReceiver } from "./mediaSubtitles";
import { MAX_MEDIA_FILE_SIZE } from "./mediaUpload";
/** Lazy, same-origin FFmpeg worker; no media leaves the browser. */
export async function transcodeMedia(
  file: File,
  signal: AbortSignal,
  status: (message: string) => void,
  allowNative = false,
  subtitles?: SubtitleReceiver,
) {
  if (file.size > MAX_MEDIA_FILE_SIZE) {
    throw new Error(
      "Browser media inspection and conversion are limited to 8 GB. Trim or compress this file locally first.",
    );
  }
  signal.throwIfAborted();
  const ffmpeg = new FFmpeg();
  const cancel = () => ffmpeg.terminate();
  signal.addEventListener("abort", cancel, { once: true });
  try {
    status("Loading video converter...");
    await ffmpeg.load({ coreURL, wasmURL });
    signal.throwIfAborted();
    const input = new Uint8Array(await file.arrayBuffer());
    signal.throwIfAborted();
    await ffmpeg.writeFile("input", input);
    if (allowNative || subtitles) {
      try {
        status("Checking media tracks...");
        const probed = await ffmpeg.ffprobe([
          "-v",
          "error",
          "-show_entries",
          "stream=index,codec_type,codec_name,profile:stream_tags=language:stream_disposition=default,forced",
          "-of",
          "json",
          "input",
          "-o",
          "probe.json",
        ]);
        if (probed <= 0) {
          const data = await ffmpeg.readFile("probe.json");
          const probe = JSON.parse(typeof data === "string" ? data : new TextDecoder().decode(data)) as MediaProbe;
          if (subtitles) {
            subtitles.ready(
              await extractMediaSubtitles(probe, subtitles.locale, async (stream) => {
                try {
                  if (await ffmpeg.exec(subtitleCommand(stream)) > 0) return;
                  const bytes = await ffmpeg.readFile("subtitles.vtt");
                  return typeof bytes === "string" ? bytes : new TextDecoder().decode(bytes);
                } catch {
                  signal.throwIfAborted();
                  return undefined;
                } finally {
                  await ffmpeg.deleteFile("subtitles.vtt").catch(() => {});
                }
              }),
            );
          }
          if (allowNative && nativeAudioSupported(probe)) return file;
        }
      } catch {
        signal.throwIfAborted();
      }
    }
    status("Converting video and audio...");
    const result = await ffmpeg.exec([
      "-i",
      "input",
      "-map",
      "0:v:0",
      "-map",
      "0:a:0?",
      "-vf",
      "scale=w='min(1280,iw)':h='min(720,ih)':force_original_aspect_ratio=decrease:force_divisible_by=2",
      "-c:v",
      "libx264",
      "-preset",
      "ultrafast",
      "-crf",
      "23",
      "-pix_fmt",
      "yuv420p",
      "-c:a",
      "aac",
      "-b:a",
      "128k",
      "-ac",
      "2",
      "-movflags",
      "+faststart",
      "output.mp4",
    ]);
    if (result !== 0) {
      throw new Error(
        "FFmpeg could not decode this file's video/audio tracks.",
      );
    }
    const output = await ffmpeg.readFile("output.mp4");
    if (typeof output === "string") {
      throw new Error("Converter returned no video data.");
    }
    return new Blob([new Uint8Array(output)], { type: "video/mp4" });
  } finally {
    signal.removeEventListener("abort", cancel);
    ffmpeg.terminate();
  }
}
