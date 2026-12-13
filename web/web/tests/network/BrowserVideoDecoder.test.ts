import { browserVideoDecodeCapabilities, BrowserVideoDecoder } from "ascii-chat/network/BrowserVideoDecoder";
import { VIDEO_CODEC_CAP_H264, VIDEO_CODEC_CAP_RGBA } from "ascii-chat/network/packetBuilders";
import { afterEach, describe, expect, it, vi } from "vite-plus/test";
import { PacketType } from "../../src/wasm/client";

function packet(flags = 1) {
  return new Uint8Array([flags, 0, 2, 0, 2, 0, 0, 0, 1, 5]);
}
afterEach(() => vi.unstubAllGlobals());
describe("browser host video decoding", () => {
  it.each([
    [PacketType.IMAGE_FRAME_H264, "avc1.42E03E"],
    [PacketType.IMAGE_FRAME_H265, "hev1.1.6.L186.B0"],
  ])("accepts 8K codec %s with an appropriate level", (type, codec) => {
    const configure = vi.fn();
    vi.stubGlobal(
      "VideoDecoder",
      class {
        state = "configured";
        configure = configure;
        decode() {}
        close() {}
      },
    );
    vi.stubGlobal("EncodedVideoChunk", class {});
    const bytes = new Uint8Array([1, 0x1e, 0, 0x10, 0xe0, 0, 0, 1]);
    const decoder = new BrowserVideoDecoder(vi.fn(), vi.fn());
    decoder.receive(type as number, bytes);
    expect(configure).toHaveBeenCalledWith(expect.objectContaining({
      codec,
      codedWidth: 7680,
      codedHeight: 4320,
    }));
    bytes[1] = 0x1f;
    expect(() => decoder.receive(type as number, bytes)).toThrow("Invalid video dimensions");
    decoder.destroy();
  });
  it("advertises only codecs that produce a decoded sample", async () => {
    const close = vi.fn();
    vi.stubGlobal(
      "VideoDecoder",
      class {
        static async isConfigSupported() {
          return { supported: true };
        }
        state = "configured";
        private codec = "";
        constructor(private init: VideoDecoderInit) {}
        configure(config: VideoDecoderConfig) {
          this.codec = config.codec;
        }
        decode() {
          if (this.codec.startsWith("hev1")) {
            this.init.error(new DOMException("Codec could not open"));
          } else {
            this.init.output({ close } as unknown as VideoFrame);
          }
        }
        async flush() {}
        close() {
          this.state = "closed";
        }
      },
    );
    vi.stubGlobal("EncodedVideoChunk", class {});
    await expect(browserVideoDecodeCapabilities()).resolves.toBe(
      VIDEO_CODEC_CAP_H264 | VIDEO_CODEC_CAP_RGBA,
    );
    expect(close).toHaveBeenCalledOnce();
  });
  it("bounds pixel copies and replaces stale decoded frames", async () => {
    let output!: (frame: VideoFrame) => void;
    vi.stubGlobal(
      "VideoDecoder",
      class {
        state = "configured";
        constructor(init: VideoDecoderInit) {
          output = init.output;
        }
        configure() {}
        decode() {}
        close() {
          this.state = "closed";
        }
      },
    );
    vi.stubGlobal("EncodedVideoChunk", class {});
    let complete!: () => void;
    const copy = new Promise<void>((resolve) => {
      complete = resolve;
    });
    const makeFrame = (pending = false) => ({
      displayWidth: 2,
      displayHeight: 2,
      copyTo: vi.fn(() => (pending ? copy : Promise.resolve())),
      close: vi.fn(),
    });
    const first = makeFrame(true),
      stale = makeFrame(),
      latest = makeFrame();
    const pixels = vi.fn();
    const decoder = new BrowserVideoDecoder(pixels, vi.fn());
    decoder.receive(PacketType.IMAGE_FRAME_H264, packet());
    output(first as unknown as VideoFrame);
    output(stale as unknown as VideoFrame);
    output(latest as unknown as VideoFrame);
    expect(stale.close).toHaveBeenCalledOnce();
    expect(stale.copyTo).not.toHaveBeenCalled();
    expect(latest.copyTo).not.toHaveBeenCalled();
    complete();
    await vi.waitFor(() => expect(pixels).toHaveBeenCalledTimes(2));
    expect(first.close).toHaveBeenCalledOnce();
    expect(latest.close).toHaveBeenCalledOnce();
    decoder.destroy();
  });
  it("rejects decoded pictures that exceed the image bounds before allocating pixels", () => {
    let output!: (frame: VideoFrame) => void;
    vi.stubGlobal(
      "VideoDecoder",
      class {
        state = "configured";
        constructor(init: VideoDecoderInit) {
          output = init.output;
        }
        configure() {}
        decode() {}
        close() {}
      },
    );
    vi.stubGlobal("EncodedVideoChunk", class {});
    const failure = vi.fn();
    const close = vi.fn();
    const copyTo = vi.fn();
    const decoder = new BrowserVideoDecoder(vi.fn(), failure);
    decoder.receive(PacketType.IMAGE_FRAME_H264, packet());
    output({ displayWidth: 7681, displayHeight: 4320, close, copyTo } as unknown as VideoFrame);
    expect(close).toHaveBeenCalledOnce();
    expect(copyTo).not.toHaveBeenCalled();
    expect(failure).toHaveBeenCalledOnce();
    decoder.destroy();
  });
  it.each([
    [PacketType.IMAGE_FRAME_H264, "avc1.42E01F"],
    [PacketType.IMAGE_FRAME_H265, "hev1.1.6.L120.B0"],
  ])("decodes codec %s and supplies pixels to C host", async (type, codec) => {
    const configured = vi.fn();
    const decoded = vi.fn();
    let output!: (frame: VideoFrame) => void;
    vi.stubGlobal(
      "VideoDecoder",
      class {
        state = "configured";
        constructor(init: VideoDecoderInit) {
          output = init.output;
        }
        configure = configured;
        decode = decoded;
        close() {
          this.state = "closed";
        }
      },
    );
    vi.stubGlobal(
      "EncodedVideoChunk",
      class {
        constructor(public init: EncodedVideoChunkInit) {}
      },
    );
    const pixels = vi.fn();
    const failure = vi.fn();
    const decoder = new BrowserVideoDecoder(pixels, failure);
    decoder.receive(type as number, packet());
    expect(configured).toHaveBeenCalledWith(
      expect.objectContaining({ codec, codedWidth: 2, codedHeight: 2 }),
    );
    expect(decoded).toHaveBeenCalledWith(
      expect.objectContaining({
        init: expect.objectContaining({ type: "key", data: packet().slice(5) }),
      }),
    );
    const close = vi.fn();
    output({
      displayWidth: 2,
      displayHeight: 2,
      copyTo: async (target: Uint8Array) => {
        target.fill(127);
      },
      close,
    } as unknown as VideoFrame);
    await vi.waitFor(() => expect(pixels).toHaveBeenCalledOnce());
    expect(pixels.mock.calls[0]![0].slice(24)).toEqual(
      new Uint8Array(12).fill(127),
    );
    expect(failure).not.toHaveBeenCalled();
    decoder.destroy();
  });
  it("rejects truncated uploads and unavailable WebCodecs", () => {
    const decoder = new BrowserVideoDecoder(vi.fn(), vi.fn());
    expect(() => decoder.receive(PacketType.IMAGE_FRAME_H264, new Uint8Array(3))).toThrow("Truncated");
    vi.stubGlobal("VideoDecoder", undefined);
    expect(() => decoder.receive(PacketType.IMAGE_FRAME_H265, packet())).toThrow("requires WebCodecs");
  });
});
