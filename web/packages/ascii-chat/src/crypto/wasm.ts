import { getWasmAssetUrl, loadWasmModule, type WasmModuleAssets } from "../util/wasm.js";
import type { ClientWasmBindings } from "../wasm/index.js";

declare const __WASM_ASSET_BASE__: string | undefined;

export type CryptoWasmModule = Pick<ClientWasmBindings, "KeyParserBinding"> & {
  FS: {
    writeFile(path: string, contents: string, options: { mode: number }): void;
    unlink(path: string): void;
  };
};

export function cryptoWasmAssets(): WasmModuleAssets {
  // Maintain compatibility with the site's versioned client WASM deployment.
  if (typeof __WASM_ASSET_BASE__ === "string") {
    return { moduleUrl: getWasmAssetUrl("client.js") };
  }
  const file = "crypto-engine.js";
  return { moduleUrl: new URL(file, import.meta.url).href };
}

export function createCryptoWasmModule(assets = cryptoWasmAssets()): Promise<CryptoWasmModule> {
  return loadWasmModule<CryptoWasmModule>(assets, { pthreadPoolSize: 0 });
}
