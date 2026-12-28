import { AcdsType, type JoinedSession, parseSignal, signalPacket } from "./acdsProtocol.js";
import { BrowserHostRuntime } from "./BrowserHostRuntime.js";
import { BrowserSession, ConnectionState, PacketType, type ParsedPacket, processClientEvent } from "./client.js";
import { ClientConnection } from "./ClientConnection.js";
import { DiscoveryProtocol } from "./DiscoveryProtocol.js";
import { presentRemoteError } from "./errorProtocol.js";
import { HandoffProtocol } from "./HandoffProtocol.js";
import { OutboundQueue } from "./OutboundQueue.js";
import type { ClientSession } from "./Transport.js";
import { WebRTCBridge } from "./WebRTCBridge.js";
import { type DiscoveryOptions, discoveryRTCConfiguration } from "./WebRTCSession.js";

const HOST_START_TIMEOUT_MS = 30_000;

type Peer = {
  outbound?: OutboundQueue;
  channel?: RTCDataChannel;
  pc: RTCPeerConnection;
  bridge: WebRTCBridge | null;
  crypto: BrowserSession | null;
  id: number;
  session: JoinedSession;
  ice: RTCIceCandidateInit[];
};

/** Browser scheduling and transport adapter; media hosting stays in session/host.c. */
export class BrowserHostSession implements ClientSession {
  sendVideoFrame(frame: VideoFrame): void {
    if (this.runtime) this.runtime.receiveVideoFrame(this.localId, frame);
    else frame.close();
  }
  readonly transportType = "webrtc" as const;
  private discovery: DiscoveryProtocol | null = null;
  private handoff: HandoffProtocol | null = null;
  private signaling: ClientConnection;
  private runtime: BrowserHostRuntime | null = null;
  private joined: JoinedSession | null = null;
  private peers = new Map<string, Peer>();
  private localId = 0;
  private state = ConnectionState.DISCONNECTED;
  private stateCallback: ((state: ConnectionState) => void) | null = null;
  private packetCallback:
    | ((packet: ParsedPacket, payload: Uint8Array) => void)
    | null = null;
  private closed = false;
  private deadline: ReturnType<typeof setTimeout> | null = null;
  private queue = Promise.resolve();
  private resolve: (() => void) | null = null;
  private reject: ((error: Error) => void) | null = null;
  private name = "";
  constructor(
    private options: DiscoveryOptions,
    width = 80,
    height = 40,
  ) {
    this.signaling = new ClientConnection({
      serverUrl: options.signalingUrl,
      discoveryHandshake: true,
      ...(options.signalingApplicationEncryption === undefined
        ? {}
        : { applicationEncryption: options.signalingApplicationEncryption }),
      ...(options.signalingCryptoOptions
        ? { cryptoOptions: options.signalingCryptoOptions }
        : {}),
      width,
      height,
    });
  }
  async connect(): Promise<void> {
    this.setState(ConnectionState.CONNECTING);
    const ready = new Promise<void>((resolve, reject) => {
      this.resolve = resolve;
      this.reject = reject;
    });
    void ready.catch(() => {});
    this.deadline = setTimeout(
      () => this.fail(new Error("Session creation timed out.")),
      HOST_START_TIMEOUT_MS,
    );
    let requested = false;
    this.signaling.onStateChange((state) => {
      if (this.closed) return;
      if (state === ConnectionState.CONNECTED && !requested) {
        requested = true;
        try {
          this.discovery = new DiscoveryProtocol((type, payload) => this.signaling.sendPacket(type, payload));
          this.discovery.enter(true, "", this.options.password);
        } catch (error) {
          this.fail(error);
        }
      } else if (
        (requested && state === ConnectionState.CONNECTING)
        || state === ConnectionState.ERROR
        || state === ConnectionState.DISCONNECTED
      ) {
        this.fail(new Error("Discovery connection closed."));
      }
    });
    this.signaling.onPacketReceived((packet, payload) => {
      this.queue = this.queue
        .then(() => this.closed ? undefined : this.signal(packet.type, payload))
        .catch((error) => this.fail(error));
    });
    try {
      await this.signaling.connect();
    } catch (error) {
      this.fail(error);
    }
    return ready;
  }
  static adopt(
    options: DiscoveryOptions,
    signaling: ClientConnection,
    joined: JoinedSession,
    handoff?: HandoffProtocol,
  ): BrowserHostSession {
    const host = new BrowserHostSession(options);
    host.signaling = signaling;
    host.joined = joined;
    host.handoff = handoff ?? null;
    host.deadline = setTimeout(
      () => host.fail(new Error("Host initialization timed out.")),
      HOST_START_TIMEOUT_MS,
    );
    handoff?.adopt(
      (type, payload) => signaling.sendPacket(type, payload),
      (id) => host.hostCommitted(id),
      options.onProgress,
    );
    signaling.onStateChange((state) => {
      if (!host.closed && state !== ConnectionState.CONNECTED) {
        host.fail(new Error("Discovery connection closed."));
      }
    });
    signaling.onPacketReceived((packet, payload) => {
      host.queue = host.queue
        .then(() => host.signal(packet.type, payload))
        .catch((error) => host.fail(error));
    });
    host.queue = host.startHosting().catch((error) => host.fail(error));
    return host;
  }
  private async startHosting(): Promise<void> {
    discoveryRTCConfiguration(this.options, this.joined!);
    this.runtime = new BrowserHostRuntime(
      (id, bytes) => {
        // Deliver after C releases its host/client locks.
        queueMicrotask(() => {
          if (this.closed) return;
          if (id === this.localId) {
            const parsed = processClientEvent({
              type: "receive-transport-packet",
              packet: bytes,
            });
            if (parsed.code || !parsed.packet) {
              throw new Error(`Host packet parsing failed (${parsed.code})`);
            }
            const packet = parsed.packet;
            this.packetCallback?.(packet, bytes.slice(22));
          } else {
            for (const [key, peer] of this.peers) {
              if (peer.id !== id || !peer.crypto?.ready) continue;
              try {
                peer.outbound ??= new OutboundQueue(
                  () => peer.bridge?.getBufferedAmount() ?? 0,
                  (packet) => peer.crypto!.sendPacket(packet),
                  () => this.removePeer(key),
                );
                const admission = peer.outbound.submit(bytes);
                if (admission === "congested") {
                  const type = new DataView(
                    bytes.buffer,
                    bytes.byteOffset,
                    bytes.byteLength,
                  ).getUint16(8, false);
                  if (
                    type !== PacketType.IMAGE_FRAME
                    && type !== PacketType.ASCII_FRAME
                    && type !== PacketType.IMAGE_FRAME_H264
                    && type !== PacketType.IMAGE_FRAME_H265
                  ) {
                    throw new Error("Reliable outbound queue is congested");
                  }
                }
              } catch (error) {
                this.removePeer(key);
                this.options.onProgress?.(
                  `Peer disconnected: ${String(error)}`,
                );
              }
            }
          }
        });
      },
      (error) => this.fail(error),
    );
    await this.runtime.start();
    if (this.closed) return;
    this.localId = this.runtime.addClient(true);
    if (!this.localId) throw new Error("Could not add local host participant.");
    if (this.deadline) clearTimeout(this.deadline);
    this.options.onCreated?.(this.name);
    this.setState(ConnectionState.CONNECTED);
    this.options.onProgress?.("Hosting — waiting for a participant");
    this.resolve?.();
    this.resolve = null;
    this.reject = null;
    this.handoff ??= new HandoffProtocol(
      this.joined!,
      (type, payload) => this.signaling.sendPacket(type, payload),
      (id) => this.hostCommitted(id),
      this.options.onProgress,
    );
  }
  private hostCommitted(id: Uint8Array): void {
    if (!id.every((value, i) => value === this.joined!.participantId[i])) {
      this.fail(
        new Error(
          "Another participant has taken over hosting. Rejoin the session.",
        ),
      );
    }
  }
  private async signal(type: number, payload: Uint8Array): Promise<void> {
    if (this.handoff?.receive(type, payload)) return;
    const snapshot = this.discovery?.receive(type, payload);
    if (snapshot?.state === 6 && !this.joined) {
      this.name = snapshot.name;
      this.joined = snapshot.joined;
      if (
        !this.joined.participantId.every((v, i) => v === this.joined!.hostId[i])
      ) {
        throw new Error("Creator was not assigned the host role.");
      }
      await this.startHosting();
    } else if (
      (type === AcdsType.SDP || type === AcdsType.ICE)
      && this.joined
    ) {
      if (
        payload.length < 50
        || !this.joined.sessionId.every((v, i) => payload[i] === v)
      ) {
        return;
      }
      if (
        payload.subarray(32, 48).some(Boolean)
        && !this.joined.participantId.every((v, i) => payload[32 + i] === v)
      ) {
        return;
      }
      const sender = payload.slice(16, 32);
      if (sender.every((v, i) => this.joined!.participantId[i] === v)) return;
      const key = Array.from(sender).join(",");
      let peer = this.peers.get(key);
      if (!peer) {
        const session = { ...this.joined, hostId: sender };
        const pc = new RTCPeerConnection(
          discoveryRTCConfiguration(this.options, this.joined),
        );
        peer = { pc, bridge: null, crypto: null, id: 0, session, ice: [] };
        this.peers.set(key, peer);
        const remote = peer;
        pc.onicecandidate = (event) => {
          if (event.candidate && !this.closed) {
            this.signaling.sendPacket(
              AcdsType.ICE,
              signalPacket(
                session,
                "ice",
                event.candidate.candidate,
                event.candidate.sdpMid || "0",
              ),
            );
          }
        };
        pc.ondatachannel = ({ channel }) => this.attachPeerChannel(key, remote, channel);
        remote.crypto = await BrowserSession.create(
          {
            ...this.options.cryptoOptions,
            password: this.options.cryptoOptions?.password || this.options.password,
          },
          this.options.applicationEncryption,
          true,
          (packet) => {
            if (!remote.bridge) throw new Error("WebRTC bridge is not ready");
            remote.bridge.send(packet);
          },
        );
        if (this.closed) {
          remote.crypto.close();
          return;
        }
      }
      if (type === AcdsType.SDP) {
        const description = parseSignal(
          payload,
          peer.session,
          false,
        ) as RTCSessionDescriptionInit;
        if (description.type !== "offer") {
          throw new Error("Expected a participant offer.");
        }
        if (
          !peer.channel
          && description.sdp?.split(/\r?\n/).includes("a=dcmap:0 label=\"acip\"")
        ) {
          const channel = peer.pc.createDataChannel("acip", {
            negotiated: true,
            id: 0,
            ordered: true,
          });
          this.attachPeerChannel(key, peer, channel);
        }
        await peer.pc.setRemoteDescription(description);
        for (const candidate of peer.ice.splice(0)) {
          await peer.pc.addIceCandidate(candidate);
        }
        const answer = await peer.pc.createAnswer();
        await peer.pc.setLocalDescription(answer);
        if (!this.closed) {
          this.signaling.sendPacket(
            AcdsType.SDP,
            signalPacket(peer.session, "answer", answer.sdp!),
          );
        }
      } else {
        const ice = parseSignal(
          payload,
          peer.session,
          true,
        ) as RTCIceCandidateInit;
        if (peer.pc.remoteDescription) await peer.pc.addIceCandidate(ice);
        else peer.ice.push(ice);
      }
    }
  }
  private attachPeerChannel(key: string, peer: Peer, channel: RTCDataChannel) {
    if (this.closed || peer.channel || channel.label !== "acip") {
      channel.close();
      return;
    }
    peer.channel = channel;
    const open = () => {
      if (this.closed) return;
      peer.bridge = new WebRTCBridge(
        channel,
        (bytes) => {
          try {
            const decoded = peer.crypto!.receive(bytes);
            if (peer.crypto!.ready && !peer.id) {
              peer.id = this.runtime!.addClient();
              if (!peer.id) throw new Error("Cannot admit authenticated peer");
              this.options.onPeerChange?.(true);
              this.options.onProgress?.("Hosting — peer security negotiated");
            }
            if (!decoded) return;
            const parsed = processClientEvent({
              type: "receive-transport-packet",
              packet: decoded,
            });
            if (parsed.code || !parsed.packet) {
              throw new Error(`Peer packet parsing failed (${parsed.code})`);
            }
            this.receive(peer.id, parsed.packet.type, decoded.slice(22));
          } catch (error) {
            this.removePeer(key);
            this.options.onProgress?.(`Peer rejected: ${String(error)}`);
          }
        },
        () => this.removePeer(key),
        peer.pc.sctp?.maxMessageSize,
      );
      peer.crypto!.flush();
    };
    channel.onclose = () => {
      if (!this.closed) this.removePeer(key);
    };
    if (channel.readyState === "open") open();
    else channel.onopen = open;
  }
  private receive(id: number, type: number, payload: Uint8Array) {
    if (type === PacketType.IMAGE_FRAME) {
      if (payload.byteLength < 8) throw new Error("Truncated raw video frame");
      const dimensions = new DataView(payload.buffer, payload.byteOffset, payload.byteLength);
      const width = dimensions.getUint32(0), height = dimensions.getUint32(4);
      if (!width || !height || width > 2048 || height > 1080) {
        throw new Error("Raw video exceeds 2048x1080");
      }
    }
    // A reporting participant does not terminate the host or other participants.
    if (!this.closed && type === PacketType.ERROR_MESSAGE) {
      if (id !== this.localId) {
        presentRemoteError(payload, `Client ${id} error`);
      }
      return;
    }
    if (!this.closed) this.runtime?.receive(id, type, payload);
  }
  private removePeer(key: string) {
    const peer = this.peers.get(key);
    if (!peer) return;
    this.peers.delete(key);
    if (peer.id) {
      this.runtime?.removeClient(peer.id);
      this.options.onPeerChange?.(Array.from(this.peers.values()).some((other) => !!other.id));
    }
    peer.pc.close();
    peer.outbound?.close();
    peer.bridge?.close();
    peer.crypto?.close();
    this.options.onProgress?.(
      this.peers.size
        ? "Hosting — participant connected"
        : "Hosting — waiting for a participant",
    );
  }
  private localKeyframes = new Set<number>();
  needsKeyframe(type: number): boolean {
    return (
      (type === PacketType.IMAGE_FRAME_H264
        || type === PacketType.IMAGE_FRAME_H265)
      && !this.localKeyframes.has(type)
    );
  }
  sendPacket(type: number, payload: Uint8Array) {
    this.receive(this.localId, type, payload);
    if (this.needsKeyframe(type) && payload[0]! & 1) {
      this.localKeyframes.add(type);
    }
  }
  getBufferedAmount() {
    return Math.max(
      0,
      ...Array.from(
        this.peers.values(),
        (peer) =>
          (peer.bridge?.getBufferedAmount() ?? 0)
          + (peer.outbound?.snapshot().applicationBytes ?? 0),
      ),
    );
  }
  getUploadFeedback() {
    const snapshots = Array.from(this.peers.values(), (peer) => peer.outbound?.snapshot());
    return {
      bufferedBytes: this.getBufferedAmount(),
      oldestFrameAgeMs: Math.max(
        0,
        ...snapshots.map((snapshot) => snapshot?.oldestFrameAgeMs ?? 0),
      ),
      droppedFrames: snapshots.reduce(
        (sum, snapshot) => sum + (snapshot?.dropped ?? 0),
        0,
      ),
    };
  }
  onStateChange(callback: (state: ConnectionState) => void) {
    this.stateCallback = callback;
  }
  onPacketReceived(
    callback: (packet: ParsedPacket, payload: Uint8Array) => void,
  ) {
    this.packetCallback = callback;
  }
  getState() {
    return this.state;
  }
  getPublicKey() {
    return null;
  }
  private setState(state: ConnectionState) {
    this.state = state;
    this.stateCallback?.(state);
  }
  private fail(error: unknown) {
    if (this.closed) return;
    console.error("[BrowserHostSession]", error);
    this.reject?.(error instanceof Error ? error : new Error(String(error)));
    this.reject = null;
    this.disconnect();
    this.setState(ConnectionState.ERROR);
    this.options.onProgress?.(
      error instanceof Error ? error.message : String(error),
    );
  }
  disconnect() {
    if (this.closed) return;
    this.closed = true;
    this.handoff?.close();
    if (this.deadline) clearTimeout(this.deadline);
    this.reject?.(new Error("Session creation cancelled."));
    this.reject = null;
    try {
      this.discovery?.close();
    } catch {
      /* Signaling may already be closed. */
    }
    this.discovery = null;
    for (const peer of this.peers.values()) {
      peer.pc.close();
      peer.outbound?.close();
      peer.bridge?.close();
      peer.crypto?.close();
    }
    this.peers.clear();
    this.runtime?.close();
    this.runtime = null;
    this.signaling.disconnect();
    this.setState(ConnectionState.DISCONNECTED);
  }
}
