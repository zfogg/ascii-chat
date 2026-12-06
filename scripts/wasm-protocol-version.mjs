import { readFileSync } from "node:fs";
import { resolve } from "node:path";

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

/** Read the ACIP version compiled into a particular WebAssembly build. */
export function readWasmProtocolVersion(artifactDirectory) {
  const header = readFileSync(resolve(artifactDirectory, "generated/ascii-chat/version.h"), "utf8");
  return ["MAJOR", "MINOR", "PATCH"].map((part) => {
    const match = header.match(new RegExp("^#define PROTOCOL_VERSION_" + part + " (\\d+)\\r?$", "m"));
    if (!match) throw new Error("Missing protocol version " + part + " in generated version.h");
    return match[1];
  }).join(".");
}
