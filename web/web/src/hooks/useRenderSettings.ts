import type { AsciiChatOptions } from "ascii-chat/options";
import { AsciiChatContext, optionsPatchFromSettings, settingsStateFromOptions } from "ascii-chat/react";
import { type SetStateAction, useCallback, useContext, useLayoutEffect, useMemo, useRef, useState } from "react";
import type { AsciiChatSettingsState } from "../components";
import { DEFAULT_SETTINGS } from "../utils/defaultSettings";
import { useUrlState } from "./useUrlState";

/** Source defaults apply until the user explicitly chooses an orientation. */
export function useRenderSettings() {
  const context = useContext(AsciiChatContext);
  const contextOptions = context?.options;
  const setContextOptions = context?.setOptions;
  const published = useRef<AsciiChatOptions | null>(null);
  const [preference, setPreference] = useUrlState("horizontalFlip", "auto", false, (value) => {
    if (value !== "auto") return value;
    const params = new URLSearchParams(window.location.search);
    const animation = params.get("animation");
    const key = params.get("animationEnabled") === "true"
      ? animation === "waveform"
        ? "waveformFlipX"
        : animation === "fft"
        ? "fftFlipX"
        : "matrixFlipX"
      : "webcamFlipX";
    const legacy = params.get(key) ?? params.get("flipX");
    return legacy === null ? "auto" : legacy === "true" ? "on" : "off";
  });
  // The applied flipX and effective targetFps are derived at runtime (with
  // horizontalFlip and fpsLimit owning URL persistence); do not serialize
  // automatic webcam defaults into the URL query string.
  const [appliedTargetFps, setAppliedTargetFps] = useState(() => {
    const legacy = Number(
      new URLSearchParams(window.location.search).get("targetFps"),
    );
    return Number.isFinite(legacy) && legacy >= 1
      ? legacy
      : DEFAULT_SETTINGS.targetFps;
  });
  const [stored, setStored] = useUrlState("render", DEFAULT_SETTINGS, false, (restored) => ({
    ...restored,
    flipX: DEFAULT_SETTINGS.flipX ?? true,
    targetFps: DEFAULT_SETTINGS.targetFps,
  }));
  const [appliedFlip, setAppliedFlip] = useState(stored.flipX ?? true);
  const settings = useMemo(
    () => ({
      ...stored,
      targetFps: appliedTargetFps,
      flipX: preference === "auto" ? appliedFlip : preference === "on",
      flipXExplicit: preference !== "auto",
    }),
    [stored, appliedTargetFps, preference, appliedFlip],
  );
  const current = useRef({ settings, preference });
  useLayoutEffect(() => {
    current.current = { settings, preference };
  }, [settings, preference]);
  const commitSettings = useCallback(
    (next: AsciiChatSettingsState, selected: string) => {
      const flipX = next.flipX ?? true;
      current.current = {
        settings: { ...next, flipX, flipXExplicit: selected !== "auto" },
        preference: selected,
      };
      setPreference(selected);
      setAppliedFlip(flipX);
      setAppliedTargetFps(next.targetFps);
      const { flipXExplicit: _explicit, ...storedNext } = next;
      setStored({
        ...storedNext,
        flipX: DEFAULT_SETTINGS.flipX ?? true,
        targetFps: DEFAULT_SETTINGS.targetFps,
      });
      setContextOptions?.((previous) => {
        const options = {
          ...previous,
          ...optionsPatchFromSettings({} as AsciiChatSettingsState, next),
        };
        published.current = options;
        return options;
      });
    },
    [setPreference, setStored, setContextOptions],
  );
  useLayoutEffect(() => {
    if (!contextOptions || !setContextOptions || contextOptions === published.current) return;
    if (!Object.keys(contextOptions).length) {
      setContextOptions((previous) => {
        const options = {
          ...previous,
          ...optionsPatchFromSettings({} as AsciiChatSettingsState, current.current.settings),
        };
        published.current = options;
        return options;
      });
      return;
    }
    const previous = current.current.settings;
    const native = {
      ...optionsPatchFromSettings({} as AsciiChatSettingsState, previous),
      ...contextOptions,
    };
    const next = { ...previous, ...settingsStateFromOptions(native, previous) };
    published.current = contextOptions;
    // The client and discovery settings switches edit the shared options directly.
    const explicit = previous.flipXExplicit || next.flipX !== previous.flipX;
    commitSettings(next, explicit ? (next.flipX ? "on" : "off") : "auto");
  }, [contextOptions, setContextOptions, commitSettings]);
  // Only user edits select an orientation. C readbacks use a separate receiver.
  const setSettings = useCallback(
    (action: SetStateAction<AsciiChatSettingsState>) => {
      const { settings, preference } = current.current;
      const next = typeof action === "function" ? action(settings) : action;
      if (next === settings) return;
      const selected = next.flipX !== settings.flipX ? (next.flipX ? "on" : "off") : preference;
      commitSettings(next, selected);
    },
    [commitSettings],
  );
  const receiveSettings = useCallback(
    (next: AsciiChatSettingsState) => {
      commitSettings(next, next.flipXExplicit ? (next.flipX ? "on" : "off") : "auto");
    },
    [commitSettings],
  );
  return [settings, setSettings, receiveSettings] as const;
}
