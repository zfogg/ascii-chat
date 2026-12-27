import type { AsciiChatSettingsModalFieldsProps, AsciiChatSettingsState } from "ascii-chat/react";
import { AsciiChatContext, AsciiChatSettingsModalFields, AsciiChatSettingsModalOptions } from "ascii-chat/react";
import { useContext } from "react";
import { getOptionHelp } from "../../utils";
import { CaptionSettings, type CaptionSettingsProps } from "../CaptionControls";

export type { AsciiChatSettingsState } from "ascii-chat/react";
export type ColorFilter = AsciiChatSettingsState["colorFilter"];
export type ColorMode = AsciiChatSettingsState["colorMode"];
export type Palette = AsciiChatSettingsState["palette"];
export function BinarySettings({
  captions,
  config,
  onChange,
  ...props
}: Omit<AsciiChatSettingsModalFieldsProps, "config" | "onChange"> & {
  config?: AsciiChatSettingsState;
  onChange?: AsciiChatSettingsModalFieldsProps["onChange"];
  captions?: CaptionSettingsProps;
}) {
  const context = useContext(AsciiChatContext);
  if ((!config || !onChange) && !context) {
    throw new Error("BinarySettings requires options or AsciiChatProvider");
  }
  return (
    <>
      {config && onChange
        ? (
          <AsciiChatSettingsModalFields
            {...props}
            config={config}
            onChange={onChange}
            getOptionHelp={getOptionHelp}
          />
        )
        : (
          context && (
            <AsciiChatSettingsModalOptions
              {...props}
              config={context.options}
              onChange={(next) => context.setOptions(next)}
              getOptionHelp={getOptionHelp}
            />
          )
        )}
      {captions && (
        <div className="settings-grid">
          <CaptionSettings {...captions} />
        </div>
      )}
    </>
  );
}
