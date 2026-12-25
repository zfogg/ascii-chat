import { createNetworkWasmModule, SocketBridge, WebRTCBridge } from "ascii-chat/network";
import moduleUrl from "ascii-chat/network.js?url";
import wasmUrl from "ascii-chat/network.wasm?url";

document.querySelector("#app").innerHTML = `
  <h1>ACIP transport loopback</h1>
  <p>Send a ping packet over a local WebSocket or a pair of browser WebRTC peers.</p>
  <button id="websocket" type="button">Test WebSocket</button>
  <button id="webrtc" type="button">Test WebRTC</button>
  <output aria-label="Loopback result"></output>
`;

const output = document.querySelector("output");
const buttons = document.querySelectorAll("button");
let wasm;

async function createPingPacket() {
  wasm ??= createNetworkWasmModule(
    { moduleUrl: new URL(moduleUrl, location.href).href, wasmUrl: new URL(wasmUrl, location.href).href },
    { pthreadPoolSize: 0 },
  ).catch((error) => {
    wasm = undefined;
    throw error;
  });
  const engine = await wasm;
  const session = new engine.ClientSessionBinding({});
  try {
    if (!session.valid()) throw new Error(`Could not initialize ACIP (${session.error()})`);
    const type = session.packetTypes().PING;
    if (!Number.isInteger(type)) throw new Error("WASM has no ACIP ping packet");
    const packet = Uint8Array.of(0, 0, 0, 0x0a, 0x5c, 0x11, 0xc4, 0xa1, ...new Uint8Array(14));
    new DataView(packet.buffer).setUint16(8, type);
    return packet;
  } finally {
    session.delete();
  }
}

async function echoWebSocket(packet) {
  const socket = new SocketBridge({ url: `ws://${location.host}/acip-loopback` });
  try {
    await socket.connect();
    return await new Promise((resolve, reject) => {
      socket.onPacket(resolve);
      socket.onError(reject);
      socket.send(packet);
    });
  } finally {
    socket.close();
  }
}

function waitForIce(peer) {
  if (peer.iceGatheringState === "complete") return Promise.resolve();
  return new Promise((resolve) => {
    const onState = () => {
      if (peer.iceGatheringState !== "complete") return;
      peer.removeEventListener("icegatheringstatechange", onState);
      resolve();
    };
    peer.addEventListener("icegatheringstatechange", onState);
  });
}

async function echoWebRTC(packet) {
  const sender = new RTCPeerConnection();
  const receiver = new RTCPeerConnection();
  try {
    const channel = sender.createDataChannel("acip");
    const opened = new Promise((resolve) => channel.addEventListener("open", resolve, { once: true }));
    receiver.addEventListener("datachannel", ({ channel }) => {
      const bridge = new WebRTCBridge(channel, (bytes) => bridge.send(bytes), console.error, 8);
    }, { once: true });
    await sender.setLocalDescription(await sender.createOffer());
    await waitForIce(sender);
    await receiver.setRemoteDescription(sender.localDescription);
    await receiver.setLocalDescription(await receiver.createAnswer());
    await waitForIce(receiver);
    await sender.setRemoteDescription(receiver.localDescription);
    await opened;
    return await new Promise((resolve, reject) => {
      const bridge = new WebRTCBridge(channel, resolve, reject, 8);
      bridge.send(packet);
    });
  } finally {
    sender.close();
    receiver.close();
  }
}

function listen(id, label, echo) {
  document.getElementById(id).addEventListener("click", async () => {
    buttons.forEach((button) => button.disabled = true);
    output.textContent = `Sending over ${label}…`;
    try {
      const packet = await createPingPacket();
      const response = await echo(packet);
      if (packet.length !== response.length || !packet.every((byte, index) => byte === response[index])) {
        throw new Error("The returned packet differed from the packet sent");
      }
      output.textContent = `${label} returned all ${response.length} ACIP bytes`;
    } catch (error) {
      output.textContent = error.message;
    } finally {
      buttons.forEach((button) => button.disabled = false);
    }
  });
}

listen("websocket", "WebSocket", echoWebSocket);
listen("webrtc", "WebRTC", echoWebRTC);
