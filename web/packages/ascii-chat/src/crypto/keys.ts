import type { BrowserErrorFrame } from "../util/errorBus.js";
import type { WasmModuleAssets } from "../util/wasm.js";
import { WorkerRequests } from "../util/worker.js";
import { cryptoWasmAssets } from "./wasm.js";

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
let assets: WasmModuleAssets | undefined;
export interface ParsedBrowserKey {
  bytes: Uint8Array;
  comment?: string | undefined;
  fingerprint?: string | undefined;
}
const pendingKeyParserRequests = new WorkerRequests<ParsedBrowserKey, string | undefined>();

/** Set the served crypto assets before the first request. */
export function configureCryptoWasm(next: WasmModuleAssets): void {
  if (keyParserWorker && (assets?.moduleUrl !== next.moduleUrl || assets?.wasmUrl !== next.wasmUrl)) {
    throw new Error("Configure the crypto WASM assets before using the key parser");
  }
  assets = next;
}

export class BrowserKeyLockedError extends Error {
  constructor() {
    super("This OpenPGP private key is locked. Enter its passphrase in Crypto settings.");
  }
}

export function forgetUnlockedBrowserKey(contents: string): void {
  const key = contents.trim();
  keyParserWorker?.postMessage({ kind: "gpg-private", contents, forget: true });
  pendingKeyParserRequests.reject(new BrowserKeyLockedError(), (unlockKey) => unlockKey === key);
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
    const pending = pendingKeyParserRequests.take(event.data.id);
    if (event.data.evicted !== undefined) {
      const keys = new Set(unlockedBrowserKeys);
      if (keys.delete(event.data.evicted)) publishBrowserKeyLocks(keys);
    }
    if (!pending) {
      if (event.data.bytes) new Uint8Array(event.data.bytes).fill(0);
      return;
    }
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
    pendingKeyParserRequests.reject(error);
    keyParserWorker?.terminate();
    keyParserWorker = null;
    if (unlockedBrowserKeys.size) publishBrowserKeyLocks(new Set());
  };
  return pendingKeyParserRequests.request(
    (id) => worker.postMessage({ id, kind, contents, inspect, passphrase, assets: assets ?? cryptoWasmAssets() }),
    passphrase === undefined ? undefined : contents.trim(),
  );
}
