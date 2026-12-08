/** React renderer surface bundled with the standalone ascii-chat package. */
export { AsciiCanvas, AsciiCanvas as AsciiRenderer } from "./react-renderer/index.js";
export { browserKeyCode } from "./react-renderer/keyboard.js";
export { browserRasterFontSize } from "./react-renderer/rasterConfig.js";
export { RasterWorker } from "./react-renderer/RasterWorker.js";
export type { RasterRequest, RasterResult, RasterWorkerRequest } from "./react-renderer/RasterWorker.js";
export type {
  AsciiRendererHandle,
  AsciiRendererProps,
  SessionReconnectView,
  SessionUiEvent,
} from "./react-renderer/types.js";
export { useAsciiRendererHandle } from "./react-renderer/useAsciiRendererHandle.js";
export { useInitAsciiRenderer } from "./react-renderer/useInitAsciiRenderer.js";
