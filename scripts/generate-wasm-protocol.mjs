import { mkdirSync, writeFileSync } from "node:fs";

const args = process.argv.slice(2);
if (args.length > 0) {
  const help = args.length === 1 && ["-h", "--help"].includes(args[0]);
  const usage =
    "Usage: node scripts/generate-wasm-protocol.mjs\n\nGenerate the browser packet table from the native packet enum.";
  (help ? console.log : console.error)(usage);
  process.exit(help ? 0 : 2);
}

const { packetTypes } = await import("./wasm-packet-types.mjs");

const packetTypeLines = Object.entries(packetTypes)
  .map(([name, value]) => `  ${/^\d/.test(name) ? JSON.stringify(name) : name}: ${value},`)
  .join("\n");

const output = `/** Generated from include/ascii-chat/network/packet/types.h. Do not edit. */
const packetTypeDefaults = {
${packetTypeLines}
} as const;
export const PacketType: { [K in keyof typeof packetTypeDefaults]: number } = {
  ...packetTypeDefaults,
};
export type PacketTypes = typeof PacketType;
export type PacketType = PacketTypes[keyof PacketTypes];

/** Replace generated defaults with the authoritative native WASM table. */
export function installPacketTypes(
  packetTypes: Readonly<Record<string, number>>,
): void {
  Object.assign(PacketType, packetTypes);
}
`;

mkdirSync(new URL("../web/packages/ascii-chat/src/wasm/", import.meta.url), {
  recursive: true,
});
writeFileSync(
  new URL("../web/packages/ascii-chat/src/wasm/protocol.ts", import.meta.url),
  output,
);
