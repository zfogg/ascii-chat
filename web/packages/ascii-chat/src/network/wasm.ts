import {
  configureWasmSeed,
  createWasmModule,
  getWasmSeed,
  loadWasmModule,
  type WasmModuleAssets,
} from "../util/wasm.js";
import type { ClientWasmBindings } from "../wasm/index.js";

declare const __WASM_ASSET_BASE__: string | undefined;

let configuredAssets: WasmModuleAssets | undefined;

/** Set the served client WASM assets before opening a client session. */
export function configureNetworkWasm(assets: WasmModuleAssets): void {
  configuredAssets = { ...assets };
}

export async function createNetworkWasmModule(
  assets = configuredAssets,
  overrides: Record<string, unknown> = {},
  seed = getWasmSeed(),
): Promise<ClientWasmBindings> {
  if (!assets && typeof __WASM_ASSET_BASE__ === "string") {
    return createWasmModule<ClientWasmBindings>("client", overrides, seed);
  }
  const file = "client.js";
  const module = await loadWasmModule<ClientWasmBindings>(
    assets ?? { moduleUrl: new URL(file, import.meta.url).href },
    overrides,
  );
  if (seed !== undefined) configureWasmSeed(module, seed);
  return module;
}
