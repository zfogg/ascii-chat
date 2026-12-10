import type { AsciiChatSettingsModalFieldsProps } from "ascii-chat/react";
import { AsciiChatSettingsModalFields } from "ascii-chat/react";
import { getOptionHelp } from "../../utils";

export type { BinarySettingsConfig, ColorFilter, ColorMode, Palette } from "ascii-chat/react";
export function BinarySettings(props: AsciiChatSettingsModalFieldsProps) {
  return <AsciiChatSettingsModalFields {...props} getOptionHelp={getOptionHelp} />;
}
