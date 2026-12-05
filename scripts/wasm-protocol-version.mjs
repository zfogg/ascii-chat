import { readFileSync } from "node:fs";

// Read the same CMake values that populate the generated C version header.
const versionConfig = readFileSync(
  new URL("../cmake/install/Version.cmake", import.meta.url),
  "utf8",
);
export const protocolVersion = ["MAJOR", "MINOR", "PATCH"]
  .map((part) => {
    const match = versionConfig.match(
      new RegExp(`^set\\(ASCIICHAT_PROTOCOL_VERSION_${part} (\\d+)\\)$`, "m"),
    );
    if (!match)
      throw new Error(
        `Missing protocol version ${part} in Version.cmake`,
      );
    return match[1];
  })
  .join(".");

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
