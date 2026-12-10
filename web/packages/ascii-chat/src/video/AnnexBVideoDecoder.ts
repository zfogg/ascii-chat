import { VIDEO_MAX_HEIGHT, VIDEO_MAX_WIDTH, videoCodecString } from "./limits.js";
import type { CompressedVideoEncoding, VideoChunk } from "./VideoUploadEncoder.js";

export interface VideoPixels {
  pixels: Uint8Array;
  width: number;
  height: number;
}

function configuration(
  codec: CompressedVideoEncoding,
  width: number,
  height: number,
): VideoDecoderConfig {
  return {
    codec: videoCodecString(codec, width, height),
    codedWidth: width,
    codedHeight: height,
    optimizeForLatency: true,
    // WebCodecs expects Annex B for these codecs when description is absent.
  };
}

// Single black 320×240 Annex B keyframes, including parameter sets. A decoder
// can report config support before it has actually opened the platform codec.
const decodeSamples = [
  {
    codec: "h264",
    keyframe:
      "AAAAAWdCwA3aBQfsBEAAAAMAQAAADyPFCqgAAAABaM4PyAAAAWWIhDomKAAJAsnJycnJycnJycnJycnJycnJycnXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXgAAABZQMoiEOiYoAAkCycnJycnJycnJycnJycnJycnJyddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddeAAABZQGSIhDomKAAJAsnJycnJycnJycnJycnJycnJycnXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXgA==",
  },
  {
    codec: "hevc",
    keyframe:
      "AAAAAUABDAH//wFgAAADAJAAAAMAAAMAPLoCQAAAAAFCAQEBYAAAAwCQAAADAAADADygCggPFlukpMLwFoCAAAADAIAAAA8EAAAAAUQBwHGBEgAAASgBreDRF//TkXMi7rrtpxigAAADAAADAAADAAADAAADAAK8AAADAHhA",
  },
] as const;

async function canDecodeSample({
  keyframe,
  codec,
}: (typeof decodeSamples)[number]): Promise<boolean> {
  const config = configuration(codec, 320, 240);
  let decoder: VideoDecoder | undefined;
  let timer: ReturnType<typeof setTimeout> | undefined;
  try {
    if (!(await VideoDecoder.isConfigSupported(config)).supported) return false;
    return await new Promise<boolean>((resolve) => {
      timer = setTimeout(() => resolve(false), 3000);
      decoder = new VideoDecoder({
        output(frame) {
          frame.close();
          resolve(true);
        },
        error: () => resolve(false),
      });
      decoder.configure(config);
      decoder.decode(
        new EncodedVideoChunk({
          type: "key",
          timestamp: 0,
          data: Uint8Array.from(atob(keyframe), (byte) => byte.charCodeAt(0)),
        }),
      );
      void decoder.flush().then(
        () => resolve(false),
        () => resolve(false),
      );
    });
  } catch {
    return false;
  } finally {
    clearTimeout(timer);
    if (decoder && decoder.state !== "closed") decoder.close();
  }
}

export async function supportedVideoDecoders(): Promise<CompressedVideoEncoding[]> {
  if (
    typeof VideoDecoder === "undefined"
    || typeof EncodedVideoChunk === "undefined"
    || typeof VideoDecoder.isConfigSupported !== "function"
  ) {
    return [];
  }
  const results = await Promise.all(
    decodeSamples.map(async (sample) => (await canDecodeSample(sample)) ? sample.codec : null),
  );
  return results.filter((codec) => codec !== null);
}

/** Decode Annex B access units into tightly packed RGBA frames. */
export class AnnexBVideoDecoder {
  private decoder: VideoDecoder | null = null;
  private signature = "";
  private generation = 0;
  private timestamp = 0;
  private copying = false;
  private pending: {
    frame: VideoFrame;
    generation: number;
    label: string;
  } | null = null;
  constructor(
    private output: (frame: VideoPixels) => void,
    private failure: (error: Error) => void,
  ) {}
  decode(codec: CompressedVideoEncoding, chunk: VideoChunk): void {
    const { width, height, flags, data, timestamp } = chunk;
    const label = codec === "hevc" ? "HEVC" : "H.264";
    if (typeof VideoDecoder === "undefined") {
      throw new Error(`${label} decoding requires WebCodecs.`);
    }
    if (
      !Number.isInteger(width) || !Number.isInteger(height) || width < 1 || height < 1
      || width > VIDEO_MAX_WIDTH || height > VIDEO_MAX_HEIGHT
    ) {
      throw new Error("Invalid video dimensions.");
    }
    const signature = `${codec}:${width}:${height}`;
    if (signature !== this.signature || flags & 2) {
      this.destroy();
      if (!(flags & 1)) return;
      const generation = this.generation;
      this.decoder = new VideoDecoder({
        output: (frame) => {
          if (generation !== this.generation) {
            frame.close();
            return;
          }
          if (this.copying) {
            this.pending?.frame.close();
            this.pending = { frame, generation, label };
          } else this.copyFrame(frame, generation, label);
        },
        error: (error) => {
          if (generation === this.generation) {
            this.failure(
              new Error(`${label} decoding failed: ${error.message}`),
            );
          }
        },
      });
      try {
        this.decoder.configure(configuration(codec, width, height));
        this.signature = signature;
      } catch (error) {
        this.destroy();
        throw error;
      }
    }
    this.decoder!.decode(
      new EncodedVideoChunk({
        type: flags & 1 ? "key" : "delta",
        timestamp: timestamp ?? this.timestamp++,
        data,
      }),
    );
  }
  private copyFrame(frame: VideoFrame, generation: number, label: string) {
    const w = frame.displayWidth,
      h = frame.displayHeight;
    if (
      !Number.isInteger(w) || !Number.isInteger(h) || w < 1 || h < 1
      || w > VIDEO_MAX_WIDTH || h > VIDEO_MAX_HEIGHT
    ) {
      frame.close();
      if (generation === this.generation) this.failure(new Error(`${label} decoded invalid dimensions.`));
      return;
    }
    this.copying = true;
    const rgba = new Uint8Array(w * h * 4);
    void frame
      .copyTo(rgba, { format: "RGBA", layout: [{ offset: 0, stride: w * 4 }] })
      .then(() => {
        if (generation === this.generation) {
          this.output({ pixels: rgba, width: w, height: h });
        }
      })
      .catch((error) => {
        if (generation === this.generation) {
          this.failure(
            new Error(`${label} pixel conversion failed: ${String(error)}`),
          );
        }
      })
      .finally(() => {
        frame.close();
        this.copying = false;
        const pending = this.pending;
        this.pending = null;
        if (pending) {
          this.copyFrame(pending.frame, pending.generation, pending.label);
        }
      });
  }
  destroy() {
    this.generation++;
    this.pending?.frame.close();
    this.pending = null;
    if (this.decoder && this.decoder.state !== "closed") this.decoder.close();
    this.decoder = null;
    this.signature = "";
  }
}
