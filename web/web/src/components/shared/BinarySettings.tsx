import type { AsciiChatSettingsModalFieldsProps, AsciiChatSettingsState } from "ascii-chat/react";
import { AsciiChatSettingsModalFields } from "ascii-chat/react";
import { getOptionHelp } from "../../utils";
import { CaptionSettings, type CaptionSettingsProps } from "../CaptionControls";

export type { AsciiChatSettingsState } from "ascii-chat/react";
export type ColorFilter = AsciiChatSettingsState["colorFilter"];
export type ColorMode = AsciiChatSettingsState["colorMode"];
export type Palette = AsciiChatSettingsState["palette"];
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
