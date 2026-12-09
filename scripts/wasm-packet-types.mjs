import { readFileSync } from "node:fs";

const packetHeader = readFileSync(
  new URL("../include/ascii-chat/network/packet/types.h", import.meta.url),
  "utf8",
).replace(/\\\r?\n/g, "");

/** Packet numbers come from the same registry as the native dispatchers. */
export const packetTypes = Object.fromEntries(
  [...packetHeader.matchAll(/\bX\(\s*PACKET_TYPE_([A-Z0-9_]+)\s*,\s*(0[xX][0-9a-fA-F]+|\d+)\s*,/g)].map(
    ([, name, value]) => [name, Number(value)],
  ),
);
