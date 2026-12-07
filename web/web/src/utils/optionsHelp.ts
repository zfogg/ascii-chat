import { AsciiChatMode, binaryOptionMode, optionHelp } from "@ascii-chat/shared/wasm/options";

export { AsciiChatMode };

export function getHelpText(
  mode: AsciiChatMode,
  optionName: string,
): string | null {
  if (mode < AsciiChatMode.SERVER || mode >= AsciiChatMode.INVALID) return null;
  if (!Object.hasOwn(optionHelp, optionName)) return null;
  const option = optionHelp[optionName];
  if (!option) return null;
  const [modes, help] = option;
  return modes & ((1 << mode) | binaryOptionMode) ? help : null;
}

export function getOptionHelp(
  mode: AsciiChatMode,
  optionName: string,
): string | undefined {
  return getHelpText(mode, optionName) ?? undefined;
}
