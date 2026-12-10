/** React renderer surface bundled with the standalone ascii-chat package. */
export { AsciiCanvas, AsciiCanvas as AsciiRenderer } from "./react-renderer/index.js";
export { browserKeyCode } from "./react-renderer/keyboard.js";
export { browserRasterFontSize } from "./react-renderer/rasterConfig.js";
export { RasterWorker } from "./react-renderer/RasterWorker.js";
export type {
  RasterRequest,
  RasterResult,
  RasterWorkerRequest,
} from "./react-renderer/RasterWorker.js";
export type {
  AsciiRendererHandle,
  AsciiRendererProps,
  SessionReconnectView,
  SessionUiEvent,
} from "./react-renderer/types.js";
export { useAsciiRendererHandle } from "./react-renderer/useAsciiRendererHandle.js";
export { useInitAsciiRenderer } from "./react-renderer/useInitAsciiRenderer.js";

export { AsciiChatCryptoModal } from "./crypto/AsciiChatCryptoModal.js";
export type { AsciiChatCryptoModalProps } from "./crypto/AsciiChatCryptoModal.js";
export { AsciiChatSettingsModal } from "./settings/AsciiChatSettingsModal.js";
export type { AsciiChatSettingsModalProps } from "./settings/AsciiChatSettingsModal.js";
export { AsciiChatSettingsModalFields } from "./settings/AsciiChatSettingsModalFields.js";
export { AsciiChatSettingsModalOptions } from "./settings/AsciiChatSettingsModalOptions.js";
export type { AsciiChatSettingsModalOptionsProps } from "./settings/AsciiChatSettingsModalOptions.js";
export type {
  AsciiChatSettingsModalFieldsProps,
  AsciiChatSettingsState,
} from "./settings/AsciiChatSettingsModalFields.js";

export type { AsciiChatOptions } from "./options.js";
export {
  AsciiChatContext,
  AsciiChatProvider,
  useAsciiChatContext,
} from "./context/AsciiChatContext.js";
export type {
  AsciiChatContextValue,
  AsciiChatDevicePreferences,
  AsciiChatProviderProps,
} from "./context/AsciiChatContext.js";
export { optionsPatchFromSettings, settingsStateFromOptions } from "./settings/settingsOptions.js";
