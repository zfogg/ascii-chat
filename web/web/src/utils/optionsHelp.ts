import { optionHelp } from "@ascii-chat/shared/wasm/options";

export enum AsciiChatMode {
  SERVER = 0,
  CLIENT = 1,
  MIRROR = 2,
  DISCOVERY_SERVICE = 3,
  DISCOVERY = 4,
  MCP_SERVER = 5,
  API_SERVER = 6,
  INVALID = 7,
}

export function getHelpText(
  mode: AsciiChatMode,
  optionName: string,
): string | null {
  if (mode < AsciiChatMode.SERVER || mode >= AsciiChatMode.INVALID) return null;
  if (!Object.hasOwn(optionHelp, optionName)) return null;
  const option = optionHelp[optionName];
  if (!option) return null;
  const [modes, help] = option;
  return modes & ((1 << mode) | 0x100) ? help : null;
}

export function getOptionHelp(
  mode: AsciiChatMode,
  optionName: string,
): string | undefined {
  return getHelpText(mode, optionName) ?? undefined;
}
