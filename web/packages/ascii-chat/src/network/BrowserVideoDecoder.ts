import { AnnexBVideoDecoder, supportedVideoDecoders } from "../video/index.js";
import { PacketType } from "./client.js";
import {
  buildImageFramePayload,
  VIDEO_CODEC_CAP_H264,
  VIDEO_CODEC_CAP_H265,
  VIDEO_CODEC_CAP_RGBA,
} from "./packetBuilders.js";

export async function browserVideoDecodeCapabilities(): Promise<number> {
  const codecs = await supportedVideoDecoders();
  return VIDEO_CODEC_CAP_RGBA
    | (codecs.includes("h264") ? VIDEO_CODEC_CAP_H264 : 0)
    | (codecs.includes("hevc") ? VIDEO_CODEC_CAP_H265 : 0);
}

export class BrowserVideoDecoder {
  private readonly decoder: AnnexBVideoDecoder;

  constructor(output: (payload: Uint8Array) => void, failure: (error: Error) => void) {
    this.decoder = new AnnexBVideoDecoder(
      ({ pixels, width, height }) => output(buildImageFramePayload(pixels, width, height)),
      failure,
    );
  }

  receive(type: number, payload: Uint8Array): void {
    const codec = type === PacketType.IMAGE_FRAME_H265 ? "hevc" : "h264";
    if (payload.length < 6) throw new Error(`Truncated ${codec === "hevc" ? "HEVC" : "H.264"} frame.`);
    const view = new DataView(payload.buffer, payload.byteOffset, payload.byteLength);
    this.decoder.decode(codec, {
      flags: payload[0]!,
      width: view.getUint16(1, false),
      height: view.getUint16(3, false),
      data: payload.subarray(5),
    });
  }

  destroy(): void {
    this.decoder.destroy();
  }
}
