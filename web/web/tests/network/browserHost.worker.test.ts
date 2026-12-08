import { afterEach, expect, it, vi } from "vite-plus/test";
type BrowserHostBindingMock = {
  setVideoDecodeCapabilities: ReturnType<typeof vi.fn>;
  valid: ReturnType<typeof vi.fn>;
  addClient: ReturnType<typeof vi.fn>;
  setLocalClient: ReturnType<typeof vi.fn>;
  render: ReturnType<typeof vi.fn>;
  renderAudio: ReturnType<typeof vi.fn>;
  drainPackets: ReturnType<typeof vi.fn>;
  receive: ReturnType<typeof vi.fn>;
};
const wasm = vi.hoisted(() => ({
  BrowserHostBinding: class {
    constructor() {
      wasm.host = this;
    }
    setVideoDecodeCapabilities = vi.fn();
    valid = vi.fn(() => true);
    addClient = vi.fn(() => 1);
    setLocalClient = vi.fn(() => 0);
    render = vi.fn(() => 0);
    renderAudio = vi.fn(() => 0);
    drainPackets = vi.fn(() => [] as { id: number; bytes: Uint8Array }[]);
    receive = vi.fn(() => 0);
  },
  host: undefined as BrowserHostBindingMock | undefined,
}));
vi.mock("ascii-chat/network/client", () => ({
  initClientWasm: async () => {},
  getClientModule: () => wasm,
  PacketType: {},
}));
vi.mock("ascii-chat/network/BrowserVideoDecoder", () => ({
  BrowserVideoDecoder: class {},
  browserVideoDecodeCapabilities: async () => 1,
}));
afterEach(() => {
  vi.useRealTimers();
  vi.unstubAllGlobals();
  vi.resetModules();
});
it("pipelines two batches, bounds backlog, and resumes on acknowledgement without polling", async () => {
  vi.useFakeTimers({
    toFake: [
      "setTimeout",
      "clearTimeout",
      "setInterval",
      "clearInterval",
      "performance",
    ],
  });
  const scope: {
    postMessage: ReturnType<typeof vi.fn>;
    onmessage?: (event: { data: object }) => void;
  } = { postMessage: vi.fn() };
  vi.stubGlobal("self", scope);
  await import("ascii-chat/network/browserHost.worker");
  const send = async (data: object) => {
    scope.onmessage!({ data });
    for (let i = 0; i < 8; i++) await Promise.resolve();
  };
  await send({ kind: "init" });
  const host = wasm.host!;
  host.render.mockImplementation(() => {
    host.drainPackets.mockReturnValue([{ id: 1, bytes: new Uint8Array([1]) }]);
    return 0;
  });
  await send({ kind: "add", id: 1, local: true });
  expect(host.setLocalClient).toHaveBeenCalledWith(1);
  await vi.advanceTimersByTimeAsync(34);
  const batches = () => scope.postMessage.mock.calls.filter(([m]) => m.kind === "packets");
  expect(batches()).toHaveLength(2);
  await vi.advanceTimersByTimeAsync(100);
  expect(batches()).toHaveLength(2);
  expect(vi.getTimerCount()).toBe(1); // Audio continues on its independent clock.
  expect(host.renderAudio).toHaveBeenCalled();
  await send({
    kind: "video",
    id: 1,
    frame: {
      displayWidth: 2,
      displayHeight: 2,
      copyTo: () => new Promise(() => {}),
      close: vi.fn(),
    },
  });
  // Even a stalled GPU readback must not delay the presentation ack.
  await send({ kind: "presented" });
  // A due frame is produced by the ack task itself, without a timer wake-up.
  expect(batches()).toHaveLength(3);
  expect(vi.getTimerCount()).toBe(1);
});

it("delivers synchronous admission readiness to the logical client before C id registration", async () => {
  vi.useFakeTimers();
  const scope: {
    postMessage: ReturnType<typeof vi.fn>;
    onmessage?: (event: { data: object }) => void;
  } = { postMessage: vi.fn() };
  vi.stubGlobal("self", scope);
  await import("ascii-chat/network/browserHost.worker");
  const readiness = new Uint8Array(22);
  const send = async (data: object) => {
    scope.onmessage!({ data });
    for (let i = 0; i < 8; i++) await Promise.resolve();
  };
  await send({ kind: "init" });
  const host = wasm.host!;
  host.addClient.mockImplementation(() => {
    // session_host_set_client_transport sends SERVER_STATE before returning.
    host.drainPackets.mockReturnValueOnce([{ id: 41, bytes: readiness }]);
    return 41;
  });
  await send({ kind: "add", id: 91 });
  await vi.advanceTimersByTimeAsync(20);
  const packets = scope.postMessage.mock.calls
    .filter(([message]) => message.kind === "packets")
    .flatMap(([message]) => message.packets);
  expect(packets).toEqual([{ id: 91, bytes: readiness }]);
  // Outside admission, unregistered C recipients must still be discarded.
  host.drainPackets.mockReturnValue([{ id: 999, bytes: readiness }]);
  await send({ kind: "presented" });
  await vi.advanceTimersByTimeAsync(20);
  expect(
    scope.postMessage.mock.calls
      .filter(([message]) => message.kind === "packets")
      .flatMap(([message]) => message.packets),
  ).toEqual(packets);
});
