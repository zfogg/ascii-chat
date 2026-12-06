import { getMirrorModule } from "@ascii-chat/shared/wasm";
import { optionHelp } from "@ascii-chat/shared/wasm/options";
import { getClientWasmModule } from "../wasm/client";

export enum AsciiChatMode {
  SERVER = 0,
  CLIENT = 1,
  MIRROR = 2,
  DISCOVERY_SERVICE = 3,
  DISCOVERY = 4,
  INVALID = 5,
}

export function getHelpText(
  mode: AsciiChatMode,
  optionName: string,
): string | null {
  if (mode < AsciiChatMode.SERVER || mode >= AsciiChatMode.INVALID) return null;

  try {
    const module = getMirrorModule() ?? getClientWasmModule();
    if (typeof module?.OptionsBinding?.help === "function") {
      return module.OptionsBinding.help(mode, optionName) || null;
    }
  } catch (error) {
    console.error(`Failed to get WASM help for ${optionName}:`, error);
  }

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
