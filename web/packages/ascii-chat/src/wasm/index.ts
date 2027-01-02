export {
  brailleGlyphPalette,
  colorFilterValues,
  colorModeValues,
  defaultBrowserSettings,
  defaultGlyphPalette,
  defaultPalettes,
  optionDefaults,
  paletteName,
  paletteTypes,
  TextRenderer,
} from "../options.js";
export type { AsciiChatOptions } from "../options.js";
export type { SessionUiEvent } from "../react-renderer/types.js";
export {
  configureWasmSeed,
  createWasmModule,
  getWasmAssetUrl,
  getWasmCapabilities,
  getWasmSeed,
  setWasmSeedPolicy,
  type WasmSeedTarget,
} from "../util/wasm.js";
export type { WasmCapabilityManifest } from "../util/wasm.js";
export type { ClientLikeKind } from "../util/wasm.js";
export type {
  AudioProcessorBinding,
  AudioSessionBinding,
  AVStateBinding,
  BrowserHostBinding,
  BrowserSessionBinding,
  DiscoveryBinding,
  HandoffBinding,
  OpusCodecBinding,
} from "./generated/client-bindings.js";
export type { MainModule as ClientWasmBindings } from "./generated/client-bindings.js";
export {
  adoptMirrorWasmModule,
  cleanupMirrorWasm,
  cleanupRenderSession,
  ColorFilter,
  ColorMode,
  convertFrameToAscii,
  getMirrorModule,
  initMirrorWasm,
  isWasmReady,
  renderAudioVisualization,
  renderAudioVisualizationFrame,
  RenderMode,
  resetAdoptedMirrorWasmModule,
  resetRenderStabilizer,
  submitAudioVisualizationSamples,
  transformCaptureRgba,
} from "./mirror.js";
export type {
  AudioVisualizationFrameOptions,
  AudioVisualizationMode,
  AudioVisualizationSource,
  EmscriptenModuleFactory,
  MirrorModule,
  Palette,
} from "./mirror.js";
export { installPacketTypes, PacketType } from "./protocol.js";
export type { PacketType as PacketTypeValue, PacketTypes } from "./protocol.js";

export { runtimeOptions, RuntimeOptionsStore } from "./common/runtimeOptions.js";
export type { RuntimeOptionsModule, RuntimeSnapshot } from "./common/runtimeOptions.js";
