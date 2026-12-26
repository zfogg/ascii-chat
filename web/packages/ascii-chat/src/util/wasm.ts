declare const __WASM_ASSET_BASE__: string | undefined;

export type ClientLikeKind = "mirror" | "client";

export interface WasmCapabilityManifest {
  module: ClientLikeKind;
  protocolVersion: string;
  codecs: string[];
  transports: string[];
  rendererModes: string[];
  features: Record<string, boolean>;
}

/** Keep a page and its workers on the artifact set selected at build time. */
export function getWasmAssetUrl(file: string): string {
  const base = typeof __WASM_ASSET_BASE__ === "string" ? __WASM_ASSET_BASE__ : "/wasm/";
  return new URL(`${base}${file}`, globalThis.location.origin).href;
}

export interface WasmSeedTarget {
  configureRandomSeed(hasSeed: boolean, seed: string): number;
}

let seedPolicy: {
  read(): string | null;
  initialized(target: WasmSeedTarget, seed: string | null): void;
} | undefined;

export function setWasmSeedPolicy(policy: typeof seedPolicy): void {
  seedPolicy = policy;
}

/** Read the page seed for a worker initialization message. */
export function getWasmSeed(): string | null | undefined {
  return seedPolicy?.read();
}

export function configureWasmSeed(target: WasmSeedTarget, seed: string | null): void {
  const code = target.configureRandomSeed(seed !== null, seed ?? "");
  if (code !== 0) {
    throw new Error(`WASM seed rejected (${code}). Reload the page to change ?seed=.`);
  }
}

/** Load either mode's JavaScript and WASM from the same published artifact set. */
export async function createWasmModule<T>(
  clientLikeKind: ClientLikeKind,
  overrides: Record<string, unknown> = {},
  workerSeed?: string | null,
): Promise<T> {
  const module = await loadWasmModule<T>(
    { moduleUrl: getWasmAssetUrl(`${clientLikeKind}.js`) },
    { ...overrides, locateFile: getWasmAssetUrl },
  );
  const seed = workerSeed === undefined ? getWasmSeed() : workerSeed;
  if (seed !== undefined) {
    const target = module as T & WasmSeedTarget;
    configureWasmSeed(target, seed);
    seedPolicy?.initialized(target, seed);
  }
  return module;
}

export interface WasmModuleAssets {
  moduleUrl: string;
  wasmUrl?: string;
}

/** Load an Emscripten ES module and resolve its WASM and auxiliary assets. */
export async function loadWasmModule<T>(
  { moduleUrl, wasmUrl }: WasmModuleAssets,
  overrides: Record<string, unknown> = {},
): Promise<T> {
  const { default: factory } = (await import(/* @vite-ignore */ moduleUrl)) as {
    default: (options: Record<string, unknown>) => Promise<T>;
  };
  return factory({
    getRandomValue: () => crypto.getRandomValues(new Uint32Array(1))[0],
    locateFile: (file: string) => file.endsWith(".wasm") && wasmUrl ? wasmUrl : new URL(file, moduleUrl).href,
    ...overrides,
  });
}

/** Read the capability declaration produced alongside the verified artifacts. */
export async function getWasmCapabilities(
  kind: ClientLikeKind,
): Promise<WasmCapabilityManifest> {
  const response = await fetch(getWasmAssetUrl("manifest.json"));
  if (!response.ok) throw new Error(`Unable to load ${kind} WASM manifest`);
  const manifest = (await response.json()) as {
    capabilities?: Partial<Record<ClientLikeKind, WasmCapabilityManifest>>;
  };
  const capabilities = manifest.capabilities?.[kind];
  if (!capabilities) {
    throw new Error(`WASM manifest has no ${kind} capabilities`);
  }
  return capabilities;
}
