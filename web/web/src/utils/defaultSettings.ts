import { defaultBrowserSettings, optionDefaults } from "ascii-chat/wasm";
import type { AsciiChatSettingsState } from "../components";

export const DEFAULT_PALETTE_CHARS = defaultBrowserSettings.paletteChars;

export const PALETTE_INPUT_DEBOUNCE_MS = 750;

export const DEFAULT_SETTINGS: AsciiChatSettingsState = {
  width: 0,
  height: 0,
  targetFps: 60,
  colorMode: defaultBrowserSettings.colorMode,
  colorFilter: defaultBrowserSettings.colorFilter,
  palette: defaultBrowserSettings.palette,
  renderer: defaultBrowserSettings.renderer,
  stabilize: defaultBrowserSettings.stabilize,
  paletteExplicit: false,
  paletteChars: DEFAULT_PALETTE_CHARS,
  matrixRain: optionDefaults.matrixRain,
  zalgo: 0,
  animationEnabled: false,
  animation: "matrix",
  faceFollow: false,
  faceFollowDebug: false,
  flipX: optionDefaults.flipX,
  flipY: optionDefaults.flipY,
  renderMode: defaultBrowserSettings.renderMode,
};

export function getDefaultSettings(): AsciiChatSettingsState {
  return {
    ...DEFAULT_SETTINGS,
  };
}
