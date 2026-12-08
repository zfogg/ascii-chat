import { readFileSync } from "node:fs";

const packetHeader = readFileSync(
  new URL("../include/ascii-chat/network/packet/packet.h", import.meta.url),
  "utf8",
);

/** Packet numbers are generated from the native enum. */
export const packetTypes = Object.fromEntries(
  [
    ...packetHeader.matchAll(
      /^\s*PACKET_TYPE_([A-Z0-9_]+)\s*=\s*(\d+)\s*,?\s*$/gm,
    ),
  ].map(([, name, value]) => [name, Number(value)]),
);

export function readWasmProtocolVersion(headerPath) {
  const header = readFileSync(headerPath, "utf8");
  return ["MAJOR", "MINOR", "PATCH"].map((part) => {
    const match = header.match(new RegExp(`^#define PROTOCOL_VERSION_${part} (\\d+)$`, "m"));
    if (!match) throw new Error(`Missing protocol version ${part} in ${headerPath}`);
    return match[1];
  }).join(".");
}
