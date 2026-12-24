import {
  createWasmModule,
  initMirrorWasm,
  type MirrorModule,
} from "@ascii-chat/shared/wasm";
import {
  drawSelectedTestPatternFrame,
  getTestPatternMode,
  releaseTestPatternFrame,
} from "../../../packages/shared/src/testPattern";
import { AudioPipeline } from "../../src/audio/AudioPipeline";
import { parseAsciiFrame } from "../../src/network/AsciiFrameParser";
import { BrowserHostSession } from "../../src/network/BrowserHostSession";
import {
  buildCapabilitiesPacket,
  buildImageFrameH265Payload,
  buildImageFramePayload,
  buildStreamStartPacket,
  VIDEO_CODEC_CAP_H264,
  VIDEO_CODEC_CAP_H265,
  VIDEO_CODEC_CAP_RGBA,
} from "../../src/network/packetBuilders";
import type { ClientSession } from "../../src/network/Transport";
import {
  getVideoEncoding,
  selectVideoEncoder,
} from "../../src/network/videoEncoding";
import type { VideoUploadEncoder } from "../../src/network/VideoUploadEncoder";
import { WebRTCSession } from "../../src/network/WebRTCSession";
import { ConnectionState, PacketType } from "../../src/wasm/client";

let session: ClientSession | null = null;
let manualVideo = false;
let audioRequested = false;
let probeEncoder: VideoUploadEncoder | null = null;
let audio: AudioPipeline | null = null;
const peers: RTCPeerConnection[] = [];
const OriginalPeer = window.RTCPeerConnection;
window.RTCPeerConnection = class extends OriginalPeer {
  constructor(configuration?: RTCConfiguration) {
    super(configuration);
    peers.push(this);
  }
};
interface ProbeOptions {
  manualVideo?: boolean;
  audio?: boolean;
  turnServers?: string[];
  turnUsername?: string;
  turnCredential?: string;
  iceTransportPolicy?: RTCIceTransportPolicy;
}
const probe = {
  decodedAudioBlocks: 0,
  audioBlocks: 0,
  audioSamples: 0,
  lastAudioAt: 0,
  audioTimes: [] as number[],
  async routes() {
    const routes = [];
    for (const [peer, connection] of peers.entries()) {
      if (connection.connectionState !== "connected") continue;
      const stats = await connection.getStats();
      for (const report of stats.values()) {
        if (report.type !== "transport" || !report.selectedCandidatePairId) {
          continue;
        }
        const pair = stats.get(report.selectedCandidatePairId);
        const local = stats.get(pair.localCandidateId);
        const remote = stats.get(pair.remoteCandidateId);
        routes.push({
          peer,
          state: pair.state,
          local: local.candidateType,
          remote: remote.candidateType,
          bytesSent: pair.bytesSent,
          bytesReceived: pair.bytesReceived,
        });
      }
    }
    return routes;
  },
  name: "",
  participant: "",
  migrations: 0,
  frames: 0,
  unique: 0,
  status: "Idle",
  error: "",
  art: "",
  states: [] as number[],
  sentVideoPackets: 0,
  get hostVideoCodecCapabilities() {
    return session?.hostVideoCodecCapabilities ?? VIDEO_CODEC_CAP_RGBA;
  },
  async preferredUploadCodec() {
    const encoder = await selectVideoEncoder(
      "auto",
      320,
      240,
      20,
      () => {},
      undefined,
      probe.hostVideoCodecCapabilities,
    );
    const codec = encoder?.codec ?? "raw";
    encoder?.destroy();
    return codec;
  },
  async setCodec() {
    if (!session) throw new Error("Join before selecting a codec");
    probeEncoder?.destroy();
    probeEncoder = null;
    const current = session;
    const preference = getVideoEncoding();
    probeEncoder = await selectVideoEncoder(
      preference,
      320,
      240,
      20,
      (chunk, codec) => {
        probe.sentVideoPackets++;
        current.sendPacket(
          codec === "hevc"
            ? PacketType.IMAGE_FRAME_H265
            : PacketType.IMAGE_FRAME_H264,
          buildImageFrameH265Payload(
            chunk.flags,
            chunk.width,
            chunk.height,
            chunk.data,
          ),
        );
      },
      undefined,
      current.hostVideoCodecCapabilities,
    );
    const bit =
      probeEncoder?.codec === "hevc"
        ? VIDEO_CODEC_CAP_H265
        : probeEncoder?.codec === "h264"
          ? VIDEO_CODEC_CAP_H264
          : 0;
    current.sendPacket(
      PacketType.CLIENT_CAPABILITIES,
      buildCapabilitiesPacket(
        40,
        16,
        20,
        undefined,
        undefined,
        undefined,
        undefined,
        undefined,
        VIDEO_CODEC_CAP_RGBA | bit,
      ),
    );
    current.sendPacket(
      PacketType.STREAM_START,
      buildStreamStartPacket(audioRequested),
    );
    await initMirrorWasm((options) =>
      createWasmModule<MirrorModule>("mirror", options),
    );
    return probeEncoder?.codec ?? "raw";
  },
  async emitPattern(blank: boolean, index: number) {
    if (!session) throw new Error("Join before sending video");
    const canvas = document.createElement("canvas");
    canvas.width = 320;
    canvas.height = 240;
    const context = canvas.getContext("2d")!;
    if (blank) {
      context.fillStyle = "#000";
      context.fillRect(0, 0, canvas.width, canvas.height);
    } else {
      if (getTestPatternMode() !== "test") throw new Error("Expected ?test");
      if (
        !drawSelectedTestPatternFrame(
          "test",
          context,
          canvas.width,
          canvas.height,
          1000,
        )
      ) {
        throw new Error("Could not render the test pattern");
      }
      releaseTestPatternFrame(context);
    }
    if (probeEncoder) {
      const frame = new VideoFrame(canvas, { timestamp: index * 50_000 });
      try {
        probeEncoder.encode(frame, 20, true);
      } finally {
        frame.close();
      }
    } else {
      probe.sentVideoPackets++;
      session.sendPacket(
        PacketType.IMAGE_FRAME,
        buildImageFramePayload(
          new Uint8Array(
            context.getImageData(0, 0, canvas.width, canvas.height).data.buffer,
          ),
          canvas.width,
          canvas.height,
        ),
      );
    }
  },
  async start(
    create: boolean,
    name: string,
    signalingUrl: string,
    config: ProbeOptions = {},
  ) {
    manualVideo = config.manualVideo ?? false;
    audioRequested = Boolean(config.audio);
    const options = {
      createSession: create,
      sessionName: name,
      password: "",
      signalingUrl,
      stunServers: [] as string[],
      turnServers: [] as string[],
      ...config,
      onCreated: (value: string) => {
        probe.name = value;
      },
      onProgress: (value: string) => {
        if (value === "Migrating to elected successor") probe.migrations++;
        console.info("[HandoffProbe]", value);
        probe.status = value;
        document.querySelector("#status")!.textContent = value;
      },
    };
    session = create
      ? new BrowserHostSession(options, 40, 16)
      : new WebRTCSession(options, 40, 16);
    session.onStateChange((state) => {
      probe.states.push(state);
      console.info("[HandoffProbe] state", state);
      if (state === ConnectionState.CONNECTED) {
        session!.sendPacket(
          PacketType.CLIENT_CAPABILITIES,
          buildCapabilitiesPacket(40, 16, 20),
        );
        if (create || !manualVideo) {
          session!.sendPacket(
            PacketType.STREAM_START,
            buildStreamStartPacket(Boolean(config.audio)),
          );
        }
      }
    });
    session.onPacketReceived((packet, payload) => {
      if (
        packet.type === PacketType.AUDIO_BATCH ||
        packet.type === PacketType.AUDIO_OPUS_BATCH
      ) {
        try {
          audio?.playPacket(packet.type, payload);
        } catch (error) {
          probe.error = String(error);
        }
        return;
      }
      if (packet.type !== PacketType.ASCII_FRAME) return;
      const frame = parseAsciiFrame(payload);
      const art = frame.ansiString
        .replace(
          /([^\x1b\r\n])\x1b\[(\d+)b/g,
          (_, glyph: string, count: string) =>
            glyph.repeat(1 + Math.min(40, Number(count))),
        )
        .replace(/\x1b\[[0-?]*[ -/]*[@-~]/g, "");
      probe.frames++;
      if (art !== probe.art) probe.unique++;
      probe.art = art;
      document.querySelector("#media")!.textContent = art;
    });
    await session.connect();
    if (config.audio) {
      audio = new AudioPipeline({
        onAudioData(payload) {
          if (session?.getState() === ConnectionState.CONNECTED) {
            session.sendPacket(PacketType.AUDIO_OPUS_BATCH, payload);
          }
        },
        onError(error) {
          probe.error = String(error);
        },
        onPlaybackSamples(samples) {
          probe.decodedAudioBlocks++;
          const rms = Math.sqrt(
            samples.reduce((sum, n) => sum + n * n, 0) / samples.length,
          );
          if (rms < 0.005) return;
          probe.audioBlocks++;
          probe.audioSamples += samples.length;
          probe.lastAudioAt = performance.now();
          probe.audioTimes.push(probe.lastAudioAt);
          document.querySelector("#audio")!.textContent =
            `Decoded remote audio: ${probe.audioBlocks} blocks, ${probe.audioSamples} samples`;
        },
      });
      await audio.enablePlayback();
      await audio.startCapture();
    }
    const identity = (
      session as unknown as { joined: { participantId: Uint8Array } }
    ).joined.participantId;
    probe.participant = Array.from(identity.slice(0, 4), (n) =>
      n.toString(16).padStart(2, "0"),
    ).join("");
  },
  stop() {
    probeEncoder?.destroy();
    probeEncoder = null;
    audio?.close();
    audio = null;
    session?.disconnect();
    session = null;
  },
};
let frame = 0;
setInterval(() => {
  if (
    manualVideo ||
    !session ||
    session.getState() !== ConnectionState.CONNECTED
  ) {
    return;
  }
  const width = 80,
    height = 48;
  const bytes = new Uint8Array(24 + width * height * 3),
    view = new DataView(bytes.buffer);
  view.setUint32(0, width);
  view.setUint32(4, height);
  view.setUint32(8, 1);
  frame++;
  for (let y = 0; y < height; ++y) {
    for (let x = 0; x < width; ++x) {
      const offset = 24 + (y * width + x) * 3;
      const value = Math.floor(
        (Math.sin((x + frame * 3) / 7) + Math.cos((y + frame) / 5) + 2) * 63,
      );
      bytes[offset] = value;
      bytes[offset + 1] = value;
      bytes[offset + 2] = value;
    }
  }
  try {
    session.sendPacket(PacketType.IMAGE_FRAME, bytes);
  } catch (error) {
    probe.error = String(error);
  }
}, 50);

Object.assign(window, { handoffProbe: probe });
