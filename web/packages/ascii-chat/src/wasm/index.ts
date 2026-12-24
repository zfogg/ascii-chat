export {
  brailleGlyphPalette,
  colorFilterValues,
  colorModeValues,
  defaultBrowserSettings,
  defaultGlyphPalette,
  defaultPalettes,
  paletteName,
  paletteTypes,
  TextRenderer,
} from "@ascii-chat/shared/wasm/options";
export type { SessionUiEvent } from "../components/AsciiRenderer/types";
export {
  configureWasmSeed,
  createWasmModule,
  getWasmAssetUrl,
  getWasmCapabilities,
  getWasmSeed,
  setWasmSeedPolicy,
  type WasmSeedTarget,
} from "./assetUrl";
export type { WasmCapabilityManifest } from "./assetUrl";
export type { ClientLikeKind } from "./assetUrl";
export type {
  AudioProcessorBinding,
  AudioSessionBinding,
  AVStateBinding,
  BrowserHostBinding,
  BrowserSessionBinding,
  DiscoveryBinding,
  HandoffBinding,
  OpusCodecBinding,
} from "./generated/client-bindings";
export type { MainModule as ClientWasmBindings } from "./generated/client-bindings";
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
} from "./mirror";
export type {
  AudioVisualizationFrameOptions,
  AudioVisualizationMode,
  AudioVisualizationSource,
  EmscriptenModuleFactory,
  MirrorModule,
  Palette,
} from "./mirror";
export { installPacketTypes, PacketType } from "./protocol";
export type { PacketType as PacketTypeValue, PacketTypes } from "./protocol";

export { runtimeOptions, RuntimeOptionsStore } from "./common/runtimeOptions";
export type { RuntimeOptionsModule, RuntimeSnapshot, RuntimeValues } from "./common/runtimeOptions";
