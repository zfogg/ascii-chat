import {
  buildCapabilitiesPacket,
  buildImageFramePayload,
  VIDEO_CODEC_CAP_H264,
  VIDEO_CODEC_CAP_H265,
  VIDEO_CODEC_CAP_RGBA,
} from "ascii-chat/network/packetBuilders";
import { describe, expect, it } from "vite-plus/test";

describe("buildImageFramePayload", () => {
  it("writes the native 24-byte RGB24 image header before pixel data", () => {
    const rgba = new Uint8Array([10, 20, 30, 255, 40, 50, 60, 255]);

    const payload = buildImageFramePayload(rgba, 2, 1);
    const view = new DataView(
      payload.buffer,
      payload.byteOffset,
      payload.byteLength,
    );

    expect(payload.byteLength).toBe(24 + 2 * 3);
    expect(view.getUint32(0, false)).toBe(2);
    expect(view.getUint32(4, false)).toBe(1);
    expect(view.getUint32(8, false)).toBe(1); // RGB24
    expect(view.getUint32(12, false)).toBe(0); // uncompressed
    expect(view.getUint32(16, false)).toBe(0); // checksum
    expect(view.getUint32(20, false)).toBe(0); // timestamp
    expect(Array.from(payload.subarray(24))).toEqual([10, 20, 30, 40, 50, 60]);
  });
});

describe("buildCapabilitiesPacket", () => {
  it("preserves the native capabilities packet bytes and codec bit assignments", () => {
    const expected = new Uint8Array(168);
    expected.set([0, 0, 0, 15, 0, 0, 0, 3, 1, 0, 0, 0], 0);
    expected.set([0, 80, 0, 24], 16);
    expected.set(new TextEncoder().encode("xterm-256color"), 20);
    expected.set(new TextEncoder().encode("truecolor"), 52);
    expected[84] = 1;
    expected[88] = 1;
    expected[92] = 1; // Standard palette
    expected.set([60, 0, 1, 0, 0, 0, 1, 0, 0, 1, 3], 157);

    expect(buildCapabilitiesPacket(80, 24)).toEqual(expected);

    expected[163] = 0x0b;
    const negotiated = buildCapabilitiesPacket(
      80,
      24,
      60,
      "truecolor",
      "none",
      "standard",
      undefined,
      false,
      VIDEO_CODEC_CAP_RGBA | VIDEO_CODEC_CAP_H265 | VIDEO_CODEC_CAP_H264,
    );
    expect(negotiated).toEqual(expected);
  });

  it("advertises browser truecolor by default", () => {
    const packet = buildCapabilitiesPacket(80, 24);
    const view = new DataView(
      packet.buffer,
      packet.byteOffset,
      packet.byteLength,
    );

    expect(view.getUint32(4, false)).toBe(3);
    expect(view.getUint32(8, false)).toBe(16_777_216);
  });

  it("preserves an explicit color-mode choice", () => {
    const packet = buildCapabilitiesPacket(80, 24, 60, "256");
    const view = new DataView(
      packet.buffer,
      packet.byteOffset,
      packet.byteLength,
    );

    expect(view.getUint32(4, false)).toBe(2);
    expect(view.getUint32(8, false)).toBe(256);
  });

  it("serializes live palette and filter settings for the server", () => {
    const packet = buildCapabilitiesPacket(
      80,
      24,
      45,
      "truecolor",
      "rainbow",
      "custom",
      " .#",
    );
    const view = new DataView(
      packet.buffer,
      packet.byteOffset,
      packet.byteLength,
    );

    expect(view.getUint32(89, false)).toBe(6); // PALETTE_CUSTOM
    expect(new TextDecoder().decode(packet.subarray(93, 96))).toBe(" .#");
    expect(packet[157]).toBe(45);
    expect(packet[158]).toBe(12); // COLOR_FILTER_RAINBOW
  });

  it("advertises Matrix Rain as a terminal capability", () => {
    const packet = buildCapabilitiesPacket(
      80,
      24,
      60,
      "truecolor",
      "none",
      "standard",
      undefined,
      true,
    );
    const view = new DataView(
      packet.buffer,
      packet.byteOffset,
      packet.byteLength,
    );

    expect(view.getUint32(0, false)).toBe(0x2f);
  });
});

it.each([0, 1, 2])("sends render mode %i in network byte order", (mode) => {
  const packet = buildCapabilitiesPacket(
    80,
    24,
    60,
    "truecolor",
    "none",
    "standard",
    undefined,
    false,
    undefined,
    mode,
  );
  expect(new DataView(packet.buffer).getUint32(12, false)).toBe(mode);
});
