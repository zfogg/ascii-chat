import { AcipQuicStreamDecoder } from "ascii-chat/network/AcipQuicStreamDecoder";
import { AcipStreamDecoder } from "ascii-chat/network/AcipStreamDecoder";
import { describe, expect, it } from "vite-plus/test";

function packet(type = 4000): Uint8Array {
  const bytes = new Uint8Array(23);
  const header = new DataView(bytes.buffer);
  header.setBigUint64(0, 0xa5c11c4a1n);
  header.setUint16(8, type);
  header.setUint32(10, 1);
  header.setUint32(14, type === 1200 ? 0 : 0xb048173d);
  bytes[22] = 17;
  return bytes;
}

describe("incremental ACIP streams", () => {
  it.each([
    [3001, 2048 * 1080 * 4 + 24],
    [3002, 12 * 1024 * 1024],
    [3003, 16 * 1024 * 1024],
    [1200, 16 * 1024 * 1024 + 1024],
    [4000, 5 * 1024 * 1024],
  ])("enforces the type-specific payload ceiling for packet %s", (type, limit) => {
    const header = packet(type).subarray(0, 22);
    const view = new DataView(header.buffer, header.byteOffset, header.byteLength);
    view.setUint32(10, limit);
    expect(() => new AcipStreamDecoder().feed(header, () => {})).not.toThrow();
    view.setUint32(10, limit + 1);
    expect(() => new AcipStreamDecoder().feed(header, () => {})).toThrow("header");
  });
  it("assembles arbitrary splits and multiple packets", () => {
    const source = packet();
    for (let split = 0; split <= source.length; ++split) {
      const decoder = new AcipStreamDecoder();
      const output: Uint8Array[] = [];
      decoder.feed(source.subarray(0, split), (p) => output.push(p));
      decoder.feed(source.subarray(split), (p) => output.push(p));
      decoder.feed(source, (p) => output.push(p));
      decoder.finish();
      expect(output).toEqual([source, source]);
    }
  });

  it("rejects oversized, malformed, corrupted and truncated packets", () => {
    const invalid = packet();
    new DataView(invalid.buffer).setUint32(10, 0xffffffff);
    const decoder = new AcipStreamDecoder();
    expect(() => decoder.feed(invalid, () => {})).toThrow("header");
    expect(() => decoder.feed(packet(), () => {})).toThrow("closed");
    decoder.reset();
    const corrupted = packet();
    corrupted[22] = 18;
    expect(() => decoder.feed(corrupted, () => {})).toThrow("checksum");
    decoder.reset();
    const badMagic = packet();
    badMagic[0] = 1;
    expect(() => decoder.feed(badMagic, () => {})).toThrow("header");
    decoder.reset();
    decoder.feed(packet().subarray(0, 21), () => {});
    expect(() => decoder.finish()).toThrow("Truncated");
    decoder.reset();
    decoder.feed(packet().subarray(0, 22), () => {});
    expect(() => decoder.finish()).toThrow("Truncated");
  });

  it("accepts authenticated encrypted envelopes and rejects noncanonical headers", () => {
    const decoder = new AcipStreamDecoder();
    const encrypted = packet(1200);
    const output: Uint8Array[] = [];
    decoder.feed(encrypted, (value) => output.push(value));
    expect(output).toEqual([encrypted]);
    const badChecksum = packet(1200);
    new DataView(badChecksum.buffer).setUint32(14, 1);
    expect(() => decoder.feed(badChecksum, () => {})).toThrow("encrypted ACIP packet header");
    decoder.reset();
    const badClient = packet(1200);
    new DataView(badClient.buffer).setUint32(18, 1);
    expect(() => decoder.feed(badClient, () => {})).toThrow("encrypted ACIP packet header");
  });

  it("validates QUIC stream preambles and plaintext traffic classes", () => {
    const input = new Uint8Array([65, 67, 81, 83, 1, 1, 0, 0, ...packet()]);
    const decoder = new AcipQuicStreamDecoder();
    const output: number[] = [];
    for (const byte of input) {
      decoder.feed(new Uint8Array([byte]), (flow) => output.push(flow));
    }
    decoder.finish();
    expect(output).toEqual([1]);
    const wrongFlow = new AcipQuicStreamDecoder();
    expect(() =>
      wrongFlow.feed(
        new Uint8Array([65, 67, 81, 83, 1, 0, 0, 0, ...packet()]),
        () => {},
      )
    ).toThrow("wrong flow");
    const encrypted = new AcipQuicStreamDecoder();
    encrypted.feed(
      new Uint8Array([65, 67, 81, 83, 1, 2, 0, 0, ...packet(1200)]),
      () => {},
    );
    encrypted.finish();
    const invalid = new AcipQuicStreamDecoder();
    expect(() => invalid.feed(new Uint8Array([65, 67, 81, 83, 1, 3, 0, 0]), () => {})).toThrow("preamble");
    const truncated = new AcipQuicStreamDecoder();
    truncated.feed(new Uint8Array([65, 67, 81]), () => {});
    expect(() => truncated.finish()).toThrow("Truncated");
  });
});
