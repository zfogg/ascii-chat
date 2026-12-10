import type { AsciiChatSettingsModalFieldsProps } from "ascii-chat/react";
import { AsciiChatSettingsModalFields } from "ascii-chat/react";
import { getOptionHelp } from "../../utils";
import { CaptionSettings, type CaptionSettingsProps } from "../CaptionControls";

export type { BinarySettingsConfig, ColorFilter, ColorMode, Palette } from "ascii-chat/react";
export function BinarySettings(
  { captions, ...props }: AsciiChatSettingsModalFieldsProps & { captions?: CaptionSettingsProps },
) {
  return (
    <>
      <AsciiChatSettingsModalFields {...props} getOptionHelp={getOptionHelp} />
      {captions && (
        <div className="settings-grid">
          <CaptionSettings {...captions} />
        </div>
      )}
    </>
  );
}
