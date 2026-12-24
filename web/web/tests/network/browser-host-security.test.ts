import { BrowserHostSession } from "ascii-chat/network/BrowserHostSession";
import { OUTBOUND_BUDGET } from "ascii-chat/network/OutboundQueue";
import { describe, expect, it, vi } from "vite-plus/test";
import { ConnectionState, PacketType } from "../../src/wasm/client";

const harness = vi.hoisted(() => ({
  state: (_state: number) => {},
  packet: (_packet: { type: number }, _payload: Uint8Array) => {},
  disconnected: vi.fn(),
  module: {
    ClientSessionBinding: { errorAction: () => 1 },
    HandoffBinding: class {
      valid() {
        return true;
      }
      error() {
        return 0;
      }
      close() {}
      delete() {}
      process(event: { type: string }) {
        if (event.type === "sample") {
          return {
            code: 0,
            outputs: [new Uint8Array(64), new Uint8Array(65600)],
          };
        }
        if (event.type === "receive") return { code: 0, handled: true };
        return { code: 0, bytes: new Uint8Array(64) };
      }
    },
    runtimePacketCallback: undefined as
      | undefined
      | ((id: number, bytes: Uint8Array) => void),
  },
}));
vi.mock("ascii-chat/network/ClientConnection", () => ({
  ClientConnection: class {
    onStateChange(callback: typeof harness.state) {
      harness.state = callback;
    }
    onPacketReceived(callback: typeof harness.packet) {
      harness.packet = callback;
    }
    connect() {
      harness.state(3);
      return Promise.resolve();
    }
    sendPacket() {}
    disconnect() {
      harness.disconnected();
    }
  },
}));
vi.mock("ascii-chat/network/DiscoveryProtocol", () => ({
  DiscoveryProtocol: class {
    enter() {}
    close() {}
    receive() {
      return {
        state: 6,
        name: "test-session",
        joined: {
          participantId: new Uint8Array(16),
          hostId: new Uint8Array(16),
        },
      };
    }
  },
}));
vi.mock("ascii-chat/network/client", async (original) => ({
  ...(await original<typeof import("../../src/wasm/client")>()),
  getClientModule: () => harness.module,
}));

vi.mock("ascii-chat/network/BrowserHostRuntime", () => ({
  BrowserHostRuntime: class {
    constructor(callback: (id: number, bytes: Uint8Array) => void) {
      harness.module.runtimePacketCallback = callback;
    }
    async start() {}
    addClient() {
      return 1;
    }
    removeClient() {}
    close() {}
  },
}));

describe("browser host peer isolation", () => {
  it.each([
    "WebRTC channel is not open",
    "WebRTC send buffer is full",
    "Reliable outbound queue is congested",
  ])("keeps other peers and signaling alive: %s", async (message) => {
    harness.disconnected.mockClear();
    const host = new BrowserHostSession({
      signalingUrl: "ws://localhost",
      sessionName: "",
      password: "",
      stunServers: [],
      turnServers: [],
      createSession: true,
    });
    const ready = host.connect();
    harness.packet({ type: 1 }, new Uint8Array());
    await ready;
    const makePeer = (id: number) => ({
      id,
      pc: { close: vi.fn() },
      bridge: { close: vi.fn(), getBufferedAmount: () => 0 },
      crypto: { ready: true, close: vi.fn(), sendPacket: vi.fn() },
    });
    const bad = makePeer(2),
      good = makePeer(3);
    const congested = message === "Reliable outbound queue is congested";
    if (congested) bad.bridge.getBufferedAmount = () => OUTBOUND_BUDGET;
    else {
      bad.crypto.sendPacket.mockImplementation(() => {
        throw new Error(message);
      });
    }
    const peers = Reflect.get(host, "peers") as Map<string, typeof bad>;
    peers.set("bad", bad);
    peers.set("good", good);
    const bytes = new Uint8Array(22);
    new DataView(bytes.buffer).setUint16(8, PacketType.PING, false);
    try {
      if (congested) {
        new DataView(bytes.buffer).setUint16(8, PacketType.IMAGE_FRAME, false);
        harness.module.runtimePacketCallback!(2, bytes);
        await Promise.resolve();
        expect(peers.has("bad")).toBe(true);
        expect(bad.crypto.sendPacket).not.toHaveBeenCalled();
        new DataView(bytes.buffer).setUint16(8, PacketType.PING, false);
      }
      harness.module.runtimePacketCallback!(2, bytes);
      await Promise.resolve();
      harness.module.runtimePacketCallback!(3, bytes);
      await Promise.resolve();
      expect(peers.has("bad")).toBe(false);
      expect(bad.crypto.close).toHaveBeenCalledOnce();
      expect(good.crypto.sendPacket).toHaveBeenCalledWith(bytes);
      expect(host.getState()).toBe(ConnectionState.CONNECTED);
      expect(harness.disconnected).not.toHaveBeenCalled();
    } finally {
      host.disconnect();
    }
  });
});

it("stops an established host when signaling reconnects", async () => {
  const host = new BrowserHostSession({
    signalingUrl: "ws://localhost",
    sessionName: "",
    password: "",
    stunServers: [],
    turnServers: [],
  });
  const ready = host.connect();
  harness.packet({ type: 1 }, new Uint8Array());
  await ready;
  harness.state(ConnectionState.CONNECTING);
  expect(host.getState()).toBe(ConnectionState.ERROR);
});

it("rejects invalid ICE settings before publishing an invitation", async () => {
  const onCreated = vi.fn();
  const host = new BrowserHostSession({
    signalingUrl: "ws://localhost",
    sessionName: "",
    password: "",
    stunServers: [],
    turnServers: [],
    iceTransportPolicy: "relay",
    onCreated,
  });
  const ready = host.connect();
  harness.packet({ type: 1 }, new Uint8Array());
  await expect(ready).rejects.toThrow("Relay only");
  expect(onCreated).not.toHaveBeenCalled();
  expect(host.getState()).toBe(ConnectionState.ERROR);
});

it("stops obsolete hosting when another participant commits", async () => {
  const host = new BrowserHostSession({
    signalingUrl: "ws://localhost",
    sessionName: "",
    password: "",
    stunServers: [],
    turnServers: [],
  });
  const ready = host.connect();
  harness.packet({ type: 1 }, new Uint8Array());
  await ready;
  const handoff = Reflect.get(host, "handoff");
  Reflect.get(handoff, "commit")(new Uint8Array(16).fill(1));
  expect(host.getState()).toBe(ConnectionState.ERROR);
  expect(harness.disconnected).toHaveBeenCalled();
});

it("presents a reporting participant error without retiring the host", async () => {
  const host = new BrowserHostSession({
    signalingUrl: "ws://localhost",
    sessionName: "",
    password: "",
    stunServers: [],
    turnServers: [],
  });
  const reports: Array<{ title: string }> = [];
  const listener = (event: Event) => reports.push((event as CustomEvent).detail);
  window.addEventListener("ascii-chat:error", listener);
  const ready = host.connect();
  harness.packet({ type: 1 }, new Uint8Array());
  await ready;
  harness.disconnected.mockClear();
  const message = new TextEncoder().encode("Participant capture failed");
  const payload = new Uint8Array(8 + message.length);
  new DataView(payload.buffer).setUint32(0, 53);
  new DataView(payload.buffer).setUint32(4, message.length);
  payload.set(message, 8);
  try {
    Reflect.get(host, "receive").call(
      host,
      7,
      PacketType.ERROR_MESSAGE,
      payload,
    );
    expect(reports).toHaveLength(1);
    expect(reports[0]?.title).toBe("Client 7 error 53");
    host.sendPacket(PacketType.ERROR_MESSAGE, payload);
    expect(reports).toHaveLength(1);
    expect(host.getState()).toBe(ConnectionState.CONNECTED);
    expect(harness.disconnected).not.toHaveBeenCalled();
  } finally {
    window.removeEventListener("ascii-chat:error", listener);
    host.disconnect();
  }
});
