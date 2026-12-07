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
  }>,
) => {
  const { id, kind, contents, inspect } = event.data;
  let input: Uint8Array | undefined;
  let path = "";
  let frames: BrowserErrorFrame[] = [];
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
    const result = module.KeyParserBinding.parse(kinds[kind], binary, input);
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
