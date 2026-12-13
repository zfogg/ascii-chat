import { buildCapabilitiesPacket, buildStreamStartPacket, ClientConnection, parseAsciiFrame } from "ascii-chat/network";
import { type AsciiFrame, FrameFlags, parseRenderDimensions } from "ascii-chat/network/AsciiFrameParser";
import { BrowserHostSession } from "ascii-chat/network/BrowserHostSession";
import { clientEndpoint } from "ascii-chat/network/clientEndpoint";
import { RenderSettingsControl, SETTINGS_ACK } from "ascii-chat/network/RenderSettings";
import type { ClientSession } from "ascii-chat/network/Transport";
import { parseVideoUploadTarget } from "ascii-chat/network/VideoUploadTarget";
import { type DiscoveryOptions, WebRTCSession } from "ascii-chat/network/WebRTCSession";
import { WebTransportClientSession } from "ascii-chat/network/WebTransportClientSession";
import { WebTransportFallbackSession } from "ascii-chat/network/WebTransportFallbackSession";
import type { AsciiChatOptions } from "ascii-chat/wasm";
import { useLayoutEffect } from "react";
import { useCallback, useEffect, useRef, useState } from "react";
import type { AsciiChatSettingsState, AsciiRendererHandle } from "../components";
import type { ClientCryptoOptions } from "../wasm/client";
import {
  ConnectionState,
  PacketType,
  supportsOrderedRenderDimensions,
  supportsVideoUploadTarget,
} from "../wasm/client";
import { useVideoEncodings } from "./useVideoEncodings";

const STATE_NAMES: Record<number, string> = {
  [ConnectionState.DISCONNECTED]: "Disconnected",
  [ConnectionState.CONNECTING]: "Connecting",
  [ConnectionState.HANDSHAKE]: "Secure handshake...",
  [ConnectionState.CONNECTED]: "Connected",
  [ConnectionState.ERROR]: "Connection lost",
};

// Simple hash function for frame content
const hashFrame = (content: string): string => {
  let hash = 2_166_136_261;
  for (let i = 0; i < content.length; i++) {
    hash = Math.imul(hash ^ content.charCodeAt(i), 16_777_619);
  }
  return (hash >>> 0).toString(36);
};

interface UseClientConnectionOptions {
  autoConnect?: boolean;
  applicationEncryption?: boolean;
  cryptoOptions?: ClientCryptoOptions;
  discovery?: DiscoveryOptions;
  onAudioPacket?: (type: number, payload: Uint8Array) => void;
  onConnectionStateChange?: (state: ConnectionState) => void;
  serverUrl: string;
  fallbackWebSocketUrl?: string;
  terminalDimensions: { cols: number; rows: number };
  settings: AsciiChatSettingsState;
  rendererRef: React.RefObject<AsciiRendererHandle | null>;
  frameQueueRef: React.MutableRefObject<AsciiFrame[]>;
  uniqueReceivedFramesRef: React.MutableRefObject<Record<string, number>>;
  uniqueReceivedFrameCountRef: React.MutableRefObject<number>;
  changedReceivedFrameCountRef: React.MutableRefObject<number>;
  uniqueReceivedFrameOrderRef: React.MutableRefObject<string[]>;
  frameCountRef: React.MutableRefObject<number>;
  receivedFrameCountRef: React.MutableRefObject<number>;
  frameReceiptTimesRef: React.MutableRefObject<number[]>;
  onFrameAvailableRef?: React.RefObject<(() => void) | null>;
  onWasmInitialized: () => void;
}

export function useClientConnection(options: UseClientConnectionOptions) {
  const {
    autoConnect = false,
    applicationEncryption,
    cryptoOptions,
    serverUrl,
    fallbackWebSocketUrl,
    terminalDimensions,
    settings,
    rendererRef,
    frameQueueRef,
    uniqueReceivedFramesRef,
    uniqueReceivedFrameCountRef,
    changedReceivedFrameCountRef,
    uniqueReceivedFrameOrderRef,
    frameCountRef,
    receivedFrameCountRef,
    frameReceiptTimesRef,
    onFrameAvailableRef,
    onWasmInitialized,
    discovery,
    onAudioPacket,
    onConnectionStateChange,
  } = options;

  const { validate: validateEncoding } = useVideoEncodings({
    fps: settings.targetFps,
  });
  const clientRef = useRef<ClientSession | null>(null);
  const [status, setStatus] = useState<string>("Disconnected");
  const [publicKey, setPublicKey] = useState<string>("");
  const [connectionState, setConnectionState] = useState<ConnectionState>(
    ConnectionState.DISCONNECTED,
  );
  const [showModal, setShowModal] = useState(false);
  const [error, setError] = useState<string>("");
  const [wasmInitialized, setWasmInitialized] = useState(false);
  const [renderSettingsStatus, setRenderSettingsStatus] = useState("");
  const renderControl = useRef<RenderSettingsControl | null>(null);
  const renderTimeout = useRef<ReturnType<typeof setTimeout> | null>(null);
  const sendRenderSettings = useCallback((values: AsciiChatOptions) => {
    if (!renderControl.current) return false;
    renderControl.current.send(values);
    setRenderSettingsStatus("Applying rendering settings…");
    if (renderTimeout.current) clearTimeout(renderTimeout.current);
    renderTimeout.current = setTimeout(
      () => setRenderSettingsStatus("The server did not confirm these settings."),
      5000,
    );
    return true;
  }, []);

  const reconnectAttemptRef = useRef<number>(0);
  const receivedFrameHashRef = useRef<string | null>(null);
  const reconnectTimeoutRef = useRef<ReturnType<typeof setTimeout> | null>(
    null,
  );
  const [retryGeneration, setRetryGeneration] = useState(0);
  const autoReconnectEnabledRef = useRef(false);
  const autoConnectStartedRef = useRef(false);

  const connectToServer = useCallback(
    async (options?: { showErrors?: boolean }) => {
      const showErrors = options?.showErrors ?? true;
      let attemptStarted = false;
      let attempt: ClientSession | undefined;
      try {
        console.log("[Client] connectToServer() called");
        console.log(`[Client] Server URL: ${serverUrl}`);
        console.log(
          `[Client] Terminal dimensions state: ${terminalDimensions.cols}x${terminalDimensions.rows}`,
        );
        console.log(`[Client] Starting connection attempt to: ${serverUrl}`);

        validateEncoding();
        attemptStarted = true;
        if (reconnectTimeoutRef.current !== null) {
          clearTimeout(reconnectTimeoutRef.current);
          reconnectTimeoutRef.current = null;
        }
        setStatus("Connecting...");
        setError("");
        autoReconnectEnabledRef.current = !discovery?.createSession;
        setConnectionState(ConnectionState.CONNECTING);

        // Disconnect existing connection if any
        const previous = clientRef.current;
        clientRef.current = null;
        frameQueueRef.current.length = 0;
        if (previous) {
          console.log("[Client] Disconnecting previous connection");
          previous.disconnect();
        }

        const width = terminalDimensions.cols || 80;
        const height = terminalDimensions.rows || 40;
        console.log(
          `[Client] Creating ClientConnection with dimensions: ${width}x${height}`,
        );

        const conn: ClientSession = discovery
          ? new (discovery.createSession ? BrowserHostSession : WebRTCSession)(
            { ...discovery, onProgress: setStatus },
            width,
            height,
          )
          : (() => {
            const endpoint = clientEndpoint(serverUrl);
            const directOptions = {
              serverUrl: endpoint.url,
              ...(applicationEncryption === undefined
                ? {}
                : { applicationEncryption }),
              ...(cryptoOptions ? { cryptoOptions } : {}),
              width,
              height,
            };
            if (endpoint.mode !== "websocket") {
              return endpoint.mode === "auto" && fallbackWebSocketUrl
                ? new WebTransportFallbackSession(
                  directOptions,
                  fallbackWebSocketUrl,
                )
                : new WebTransportClientSession(directOptions);
            }
            return new ClientConnection(directOptions);
          })();

        let pendingDimensions: ReturnType<typeof parseRenderDimensions>;
        let receivedDimensions: ReturnType<typeof parseRenderDimensions>;
        let renderEpoch = conn.videoUploadEpoch;
        attempt = conn;
        clientRef.current = conn;

        renderControl.current = new RenderSettingsControl(conn);
        setRenderSettingsStatus("");
        conn.onStateChange((state) => {
          if (clientRef.current !== conn) return;
          if (
            state === ConnectionState.DISCONNECTED
            && autoReconnectEnabledRef.current
          ) {
            state = ConnectionState.ERROR;
          }
          if (state === ConnectionState.CONNECTING) {
            pendingDimensions = receivedDimensions = undefined;
            delete conn.videoUploadTarget;
            renderControl.current = new RenderSettingsControl(conn);
            if (renderTimeout.current) clearTimeout(renderTimeout.current);
            setRenderSettingsStatus("");
          }
          onConnectionStateChange?.(state);
          const stateName = STATE_NAMES[state] || "Unknown";
          console.log(`[Client] State change: ${state} (${stateName})`);

          setConnectionState(state);
          setStatus(stateName);

          if (state === ConnectionState.CONNECTED) {
            conn.requiresVideoUploadTarget = !discovery && supportsVideoUploadTarget();
            reconnectAttemptRef.current = 0;
            console.log(
              "[Client] CONNECTED state reached, attempting to send CLIENT_CAPABILITIES and STREAM_START",
            );

            // Check renderer dimensions
            const rendererDims = rendererRef.current?.getDimensions();
            console.log(
              `[Client] Renderer dimensions: ${
                rendererDims
                  ? `${rendererDims.cols}x${rendererDims.rows}`
                  : "null/undefined"
              }`,
            );
            console.log(
              `[Client] Renderer ref available: ${rendererRef.current ? "yes" : "no"}`,
            );

            // Send terminal capabilities after handshake
            // Use renderer dimensions if available, otherwise use defaults
            const dims = rendererDims && rendererDims.cols > 0
              ? rendererDims
              : { cols: 80, rows: 40 };
            console.log(
              `[Client] Using dimensions for capabilities: ${dims.cols}x${dims.rows}`,
            );

            // Send capabilities and stream start with retry logic since WASM state might not match React state immediately
            const sendSetupPackets = () => {
              try {
                console.log(
                  `[Client] Building CLIENT_CAPABILITIES packet (type=${PacketType.CLIENT_CAPABILITIES})`,
                );
                const capsPayload = buildCapabilitiesPacket(
                  dims.cols,
                  dims.rows,
                  settings.targetFps,
                  settings.colorMode,
                  settings.colorFilter,
                  settings.palette,
                  settings.paletteChars,
                  settings.matrixRain,
                  conn.videoCodecCapabilities,
                  settings.renderMode,
                  conn.requiresVideoUploadTarget,
                  supportsOrderedRenderDimensions(),
                );
                console.log(
                  `[Client] Payload size: ${capsPayload.length} bytes`,
                );
                console.log(`[Client] Sending CLIENT_CAPABILITIES packet...`);
                conn.sendPacket(PacketType.CLIENT_CAPABILITIES, capsPayload);
                console.log(`[Client] CLIENT_CAPABILITIES sent successfully`);

                // Send STREAM_START to tell server we're about to send video
                console.log(
                  `[Client] Building STREAM_START packet (type=${PacketType.STREAM_START})`,
                );
                const streamPayload = buildStreamStartPacket(false); // Video only, no audio
                console.log(`[Client] Sending STREAM_START packet...`);
                conn.sendPacket(PacketType.STREAM_START, streamPayload);
                console.log(`[Client] STREAM_START sent successfully`);
              } catch (err) {
                console.error("[Client] Failed to send setup packets:", err);
                // Retry after 100ms if it failed
                setError(`Could not start media: ${String(err)}`);
              }
            };
            sendSetupPackets();
          }

          if (state === ConnectionState.ERROR) {
            console.error("[Client] Connection error state reached");
            if (conn.canReconnect === false) {
              autoReconnectEnabledRef.current = false;
            }
            if (autoReconnectEnabledRef.current) {
              setRetryGeneration((value) => value + 1);
            } else if (showErrors) {
              setError("Connection error");
              setShowModal(true);
            }
          }
        });

        conn.onPacketReceived((parsed, decryptedPayload) => {
          if (clientRef.current !== conn) return;
          if (renderEpoch !== conn.videoUploadEpoch) {
            renderEpoch = conn.videoUploadEpoch;
            pendingDimensions = receivedDimensions = undefined;
          }
          const expectedDimensions = pendingDimensions ?? receivedDimensions;
          pendingDimensions = undefined;
          if (parsed.type === PacketType.RENDER_DIMENSIONS) {
            pendingDimensions = parseRenderDimensions(decryptedPayload);
            return;
          }
          if (parsed.type === PacketType.VIDEO_UPLOAD_TARGET) {
            const target = parseVideoUploadTarget(decryptedPayload);
            const current = conn.videoUploadTarget;
            if (
              target
              && (!current
                || current.epoch !== conn.videoUploadEpoch
                || target.generation > current.target.generation)
            ) {
              conn.videoUploadTarget = { target, epoch: conn.videoUploadEpoch };
            }
            return;
          }
          if (
            parsed.type === PacketType.AUDIO_BATCH
            || parsed.type === PacketType.AUDIO_OPUS_BATCH
          ) {
            onAudioPacket?.(parsed.type, decryptedPayload);
          }
          if (parsed.type === SETTINGS_ACK) {
            const result = renderControl.current?.receive(decryptedPayload);
            if (result) {
              if (renderTimeout.current) clearTimeout(renderTimeout.current);
              setRenderSettingsStatus(
                result.status
                  ? "The server rejected these rendering settings."
                  : `Rendering settings applied · ${result.values["fps"]} FPS`,
              );
            }
          }
          if (parsed.type === PacketType.ASCII_FRAME) {
            if (conn.getState() !== ConnectionState.CONNECTED) return;
            receivedFrameCountRef.current++;
            const now = performance.now();
            frameReceiptTimesRef.current.push(now);
            if (frameReceiptTimesRef.current.length > 10) {
              frameReceiptTimesRef.current.splice(
                0,
                frameReceiptTimesRef.current.length - 10,
              );
            }

            try {
              const frame = parseAsciiFrame(decryptedPayload);
              if (
                (frame.header.flags & FrameFlags.ORDERED_DIMENSIONS)
                && (expectedDimensions?.width !== frame.header.width
                  || expectedDimensions.height !== frame.header.height)
              ) {
                return;
              }
              // Carry validated geometry on the individual queued frame, so
              // presentation never sees a resize ahead of the frame it belongs to.
              if (frame.header.flags & FrameFlags.ORDERED_DIMENSIONS) receivedDimensions = frame.header;
              // Track unique frames at reception (for measuring actual frames from server)
              const frameHash = hashFrame(frame.ansiString);
              const previousFrameHash = receivedFrameHashRef.current;
              if (previousFrameHash !== frameHash) {
                changedReceivedFrameCountRef.current++;
                receivedFrameHashRef.current = frameHash;
              }
              if (!uniqueReceivedFramesRef.current[frameHash]) {
                uniqueReceivedFrameCountRef.current++;
                uniqueReceivedFrameOrderRef.current.push(frameHash);
                if (uniqueReceivedFrameOrderRef.current.length > 256) {
                  const expiredHash = uniqueReceivedFrameOrderRef.current.shift();
                  if (expiredHash !== undefined) {
                    delete uniqueReceivedFramesRef.current[expiredHash];
                  }
                }
                uniqueReceivedFramesRef.current[frameHash] = 0;
              }
              uniqueReceivedFramesRef.current[frameHash]++;

              // Queue frame for the render loop to process at target FPS
              // This prevents frame accumulation when tab is hidden
              frameQueueRef.current.push(frame);
              onFrameAvailableRef?.current?.();
              if (frameQueueRef.current.length > 3) {
                frameQueueRef.current.splice(
                  0,
                  frameQueueRef.current.length - 3,
                );
              }

              window.__clientFrameMetrics = {
                lastRenderedFrame: window.__clientFrameMetrics?.lastRenderedFrame ?? "",
                rendered: frameCountRef.current,
                received: receivedFrameCountRef.current,
                changedReceived: changedReceivedFrameCountRef.current,
                queueDepth: frameQueueRef.current.length,
                uniqueRendered: window.__clientFrameMetrics?.uniqueRendered ?? 0,
                frameHashes: uniqueReceivedFramesRef.current,
              };
            } catch (err) {
              console.error("[Client] Failed to parse ASCII frame:", err);
            }
          }
        });

        console.log("[Client] Calling conn.connect()...");
        await conn.connect();
        console.log("[Client] conn.connect() completed successfully");

        if (clientRef.current !== conn) return;
        // Only mark WASM as initialized AFTER connection and WASM init complete
        setWasmInitialized(true);
        onWasmInitialized();

        clientRef.current = conn;
        const pubKey = conn.getPublicKey() || "";
        console.log(`[Client] Public key set: ${pubKey.substring(0, 20)}...`);
        setPublicKey(pubKey);
      } catch (err) {
        const errMsg = err instanceof Error ? err.message : String(err);
        console.error("[Client] Connection failed:", errMsg);
        console.error("[Client] Error object:", err);
        console.error(
          "[Client] Error stack:",
          err instanceof Error ? err.stack : "unknown",
        );
        if (attempt && clientRef.current !== attempt) return;
        if (attemptStarted && autoReconnectEnabledRef.current) {
          onConnectionStateChange?.(ConnectionState.ERROR);
          setConnectionState(ConnectionState.ERROR);
          setError(errMsg);
          setRetryGeneration((value) => value + 1);
        } else if (showErrors) {
          setStatus(`Error: ${errMsg}`);
          setError(errMsg);
          setShowModal(true);
        }
        throw err; // Re-throw so auto-connect can retry
      }
    },
    [
      validateEncoding,
      serverUrl,
      fallbackWebSocketUrl,
      applicationEncryption,
      cryptoOptions,
      terminalDimensions,
      settings,
      rendererRef,
      frameQueueRef,
      uniqueReceivedFramesRef,
      uniqueReceivedFrameCountRef,
      changedReceivedFrameCountRef,
      uniqueReceivedFrameOrderRef,
      frameCountRef,
      receivedFrameCountRef,
      frameReceiptTimesRef,
      onFrameAvailableRef,
      onWasmInitialized,
      discovery,
      onAudioPacket,
      onConnectionStateChange,
    ],
  );
  const connectToServerRef = useRef(connectToServer);
  useLayoutEffect(() => {
    connectToServerRef.current = connectToServer;
  }, [connectToServer]);

  // Retry transient failures both before and after the first connection.
  useEffect(() => {
    if (
      connectionState !== ConnectionState.ERROR
      || !autoReconnectEnabledRef.current
    ) {
      return;
    }

    reconnectAttemptRef.current++;
    const delayMs = Math.min(5000, 500 * reconnectAttemptRef.current);
    setStatus(
      `Connection lost · reconnecting in ${(delayMs / 1000).toFixed(1)}s`,
    );
    reconnectTimeoutRef.current = setTimeout(() => {
      reconnectTimeoutRef.current = null;
      if (autoReconnectEnabledRef.current) {
        void connectToServerRef.current({ showErrors: false }).catch(() => {});
      }
    }, delayMs);

    return () => {
      if (reconnectTimeoutRef.current) {
        clearTimeout(reconnectTimeoutRef.current);
        reconnectTimeoutRef.current = null;
      }
    };
  }, [connectionState, retryGeneration, validateEncoding]);

  // Frame gaps can come from paused media or background-tab throttling.
  // Transport state callbacks, not video cadence, determine connection health.

  const handleDisconnect = useCallback(() => {
    console.log("[Client] handleDisconnect() called");
    autoReconnectEnabledRef.current = false;
    reconnectAttemptRef.current = 0;
    if (reconnectTimeoutRef.current) clearTimeout(reconnectTimeoutRef.current);
    reconnectTimeoutRef.current = null;

    const previous = clientRef.current;
    clientRef.current = null;
    if (previous) {
      console.log("[Client] Disconnecting from server");
      previous.disconnect();
    }

    console.log("[Client] Clearing connection state");
    setConnectionState(ConnectionState.DISCONNECTED);
    setStatus("Disconnected");
    setPublicKey("");
  }, []);

  // Connecting starts with an explicit user action or a `?connect` link.
  useEffect(() => {
    if (discovery || !autoConnect || autoConnectStartedRef.current) return;
    autoConnectStartedRef.current = true;
    void connectToServer().catch(() => {});
  }, [autoConnect, connectToServer, discovery]);

  useEffect(
    () => () => {
      if (renderTimeout.current) clearTimeout(renderTimeout.current);
      autoReconnectEnabledRef.current = false;
      if (reconnectTimeoutRef.current !== null) {
        clearTimeout(reconnectTimeoutRef.current);
      }
      reconnectTimeoutRef.current = null;
      const previous = clientRef.current;
      clientRef.current = null;
      previous?.disconnect();
    },
    [],
  );

  return {
    clientRef,
    renderSettingsStatus,
    sendRenderSettings,
    status,
    publicKey,
    connectionState,
    showModal,
    setShowModal,
    error,
    setError,
    wasmInitialized,
    connectToServer,
    handleDisconnect,
  };
}
