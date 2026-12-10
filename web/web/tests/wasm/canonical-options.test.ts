import { cleanupClientWasm, initClientWasm } from "ascii-chat/network/client";
import { type AsciiChatOptions, ColorMode } from "ascii-chat/options";
import { cleanupMirrorWasm, initMirrorWasm } from "ascii-chat/wasm";
import { afterEach, describe, expect, it, vi } from "vite-plus/test";

const mocks = vi.hoisted(() => ({ clientInputs: [] as Record<string, unknown>[] }));
vi.mock("../../../packages/ascii-chat/src/network/wasm", () => ({
  createNetworkWasmModule: async () => ({
    ClientSessionBinding: class {
      constructor(options: Record<string, unknown>) {
        mocks.clientInputs.push(options);
      }
      valid() {
        return true;
      }
      packetTypes() {
        return {};
      }
      close() {}
      delete() {}
    },
  }),
}));

afterEach(() => {
  cleanupClientWasm();
  cleanupMirrorWasm();
  vi.unstubAllGlobals();
});

describe("canonical WASM options", () => {
  it("passes native options to client and mirror session bindings", async () => {
    vi.stubGlobal("crossOriginIsolated", true);
    const options: AsciiChatOptions = { width: 80, fps: 30, color_mode: ColorMode.Truecolor };
    const mirrorInputs: unknown[] = [];
    await initMirrorWasm(
      async () =>
        ({
          MirrorSessionBinding: class {
            constructor(input: unknown) {
              mirrorInputs.push(input);
            }
            valid() {
              return true;
            }
            close() {}
            delete() {}
          },
        }) as never,
      { initialOptions: options },
    );
    await initClientWasm({ initialOptions: options, width: 100 });
    expect(mirrorInputs).toEqual([options]);
    expect(mocks.clientInputs.at(-1)).toEqual({ ...options, width: 100 });
    expect(options.width).toBe(80);
  });

  it("lets explicit empty ICE settings override inherited options", async () => {
    vi.stubGlobal("crossOriginIsolated", true);
    await initClientWasm({
      initialOptions: {
        stun_servers: "stun:old",
        turn_servers: "turn:old",
        turn_username: "old",
        turn_credential: "old",
      },
      stunServers: [],
      turnServers: [],
      turnUsername: "",
      turnCredential: "",
    });
    expect(mocks.clientInputs.at(-1)).toMatchObject({
      stun_servers: "",
      turn_servers: "",
      turn_username: "",
      turn_credential: "",
    });
  });
});
