// TypeScript wrapper for Client WASM module
// Provides type-safe interface to libasciichat client mode

import type { BrowserSessionBinding, ClientWasmBindings, RuntimeValues } from "@ascii-chat/shared/wasm";
import { createWasmModule } from "@ascii-chat/shared/wasm";
import { installPacketTypes, PacketType } from "@ascii-chat/shared/wasm";
import { type BrowserErrorFrame, publishBrowserError } from "../errors/errorBus";

export const BINARY_OPENPGP_KEY_PREFIX = "ascii-chat:openpgp-binary-base64:";

/** Preserve binary OpenPGP packet files in browser storage without text decoding. */
export async function readCryptoKeyFile(file: File): Promise<string> {
  const bytes = new Uint8Array(await file.arrayBuffer());
  let text: string | undefined;
  try {
    text = new TextDecoder("utf-8", { fatal: true }).decode(bytes);
  } catch {
    // Binary OpenPGP packets are not UTF-8 text.
  }
  if (
    text
    && (text.includes("-----BEGIN PGP ")
      || text.startsWith("ssh-ed25519 ")
      || text.includes("-----BEGIN OPENSSH PRIVATE KEY-----"))
  ) {
    return text;
  }

  let binary = "";
  const chunkSize = 0x8000;
  for (let offset = 0; offset < bytes.length; offset += chunkSize) {
    binary += String.fromCharCode(
      ...bytes.subarray(offset, offset + chunkSize),
    );
  }
  return `${BINARY_OPENPGP_KEY_PREFIX}${btoa(binary)}`;
}

type ClientModule = ClientWasmBindings & {};
/** Publish the complete pending C error stack and throw at the JS boundary. */
export function throwWasmError(result: number, fallback: string): never {
  const module = wasmModule;
  const frames: BrowserErrorFrame[] = [];
  if (module) {
    const total = module.ErrorBinding.snapshot();
    const count = Math.min(total, 64);
    for (let index = 0; index < count; index++) {
      const frame = module.ErrorBinding.frame(index);
      frames.push({ ...frame, message: frame.message || fallback });
    }
  }
  publishBrowserError({
    source: "C/WASM",
    title: `${fallback} (${result})`,
    frames: frames.length ? frames : [{ code: result, message: fallback }],
    dismiss: () => module?.ErrorBinding.dismiss(),
  });
  const error = new Error(`${fallback} (${result})`);
  Object.defineProperty(error, "asciichatWasmReported", { value: true });
  throw error;
}

export function isReportedWasmError(error: unknown): boolean {
  return Boolean(
    error && typeof error === "object" && "asciichatWasmReported" in error,
  );
}

export interface ClientCryptoOptions {
  allowedClientPublicKeyText?: string;
  password?: string;
  identityPrivateKeyText?: string;
  expectedServerPublicKeyText?: string;
}

/** Commit the peer's effective settings in C before notifying browser observers. */
export function acceptRemoteRenderSettings(payload: Uint8Array): RuntimeValues {
  if (!wasmModule || !clientSession) {
    throw new Error("Client engine is unavailable");
  }
  const result = clientSession.process({ type: "settings-receive", payload });
  if (result.code) throwWasmError(result.code, "Invalid remote settings");
  if (!result.json) throw new Error("Cannot read effective remote settings");
  return JSON.parse(result.json) as RuntimeValues;
}

/** Read the effective remote settings owned by the active client session. */
export function currentRemoteRenderSettings(): RuntimeValues {
  if (!clientSession) throw new Error("Client engine is unavailable");
  const json = clientSession.process({ type: "settings-values" }).json;
  if (!json) throw new Error("Cannot read effective remote settings");
  return JSON.parse(json) as RuntimeValues;
}

// Enums matching libasciichat definitions
export enum ConnectionState {
  DISCONNECTED = 0,
  CONNECTING = 1,
  HANDSHAKE = 2,
  CONNECTED = 3,
  ERROR = 4,
}

/* PacketType is generated from the native packet enum and re-exported for legacy callers. */
/* The import remains the single authoritative value; this export preserves the old module path. */
export { PacketType } from "@ascii-chat/shared/wasm";

/**
 * Get human-readable name for a packet type number.
 * Works for both known and unknown packet types.
 */
export function packetTypeName(type: number): string {
  const name = Object.entries(PacketType).find(
    ([, value]) => value === type,
  )?.[0];
  return name ? String(name) : `UNKNOWN(${type})`;
}

/** Read the native packet table from the owned WASM session. */
export function getPacketTypes(): Record<string, number> {
  if (!clientSession) {
    throw new Error("Initialize the WASM client before reading packet types");
  }
  const packetTypes = clientSession.packetTypes();
  if (!packetTypes || typeof packetTypes !== "object") {
    throw new Error("WASM session did not expose packet types");
  }
  return { ...(packetTypes as Record<string, number>) };
}

export function supportsVideoUploadTarget(): boolean {
  return (
    !!clientSession
    && getPacketTypes()["VIDEO_UPLOAD_TARGET"] === PacketType.VIDEO_UPLOAD_TARGET
  );
}

export function supportsOrderedRenderDimensions(): boolean {
  return !!clientSession
    && getPacketTypes()["RENDER_DIMENSIONS"] === PacketType.RENDER_DIMENSIONS;
}

let wasmModule: ClientModule | null = null;
let moduleLoading: Promise<void> | null = null;
let keyParserWorker: Worker | null = null;
let unlockedBrowserKeys: ReadonlySet<string> = new Set();
const keyLockListeners = new Set<() => void>();

export function subscribeBrowserKeyLocks(listener: () => void): () => void {
  keyLockListeners.add(listener);
  return () => keyLockListeners.delete(listener);
}

export function getUnlockedBrowserKeys(): ReadonlySet<string> {
  return unlockedBrowserKeys;
}

function publishBrowserKeyLocks(next: ReadonlySet<string>): void {
  unlockedBrowserKeys = next;
  keyLockListeners.forEach((listener) => listener());
}
let nextKeyParserRequestId = 1;
interface ParsedBrowserKey {
  bytes: Uint8Array;
  comment?: string | undefined;
  fingerprint?: string | undefined;
}
const pendingKeyParserRequests = new Map<
  number,
  { resolve: (result: ParsedBrowserKey) => void; reject: (error: Error) => void; unlockKey?: string | undefined }
>();
let clientInitialized = false;
let clientSession: InstanceType<ClientModule["ClientSessionBinding"]> | null = null;
let clientInitialization: Promise<void> | null = null;

export interface ClientInitOptions {
  width?: number;
  height?: number;
  stunServers?: string[];
  turnServers?: string[];
  turnUsername?: string;
  turnCredential?: string;
}

export interface ParsedPacket {
  type: number;
  length: number;
  client_id: number;
  crc32: number;
}

/**
 * Load the WASM module without client-specific initialization.
 * Called early to make help text available for Settings tooltips.
 * Safe to call multiple times - returns early if already loaded.
 */
export async function ensureWasmModuleLoaded(
  seed?: string | null,
): Promise<void> {
  if (wasmModule) return;
  if (moduleLoading) return moduleLoading;
  moduleLoading = loadWasmModule(seed);
  try {
    await moduleLoading;
  } finally {
    moduleLoading = null;
  }
}

/** Parse credentials in the isolated worker and wipe temporary byte arrays. */
async function withClientCredentials<T>(
  options: ClientCryptoOptions,
  apply: (
    module: ClientModule,
    password: Uint8Array,
    identity: Uint8Array,
    expected: Uint8Array,
  ) => T,
): Promise<T> {
  if (!wasmModule || !clientInitialized) {
    throw new Error("Initialize the WASM client before configuring crypto");
  }
  const module = wasmModule;
  const password = new TextEncoder().encode(options.password ?? "");
  let identity: Uint8Array | undefined;
  let expected: Uint8Array | undefined;
  try {
    identity = options.identityPrivateKeyText
      ? await validateSshPrivateKey(options.identityPrivateKeyText)
      : undefined;
    expected = options.expectedServerPublicKeyText
      ? await validateSshPublicKey(options.expectedServerPublicKeyText)
      : undefined;
    if (wasmModule !== module || !clientInitialized) {
      throw new Error("WASM client was closed while configuring crypto");
    }
    return apply(
      module,
      password,
      identity ?? new Uint8Array(),
      expected ?? new Uint8Array(),
    );
  } finally {
    password.fill(0);
    identity?.fill(0);
    expected?.fill(0);
  }
}

/** Set browser authentication and identity-verification inputs for the next handshake. */
export async function configureClientCrypto(
  options: ClientCryptoOptions,
): Promise<void> {
  await withClientCredentials(
    options,
    (_module, password, identity, expected) => {
      const result = processClientEvent({
        type: "configure-crypto",
        password,
        identity,
        expected,
      });
      if (result.code) {
        throwWasmError(
          result.code,
          "WASM rejected the configured crypto settings",
        );
      }
    },
  );
}
export class BrowserKeyLockedError extends Error {
  constructor() {
    super("This OpenPGP private key is locked. Enter its passphrase in Crypto settings.");
  }
}

export function forgetUnlockedBrowserKey(contents: string): void {
  const key = contents.trim();
  keyParserWorker?.postMessage({ kind: "gpg-private", contents, forget: true });
  for (const [id, request] of pendingKeyParserRequests) {
    if (request.unlockKey === key) {
      pendingKeyParserRequests.delete(id);
      request.reject(new BrowserKeyLockedError());
    }
  }
  const keys = new Set(unlockedBrowserKeys);
  if (keys.delete(key)) publishBrowserKeyLocks(keys);
}

/** Validate an OpenSSH or OpenPGP Ed25519 private key with the shared C parsers. */
export async function validateSshPrivateKey(
  contents: string,
  passphrase?: string,
): Promise<Uint8Array> {
  if (passphrase !== undefined) return parseKeyInWorker("gpg-private", contents, passphrase);
  try {
    return await parseKeyInWorker("ssh-private", contents);
  } catch {
    try {
      return await parseKeyInWorker("gpg-private", contents);
    } catch (error) {
      if (error instanceof BrowserKeyLockedError) throw error;
      throw new Error(
        `Invalid private key; expected an OpenSSH or OpenPGP Ed25519 private key: ${
          error instanceof Error ? error.message : String(error)
        }`,
        { cause: error },
      );
    }
  }
}

/** Validate an SSH or armored OpenPGP Ed25519 public key with the shared C parsers. */
export async function validateSshPublicKey(
  contents: string,
): Promise<Uint8Array> {
  return (await parsePublicKey(contents)).bytes;
}

export function inspectPublicKey(contents: string): Promise<ParsedBrowserKey> {
  return parsePublicKey(contents, true);
}

async function parsePublicKey(contents: string, inspect = false): Promise<ParsedBrowserKey> {
  try {
    return await requestKeyInWorker("ssh-public", contents, inspect);
  } catch {
    try {
      return await requestKeyInWorker("gpg-public", contents, inspect);
    } catch {
      for (const kind of ["ssh-private", "gpg-private"] as const) {
        try {
          const privateKey = await parseKeyInWorker(kind, contents);
          privateKey.fill(0);
          throw new Error(
            "This is a private key. Add it under Private keys; only public keys are accepted here.",
          );
        } catch (error) {
          if (
            error instanceof Error
            && error.message.startsWith("This is a private key.")
          ) {
            throw error;
          }
        }
      }
      throw new Error(
        "Invalid public key; expected an SSH or armored OpenPGP Ed25519 public key.",
      );
    }
  }
}

async function parseKeyInWorker(
  kind: "ssh-private" | "ssh-public" | "gpg-private" | "gpg-public",
  contents: string,
  passphrase?: string,
): Promise<Uint8Array> {
  return (await requestKeyInWorker(kind, contents, false, passphrase)).bytes;
}

function requestKeyInWorker(
  kind: "ssh-private" | "ssh-public" | "gpg-private" | "gpg-public",
  contents: string,
  inspect = false,
  passphrase?: string,
): Promise<ParsedBrowserKey> {
  const worker = keyParserWorker
    ?? new Worker(new URL("./cryptoKeyParser.worker.ts", import.meta.url), {
      type: "module",
    });
  keyParserWorker = worker;
  const id = nextKeyParserRequestId++;
  return new Promise((resolve, reject) => {
    pendingKeyParserRequests.set(id, {
      resolve,
      reject,
      unlockKey: passphrase === undefined ? undefined : contents.trim(),
    });
    worker.onmessage = (
      event: MessageEvent<{
        id: number;
        bytes?: ArrayBuffer;
        error?: string;
        locked?: boolean;
        unlocked?: string;
        evicted?: string;
        frames?: BrowserErrorFrame[];
        comment?: string;
        fingerprint?: string;
      }>,
    ) => {
      const pending = pendingKeyParserRequests.get(event.data.id);
      if (event.data.evicted !== undefined) {
        const keys = new Set(unlockedBrowserKeys);
        if (keys.delete(event.data.evicted)) publishBrowserKeyLocks(keys);
      }
      if (!pending) {
        if (event.data.bytes) new Uint8Array(event.data.bytes).fill(0);
        return;
      }
      pendingKeyParserRequests.delete(event.data.id);
      if (event.data.locked) {
        pending.reject(new BrowserKeyLockedError());
      } else if (event.data.error) {
        // Failed parser attempts are expected while trying multiple key formats.
        pending.reject(new Error(event.data.error));
      } else if (event.data.bytes) {
        if (event.data.unlocked !== undefined) {
          const keys = new Set(unlockedBrowserKeys);
          keys.add(event.data.unlocked);
          publishBrowserKeyLocks(keys);
        }
        pending.resolve({
          bytes: new Uint8Array(event.data.bytes),
          comment: event.data.comment,
          fingerprint: event.data.fingerprint,
        });
      } else pending.reject(new Error("SSH key parser returned no result"));
    };
    worker.onerror = (event) => {
      const error = new Error(event.message || "SSH key parser worker failed");
      for (const request of pendingKeyParserRequests.values()) {
        request.reject(error);
      }
      pendingKeyParserRequests.clear();
      keyParserWorker?.terminate();
      keyParserWorker = null;
      if (unlockedBrowserKeys.size) publishBrowserKeyLocks(new Set());
    };
    worker.postMessage({ id, kind, contents, inspect, passphrase });
  });
}

async function loadWasmModule(seed?: string | null): Promise<void> {
  if (!globalThis.crossOriginIsolated) {
    throw new Error(
      "WASM requires cross-origin isolation. Serve this page with COOP: same-origin and COEP: require-corp.",
    );
  }

  console.log("[WASM] Loading module for help text...");
  wasmModule = await createWasmModule<ClientModule>("client", {}, seed);

  if (!wasmModule) {
    throw new Error("Failed to load WASM module");
  }

  console.log("[WASM] Module loaded and help text available");
}

/** The initialized client module, for discovery's terminal renderer. */
export function getClientWasmModule(): ClientModule | null {
  return wasmModule;
}

/**
 * Initialize the WASM module (call once at app start)
 */
export async function initClientWasm(
  options: ClientInitOptions = {},
  seed?: string | null,
): Promise<void> {
  if (clientInitialized) return;
  if (clientInitialization) return clientInitialization;

  clientInitialization = initializeClientWasm(options, seed);
  try {
    await clientInitialization;
  } finally {
    clientInitialization = null;
  }
}

async function initializeClientWasm(
  options: ClientInitOptions,
  seed?: string | null,
): Promise<void> {
  // Ensure WASM module is loaded first (may already be loaded by ensureWasmModuleLoaded)
  await ensureWasmModuleLoaded(seed);

  if (!wasmModule) {
    throw new Error("WASM module failed to load");
  }

  console.log("[Client WASM] Starting module initialization...");
  // WASM module is already loaded, proceed with client-specific initialization

  if (!wasmModule) {
    throw new Error("Failed to load client WASM module");
  }
  console.log("[Client WASM] Module loaded successfully");

  const initialOptions: Record<string, number | string | boolean> = {};
  if (options.width !== undefined) initialOptions["width"] = options.width;
  if (options.height !== undefined) initialOptions["height"] = options.height;
  if (options.stunServers?.length) {
    initialOptions["stun_servers"] = options.stunServers.join(",");
  }
  if (options.turnServers?.length) {
    initialOptions["turn_servers"] = options.turnServers.join(",");
  }
  if (options.turnUsername) {
    initialOptions["turn_username"] = options.turnUsername;
  }
  if (options.turnCredential) {
    initialOptions["turn_credential"] = options.turnCredential;
  }

  const session = new wasmModule.ClientSessionBinding(initialOptions);
  if (!session.valid()) {
    const result = session.error();
    session.delete();
    throwWasmError(result, "Failed to initialize client WASM module");
  }
  clientSession = session;
  clientInitialized = true;
  // Install the native table once the owned session exists. All runtime packet
  // decisions then use the same values as the C protocol implementation.
  installPacketTypes(session.packetTypes());
  console.log("[Client WASM] Session initialized");
}

/**
 * Cleanup WASM module resources
 */
export function cleanupClientWasm(): void {
  console.log("[cleanupClientWasm] ========== CLEANUP CALLED ==========");
  if (wasmModule) {
    if (clientInitialized) {
      clientSession?.close();
      clientSession?.delete();
      clientSession = null;
      clientInitialized = false;
    }
    // Keep the Emscripten module and its shared memory/pthread pool alive.
    // Recreating it on every WebRTC reconnect leaks worker-backed memories
    // until the browser can no longer allocate another WebAssembly.Memory.

    console.log("[cleanupClientWasm] Client state cleaned up; module retained");
  } else {
    console.log("[cleanupClientWasm] No module to cleanup");
  }
}

/**
 * Generate client keypair for handshake
 */
export async function generateKeypair(): Promise<string> {
  if (!wasmModule) {
    throw new Error(
      "WASM module not initialized. Call initClientWasm() first.",
    );
  }

  console.log("[Client WASM] Generating keypair...");
  const result = checkClientEvent(
    processClientEvent({ type: "generate-keypair" }),
    "Failed to generate keypair",
  );
  const publicKeyHex = result.publicKey;
  if (!publicKeyHex) throw new Error("Failed to retrieve public key");

  console.log(
    `[Client WASM] Keypair generated, pubkey=${publicKeyHex.substring(0, 16)}...`,
  );
  return publicKeyHex;
}

export type ClientEventResult = {
  ok?: boolean;
  code: number;
  state: ConnectionState;
  message?: string;
  retryable?: boolean;
  bytes?: Uint8Array;
  payload?: Uint8Array;
  packet?: ParsedPacket;
  outputs?: {
    /** Native traffic class for ordinary transport output. */
    flow: 0 | 1 | 2;
    /** Native delivery mode: 0 reliable, 1 datagram. */
    delivery?: 0 | 1;
    packet: Uint8Array;
  }[];
  epoch?: number;
  sequence?: bigint;
  publicKey?: string;
  mode?: number;
  capabilities?: {
    datagrams: boolean;
    maxDatagramPayload: number;
  };
  ready?: boolean;
  queuedBytes?: number;
  acceptedPackets?: bigint;
  droppedPackets?: bigint;
  droppedBytes?: bigint;
  writable?: boolean;
  action?: {
    kind: number;
    participant: Uint8Array;
    generation: number;
    sequence: number;
  } | null;
};

/** The single coarse client/session ABI for browser events and native effects. */
export function processClientEvent(
  event: Record<string, unknown>,
): ClientEventResult {
  if (!clientSession || !clientInitialized) {
    throw new Error("WASM client session is not initialized");
  }
  return clientSession.process(event) as ClientEventResult;
}

/** Pass browser-detected facts to the native session policy layer. */
export function configureBrowserCapabilities(capabilities: {
  datagrams: boolean;
  maxDatagramPayload?: number;
}): ClientEventResult {
  return processClientEvent({
    type: "configure-browser-capabilities",
    ...capabilities,
  });
}

/** Process a bounded burst of browser events in one native session call. */
export function processClientEvents(
  events: readonly Record<string, unknown>[],
): ClientEventResult[] {
  if (!clientSession || !clientInitialized) {
    throw new Error("WASM client session is not initialized");
  }
  return clientSession.processBatch(events) as ClientEventResult[];
}

/** Drain pending native transport output through the session event ABI. */
export function drainClientOutputs(): ClientEventResult {
  if (!clientSession || !clientInitialized) {
    throw new Error("WASM client session is not initialized");
  }
  return clientSession.process({ type: "drain-outputs" }) as ClientEventResult;
}

/** Read native session state through the session event ABI. */
export function snapshotClientSession(): ClientEventResult {
  if (!clientSession || !clientInitialized) {
    throw new Error("WASM client session is not initialized");
  }
  return clientSession.process({ type: "snapshot" }) as ClientEventResult;
}

function checkClientEvent(
  result: ClientEventResult,
  fallback: string,
): ClientEventResult {
  if (result.code) throwWasmError(result.code, fallback);
  return result;
}

/**
 * Check if WASM module is ready
 */
export function isWasmReady(): boolean {
  return wasmModule !== null;
}

/**
 * Get the WASM module instance
 */
export function getClientModule(): ClientModule | null {
  return wasmModule;
}

/** Separate ACIP context for one media peer; signaling retains its own context. */
export class BrowserSession {
  private securityTimer: ReturnType<typeof setInterval> | null = null;
  private independentChannels = false;
  private constructor(
    private binding: BrowserSessionBinding | null,
    private send: (packet: Uint8Array) => void,
    private pendingOutputs: Uint8Array[] = [],
  ) {}

  private getBinding(): BrowserSessionBinding {
    if (!this.binding) throw new Error("Browser security session is closed");
    return this.binding;
  }

  /** Submit a bounded burst of transport events through one native call. */
  processBatch(
    events: readonly Record<string, unknown>[],
  ): Record<string, unknown>[] {
    return this.getBinding().processBatch(events) as Record<string, unknown>[];
  }

  static async create(
    options: ClientCryptoOptions,
    encryption: boolean | undefined,
    server: boolean,
    send: (packet: Uint8Array) => void,
  ): Promise<BrowserSession> {
    const credentials = { ...options };
    if (server) {
      delete credentials.expectedServerPublicKeyText;
      if (options.allowedClientPublicKeyText) {
        credentials.expectedServerPublicKeyText = options.allowedClientPublicKeyText;
      }
    }
    return withClientCredentials(
      credentials,
      (module, password, identity, expected) => {
        const binding = new module.BrowserSessionBinding(
          server,
          encryption === undefined ? -1 : encryption ? 1 : 0,
          password,
          identity,
          expected,
        );
        if (!binding.valid()) {
          const message = binding.error();
          binding.delete();
          throwWasmError(-1, message);
        }
        const startedResult = binding.process({ type: "start" }) as {
          code: number;
          outputs?: Uint8Array[];
        };
        const initialOutputs = startedResult.outputs ?? [];
        const started = startedResult.code;
        if (started) {
          const message = binding.error();
          binding.delete();
          throwWasmError(started, message);
        }
        // Keep startup packets inside the session until its owner has wired
        // the browser transport and explicitly flushes it.
        return new BrowserSession(binding, send, initialOutputs);
      },
    );
  }

  beginQuic(): void {
    this.independentChannels = true;
    const result = this.getBinding().process({ type: "quic-begin" })[
      "code"
    ] as number;
    if (result) throwWasmError(result, "Cannot start peer QUIC handshake");
  }

  initQuic(): void {
    const result = this.getBinding().process({
      type: "quic-event",
      operation: "init",
    })["code"] as number;
    if (result) throwWasmError(result, "Peer QUIC initialization failed");
  }

  get quicEpoch() {
    return (
      (this.binding?.process({ type: "quic-event", operation: "state" })[
        "epoch"
      ] as number | undefined) ?? -1
    );
  }

  tickQuic() {
    const binding = this.getBinding();
    const response = binding.process({
      type: "quic-event",
      operation: "tick",
    }) as {
      code: number;
      quicOutputs?: Array<{ flow: number; packet: Uint8Array | null }>;
    };
    const status = response.code;
    if (status) throwWasmError(status, "QUIC rekey failed");
    const packets: { flow: 0 | 1 | 2; packet: Uint8Array }[] = [];
    for (const output of response.quicOutputs ?? []) {
      if (!output.packet) continue;
      if (output.flow < 0 || output.flow > 2) {
        throw new Error("Invalid QUIC rekey flow");
      }
      packets.push({ flow: output.flow as 0 | 1 | 2, packet: output.packet });
    }
    return packets;
  }

  quicPacket(
    operation: "seal" | "open",
    flow: 0 | 1 | 2,
    delivery: 0 | 1,
    packet: Uint8Array,
  ) {
    const result = this.getBinding().process({
      type: "quic-event",
      operation,
      seal: operation === "seal",
      flow,
      delivery,
      packet,
    }) as { code: number; packet: Uint8Array; sequence: bigint };
    if (result.code) {
      if (operation === "open" && delivery === 1) {
        throw new Error(`QUIC packet ${operation} failed (${result.code})`);
      }
      throwWasmError(result.code, `QUIC packet ${operation} failed`);
    }
    return { packet: result.packet, sequence: result.sequence };
  }

  get ready(): boolean {
    return this.binding?.ready() ?? false;
  }

  flush(): void {
    if (this.ready && !this.independentChannels && !this.securityTimer) {
      this.securityTimer = setInterval(() => {
        try {
          this.flush();
        } catch (error) {
          this.close();
          publishBrowserError({
            source: "C/WASM",
            title: "Peer security failed",
            frames: [{ message: String(error) }],
          });
        }
      }, 100);
    }
    if (this.binding) {
      for (const packet of this.pendingOutputs.splice(0)) this.send(packet);
      const result = this.binding.process({ type: "tick" }) as {
        code: number;
        outputs?: Uint8Array[];
      };
      if (result.code) throwWasmError(result.code, "Peer rekey failed");
      for (const packet of result.outputs ?? []) this.send(packet);
    }
  }

  private input(packet: Uint8Array, receive: boolean): Record<string, unknown> {
    const binding = this.getBinding();
    const result = binding.process({
      type: receive ? "receive" : "send",
      packet,
    }) as { code: number; outputs?: Uint8Array[] };
    const code = result["code"] as number;
    if (code !== 0) throwWasmError(code, binding.error());
    for (const output of result.outputs ?? []) this.send(output);
    this.flush();
    return result as Record<string, unknown>;
  }

  receive(packet: Uint8Array): Uint8Array | null {
    return (this.input(packet, true)["received"] as Uint8Array | null) ?? null;
  }

  sendPacket(packet: Uint8Array): void {
    this.input(packet, false);
  }

  close(): void {
    if (this.securityTimer) clearInterval(this.securityTimer);
    this.securityTimer = null;
    this.binding?.close();
    this.binding?.delete();
    this.binding = null;
  }
}

/** Wire decoding stays in the transport adapter; rendered-frame policy lives in C. */
export function validateReceivedFrame(
  bytes: Uint8Array,
  width: number,
  height: number,
  checksum: number,
  flags: number,
  metadata: Uint8Array,
  originalSize: number,
): Uint8Array {
  if (
    !bytes.length
    || bytes.length > 16 * 1024 * 1024
    || !Number.isSafeInteger(originalSize)
    || originalSize <= 0
    || originalSize > 16 * 1024 * 1024
    || metadata.length > 275
  ) {
    throw new Error("Received frame allocation exceeds byte budget");
  }
  const compressed = (flags & 2) !== 0;
  if (!compressed && bytes.length !== originalSize) {
    throw new Error("Uncompressed frame size mismatch");
  }
  if (!wasmModule || !clientSession) {
    throw new Error("Client frame validator is unavailable");
  }
  const result = clientSession.process({
    type: "frame-validate",
    encoded: bytes,
    width,
    height,
    checksum,
    flags,
    contract: metadata,
    originalSize,
  });
  const resultCode = result.code ?? 0;
  if (resultCode !== 0) {
    throwWasmError(
      resultCode,
      result.decodeFailed
        ? "Decompressed ASCII frame size mismatch"
        : "Invalid received rendered frame",
    );
  }
  if (!result.bytes) throw new Error("WASM frame validator returned no bytes");
  return result.bytes;
}
