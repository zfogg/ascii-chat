import { type ClientWasmBindings, createWasmModule } from "@ascii-chat/shared/wasm";
import type { BrowserErrorFrame } from "../errors/errorBus";

const MAX_OPENPGP_KEY_FILE_BYTES = 1024 * 1024;
const BINARY_OPENPGP_KEY_PREFIX = "ascii-chat:openpgp-binary-base64:";

type ParserModule = Pick<ClientWasmBindings, "KeyParserBinding"> & {
  FS: {
    writeFile(path: string, contents: string, options: { mode: number }): void;
    unlink(path: string): void;
  };
};

let modulePromise: Promise<ParserModule> | null = null;
const unlockedKeys = new Map<string, Uint8Array>();
const unlockRequests = new Map<string, number>();
const postMessageToWorker = self.postMessage as unknown as (
  message: unknown,
  transfer?: Transferable[],
) => void;

async function getParserModule(): Promise<ParserModule> {
  modulePromise ??= createWasmModule<ParserModule>("client");
  return modulePromise;
}

self.onmessage = async (
  event: MessageEvent<{
    id: number;
    kind: "ssh-private" | "ssh-public" | "gpg-private" | "gpg-public";
    contents: string;
    inspect?: boolean;
    passphrase?: string;
    forget?: boolean;
  }>,
) => {
  const { id, kind, contents, inspect, passphrase, forget } = event.data;
  const cacheKey = contents.trim();
  const cached = unlockedKeys.get(cacheKey);
  if (forget) {
    cached?.fill(0);
    unlockedKeys.delete(cacheKey);
    unlockRequests.delete(cacheKey);
    return;
  }
  if (kind === "gpg-private" && cached && passphrase === undefined) {
    const bytes = cached.slice().buffer;
    postMessageToWorker({ id, bytes }, [bytes]);
    return;
  }
  let input: Uint8Array | undefined;
  let cleartext: Uint8Array | undefined;
  let path = "";
  let frames: BrowserErrorFrame[] = [];
  let unlocked: string | undefined;
  let evicted: string | undefined;
  if (passphrase !== undefined) unlockRequests.set(cacheKey, id);
  try {
    const module = await getParserModule();
    let binary = false;
    if (kind === "ssh-private") {
      path = `/tmp/ascii-chat-key-${crypto.randomUUID()}`;
      module.FS.writeFile(path, contents, { mode: 0o600 });
      input = new TextEncoder().encode(path);
    } else if (
      kind.startsWith("gpg-")
      && contents.startsWith(BINARY_OPENPGP_KEY_PREFIX)
    ) {
      const encoded = atob(contents.slice(BINARY_OPENPGP_KEY_PREFIX.length));
      if (!encoded.length || encoded.length > MAX_OPENPGP_KEY_FILE_BYTES) {
        throw new Error(
          "Binary OpenPGP key file must be between 1 byte and 1 MiB",
        );
      }
      input = Uint8Array.from(encoded, (character) => character.charCodeAt(0));
      binary = true;
    } else {
      input = new TextEncoder().encode(contents);
    }
    const kinds = {
      "ssh-private": 0,
      "ssh-public": 1,
      "gpg-private": 2,
      "gpg-public": 3,
    } as const;
    let result = module.KeyParserBinding.parse(kinds[kind], binary, input);
    if (
      result.code && kind === "gpg-private" && (binary || contents.includes("-----BEGIN PGP PRIVATE KEY BLOCK-----"))
    ) {
      const { readPrivateKeys, decryptKey } = await import("openpgp");
      const keys = binary
        ? await readPrivateKeys({ binaryKeys: input })
        : await readPrivateKeys({ armoredKeys: contents });
      if (keys.length !== 1) throw new Error("Import one OpenPGP private key at a time.");
      const key = keys[0]!;
      if (!key.isDecrypted()) {
        if (passphrase === undefined) {
          postMessageToWorker({ id, locked: true });
          return;
        }
        try {
          const unlocked = await decryptKey({ privateKey: key, passphrase });
          cleartext = unlocked.write();
        } catch {
          throw new Error("Could not unlock this OpenPGP key. Check its passphrase and try again.");
        }
        if (unlockRequests.get(cacheKey) !== id) {
          postMessageToWorker({ id, locked: true });
          return;
        }
        result = module.KeyParserBinding.parse(kinds[kind], true, cleartext);
        if (result.code === 0) {
          if (!cached && unlockedKeys.size >= 32) {
            const first = unlockedKeys.keys().next().value;
            if (first !== undefined) {
              unlockedKeys.get(first)?.fill(0);
              unlockedKeys.delete(first);
              evicted = first;
            }
          }
          cached?.fill(0);
          unlockedKeys.set(cacheKey, result.bytes.slice());
          unlocked = cacheKey;
        }
      }
    }
    frames = result.frames;
    if (result.code !== 0) {
      throw new Error(frames[0]?.message ?? "Cannot parse browser key");
    }
    const bytes = result.bytes;
    const metadata = inspect && kind === "gpg-public"
      ? module.KeyParserBinding.openpgpMetadata?.(binary, input)
      : undefined;
    const comment = kind === "ssh-public"
      ? contents.trim().match(/^ssh-ed25519[ \t]+\S+[ \t]+([^\r\n]*)/)?.[1]
      : metadata?.userId;
    postMessageToWorker({
      id,
      bytes: bytes.buffer,
      comment: inspect ? comment : undefined,
      fingerprint: metadata?.fingerprint,
      unlocked,
      evicted,
    }, [
      bytes.buffer as ArrayBuffer,
    ]);
  } catch (error) {
    postMessageToWorker({
      id,
      error: error instanceof Error ? error.message : String(error),
      frames,
    });
  } finally {
    if (unlockRequests.get(cacheKey) === id) unlockRequests.delete(cacheKey);
    cleartext?.fill(0);
    input?.fill(0);
    const module = modulePromise ? await modulePromise.catch(() => null) : null;
    if (module && path) {
      try {
        module.FS.unlink(path);
      } catch {
        /* The parser can reject before opening the key file. */
      }
    }
  }
};
