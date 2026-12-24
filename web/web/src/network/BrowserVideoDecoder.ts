import { PacketType } from "../wasm/client";
import {
  buildImageFramePayload,
  VIDEO_CODEC_CAP_H264,
  VIDEO_CODEC_CAP_H265,
  VIDEO_CODEC_CAP_RGBA,
} from "./packetBuilders";

function configuration(
  hevc: boolean,
  width: number,
  height: number,
): VideoDecoderConfig {
  return {
    codec: hevc ? "hev1.1.6.L120.B0" : "avc1.42E01F",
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
    bit: VIDEO_CODEC_CAP_H264,
    hevc: false,
    keyframe:
      "AAAAAWdCwA3aBQfsBEAAAAMAQAAADyPFCqgAAAABaM4PyAAAAWWIhDomKAAJAsnJycnJycnJycnJycnJycnJycnXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXgAAABZQMoiEOiYoAAkCycnJycnJycnJycnJycnJycnJyddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddeAAABZQGSIhDomKAAJAsnJycnJycnJycnJycnJycnJycnXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXgA==",
  },
  {
    bit: VIDEO_CODEC_CAP_H265,
    hevc: true,
    keyframe:
      "AAAAAUABDAH//wFgAAADAJAAAAMAAAMAPLoCQAAAAAFCAQEBYAAAAwCQAAADAAADADygCggPFlukpMLwFoCAAAADAIAAAA8EAAAAAUQBwHGBEgAAASgBreDRF//TkXMi7rrtpxigAAADAAADAAADAAADAAADAAK8AAADAHhA",
  },
];

async function canDecodeSample({
  keyframe,
  hevc,
}: (typeof decodeSamples)[number]): Promise<boolean> {
  const config = configuration(hevc, 320, 240);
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

export async function browserVideoDecodeCapabilities(): Promise<number> {
  if (
    typeof VideoDecoder === "undefined" ||
    typeof EncodedVideoChunk === "undefined" ||
    typeof VideoDecoder.isConfigSupported !== "function"
  ) {
    return VIDEO_CODEC_CAP_RGBA;
  }
  const bits = await Promise.all(
    decodeSamples.map(async (sample) =>
      (await canDecodeSample(sample)) ? sample.bit : 0,
    ),
  );
  return VIDEO_CODEC_CAP_RGBA | bits.reduce((mask, bit) => mask | bit, 0);
}

/** Decode ACIP Annex B uploads; the shared C host owns composition and rendering. */
export class BrowserVideoDecoder {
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
    private output: (payload: Uint8Array) => void,
    private failure: (error: Error) => void,
  ) {}
  receive(type: number, payload: Uint8Array): void {
    const label = type === PacketType.IMAGE_FRAME_H265 ? "HEVC" : "H.264";
    if (payload.length < 6) throw new Error(`Truncated ${label} frame.`);
    if (typeof VideoDecoder === "undefined") {
      throw new Error(
        `${label} decoding requires WebCodecs on the host browser.`,
      );
    }
    const view = new DataView(
      payload.buffer,
      payload.byteOffset,
      payload.byteLength,
    );
    const width = view.getUint16(1, false),
      height = view.getUint16(3, false);
    if (!width || !height || width * height > 4096 * 2160) {
      throw new Error("Invalid video dimensions.");
    }
    const signature = `${type}:${width}:${height}`;
    if (signature !== this.signature || payload[0]! & 2) {
      this.destroy();
      if (!(payload[0]! & 1)) return;
      this.signature = signature;
      const generation = this.generation;
      this.decoder = new VideoDecoder({
        output: (frame) => {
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
      this.decoder.configure(configuration(label === "HEVC", width, height));
    }
    this.decoder!.decode(
      new EncodedVideoChunk({
        type: payload[0]! & 1 ? "key" : "delta",
        timestamp: this.timestamp++,
        data: payload.slice(5),
      }),
    );
  }
  private copyFrame(frame: VideoFrame, generation: number, label: string) {
    this.copying = true;
    const w = frame.displayWidth,
      h = frame.displayHeight;
    const rgba = new Uint8Array(w * h * 4);
    void frame
      .copyTo(rgba, { format: "RGBA", layout: [{ offset: 0, stride: w * 4 }] })
      .then(() => {
        if (generation === this.generation) {
          this.output(buildImageFramePayload(rgba, w, h));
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
