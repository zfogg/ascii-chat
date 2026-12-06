import type { ConnectionState, ParsedPacket } from "../wasm/client";
import type { VideoUploadTarget } from "./VideoUploadTarget";

export interface PacketTransport {
  getBufferedAmount?(): number;
  send(packet: Uint8Array): void;
  close(): void;
  isConnected(): boolean;
}

export interface ClientSession {
  getUploadFeedback?(): import("./UploadQuality").UploadFeedback;
  needsKeyframe?(type: number): boolean;
  readonly canReconnect?: boolean;
  /** Local host input does not cross a network and needs no codec round trip. */
  sendVideoFrame?: ((frame: VideoFrame) => void) | undefined;
  videoCodecCapabilities?: number;
  /** Discovery host receive capabilities, when advertised by SERVER_STATE. */
  hostVideoCodecCapabilities?: number;
  /** Changes when discovery replaces the host and starts a new upload stream. */
  readonly videoUploadEpoch?: number;
  /** Whether this direct server connection advertises server-directed uploads. */
  requiresVideoUploadTarget?: boolean;
  videoUploadTarget?: { target: VideoUploadTarget; epoch: number | undefined };
  getBufferedAmount?(): number;
  readonly transportType?: "websocket" | "webrtc" | "webtransport";
  connect(): Promise<void>;
  disconnect(): void;
  getPublicKey(): string | null;
  getState(): ConnectionState;
  sendPacket(type: number, payload: Uint8Array): void;
  onStateChange(callback: (state: ConnectionState) => void): void;
  onPacketReceived(
    callback: (packet: ParsedPacket, payload: Uint8Array) => void,
  ): void;
}
