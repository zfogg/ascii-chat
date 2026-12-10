import { type ReactNode, useState } from "react";
import type { AsciiChatOptions } from "../options.js";
import {
  type Animation,
  AsciiChatSettingsModalFields,
  type AsciiChatSettingsModalFieldsProps,
} from "./AsciiChatSettingsModalFields.js";
import { optionsPatchFromSettings, settingsStateFromOptions } from "./settingsOptions.js";

export type AsciiChatSettingsModalOptionsProps =
  & Omit<
    AsciiChatSettingsModalFieldsProps,
    "config" | "onChange"
  >
  & {
    config: AsciiChatOptions;
    onChange: (config: AsciiChatOptions, patch: AsciiChatOptions) => void;
    wrap?: (fields: ReactNode) => ReactNode;
  };

export function AsciiChatSettingsModalOptions({
  config,
  onChange,
  wrap,
  ...props
}: AsciiChatSettingsModalOptionsProps) {
  const [selection, setSelection] = useState<{ config: AsciiChatOptions; animation: Animation }>(
    () => ({
      config,
      animation: settingsStateFromOptions(config).animation ?? "matrix",
    }),
  );
  const animation = config.waveform
    ? "waveform"
    : config.fft
    ? "fft"
    : config.matrix_rain
    ? "matrix"
    : selection.animation;
  if (selection.config !== config) setSelection({ config, animation });
  const state = settingsStateFromOptions(config, { animation });
  const fields = (
    <AsciiChatSettingsModalFields
      {...props}
      config={state}
      onChange={(next) => {
        const patch = optionsPatchFromSettings(state, next);
        setSelection({ config, animation: next.animation ?? "matrix" });
        onChange({ ...config, ...patch }, patch);
      }}
    />
  );
  return wrap ? wrap(fields) : fields;
}
