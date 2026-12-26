import { type Dispatch, type SetStateAction, useEffect } from "react";
import type { AsciiChatSettingsState } from "../components";

/** Start each page load with automatic sizing; preserve overrides on resize. */
export function useAutoGridSize(
  setSettings: Dispatch<SetStateAction<AsciiChatSettingsState>>,
) {
  useEffect(() => {
    setSettings((settings) =>
      settings.width === 0 && settings.height === 0
        ? settings
        : { ...settings, width: 0, height: 0 }
    );
  }, [setSettings]);
}
