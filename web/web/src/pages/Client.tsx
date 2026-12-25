const VISUALIZATION_READ_SAMPLES = 1024;
const CALL_ACDS = "wss://3pee.egret-sunfish.ts.net:8443/acds";
const TAILNET_CALL_ACDS = "wss://3pee.egret-sunfish.ts.net/acds";
const CALL_WAIT_MS = 60 * 60 * 1000;
import { fetchSessionStrings } from "@ascii-chat/shared/utils";
import { FramePresentationScheduler } from "ascii-chat/network/FramePresentationScheduler";
import { AsciiChatContext, AsciiChatProvider, useAsciiChatContext } from "ascii-chat/react";
import { useCallback, useContext, useEffect, useId, useLayoutEffect, useMemo, useRef, useState } from "react";
import { AnimatedPanel, PanelChevron } from "../components/AnimatedPanel";
import { MediaAudioControls } from "../components/MediaAudioControls";
import { RecordingControls } from "../components/RecordingControls";
import { ScreenShareControls } from "../components/ScreenShareControls";
import { SessionInvite } from "../components/SessionInvite";
import { useAutoGridSize } from "../hooks/useAutoGridSize";
import { useCameraFrameRate } from "../hooks/useCameraFrameRate";
import { MediaSourceType } from "../hooks/useClientLike";
import { useDisplayCapture } from "../hooks/useDisplayCapture";
import { renderPreferences, useEngineSettings } from "../hooks/useEngineSettings";
import { useMediaAudio } from "../hooks/useMediaAudio";
import { useMirrorFile } from "../hooks/useMirrorFile";
import { useRenderSettings } from "../hooks/useRenderSettings";
import { useSessionRecording } from "../hooks/useSessionRecording";
import { useUrlOption } from "../hooks/useUrlOption";
import { useUrlState } from "../hooks/useUrlState";
import { sessionUiMedia } from "../utils/sessionUi";
import { readUrlValue } from "../utils/urlState";
import "./call.css";

// Extend Window interface for frame metrics
declare global {
  interface Window {
    __clientFrameMetrics?: {
      rendered: number;
      received: number;
      changedReceived?: number;
      queueDepth: number;
      uniqueRendered?: number;
      frameHashes?: Record<string, number>;
      lastRenderedFrame?: string;
    };
    __webrtcBridgeMetrics?: {
      chunks: number;
      bytes: number;
      pending: number;
      dataType: string;
      isArrayBuffer: boolean;
    };
  }
}
import { DISCOVERY_SERVICE_URL, service, SITES } from "@ascii-chat/shared/utils";
import { buildStreamStartPacket } from "ascii-chat/network";
import type { AsciiFrame } from "ascii-chat/network/AsciiFrameParser";
import type { DiscoveryOptions } from "ascii-chat/network/WebRTCSession";
import type { SessionReconnectView } from "ascii-chat/react";
import { isTestMode } from "ascii-chat/video";
import type { MirrorModule } from "ascii-chat/wasm";
import {
  adoptMirrorWasmModule,
  cleanupRenderSession,
  convertFrameToAscii,
  getMirrorModule,
  renderAudioVisualization,
  resetAdoptedMirrorWasmModule,
  submitAudioVisualizationSamples,
} from "ascii-chat/wasm";
import type { AsciiChatSettingsState, AsciiRendererHandle } from "../components";
import { AsciiCanvas, AsciiChatWebHead, BinarySettings, ModeHeader, PageLayout } from "../components";
import { AsciiChatCryptoModal } from "../components/AsciiChatCryptoModal";
import { CaptionControls } from "../components/CaptionControls";
import { HelpLabel } from "../components/HelpLabel";
import { LOCKED_SETTINGS_HELP } from "../components/lockedSettings";
import { Tooltip } from "../components/Tooltip";
import {
  applyMirrorWasmSettings,
  setMirrorWasmDimensions,
  useCanvasCapture,
  useClientConnection,
  useRenderLoop,
  useWebcamStream,
} from "../hooks";
import { useCaptions } from "../hooks/useCaptions";
import { AsciiChatMode, DEFAULT_SETTINGS } from "../utils";
import type { VerificationKeyTarget } from "../utils/cryptoSettings";
import {
  getActivePassword,
  getActivePrivateKey,
  getActiveVerificationKey,
  loadCryptoSettings,
  saveCryptoSettings,
  writeCryptoUrl,
} from "../utils/cryptoSettings";
import {
  getMediaDevicePreferences,
  MEDIA_DEVICE_PREFERENCES_CHANGED,
  type MediaDevicePreferencesChange,
} from "../utils/mediaDevicePreferences";
import { shortFingerprint, useKeyDetails } from "../utils/useKeyDetails";
import type { ClientCryptoOptions } from "../wasm/client";
import {
  cleanupClientWasm,
  ConnectionState,
  forgetUnlockedBrowserKey,
  getClientWasmModule,
  initClientWasm,
  PacketType,
} from "../wasm/client";

export function ClientPage(props: { discoveryMode?: boolean; callMode?: boolean }) {
  const context = useContext(AsciiChatContext);
  return context ? <ClientPageContent {...props} /> : (
    <AsciiChatProvider
      initialCryptoSettings={loadCryptoSettings}
      initialDevicePreferences={getMediaDevicePreferences}
    >
      <ClientPageContent {...props} />
    </AsciiChatProvider>
  );
}

function ClientPageContent({
  discoveryMode = false,
  callMode = false,
}: {
  discoveryMode?: boolean;
  callMode?: boolean;
}) {
  const params = new URLSearchParams(window.location.search);
  const syntheticAudio = params.has("test");
  const [connectionRequested, setConnectionRequested] = useUrlState("connect", false);
  const requestedConnection = !callMode && (connectionRequested || (!discoveryMode && isTestMode()))
    && (!discoveryMode || !!params.get("session")?.trim());
  const [sessionName, setSessionName] = useUrlOption("session", "session_string", "");
  const [creatingSession, setCreatingSession] = useState(false);
  const [createdSession, setCreatedSession] = useState("");
  const [callStarted, setCallStarted] = useState(0);
  const [callElapsed, setCallElapsed] = useState(0);
  const [callAnswered, setCallAnswered] = useState(false);
  const [callTimedOut, setCallTimedOut] = useState(false);
  const [callNotificationFailed, setCallNotificationFailed] = useState(false);
  const ringRequest = useRef<AbortController | null>(null);
  const [sessionNamePlaceholder, setSessionNamePlaceholder] = useState("");
  const sessionNameRequest = useRef<Promise<string[]> | null>(null);
  useEffect(() => {
    if (!discoveryMode) return;
    let cancelled = false;
    sessionNameRequest.current ??= fetchSessionStrings(1);
    void sessionNameRequest.current
      .then(([name]) => {
        if (!cancelled) setSessionNamePlaceholder(name || "Enter session name");
      })
      .catch(() => {
        if (!cancelled) setSessionNamePlaceholder("Enter session name");
      });
    return () => {
      cancelled = true;
    };
  }, [discoveryMode]);
  const [sessionPassword, setSessionPassword] = useUrlOption(
    "sessionPassword",
    "sessionPassword",
    "",
    true,
    true,
  );
  const [connectionRoute, setConnectionRoute] = useUrlState<"all" | "relay">(
    "connectionRoute",
    "all",
  );
  const [turnUsername, setTurnUsername] = useUrlOption("turnUsername", "turn_username", "");
  const [turnCredential, setTurnCredential] = useUrlOption(
    "turnCredential",
    "turn_credential",
    "",
    true,
  );
  const [signalingUrl, setSignalingUrl] = useUrlOption(
    "signalingUrl",
    "discovery_server",
    DISCOVERY_SERVICE_URL,
  );
  const { cryptoSettings, setCryptoSettings, unlockedKeys } = useAsciiChatContext();
  useEffect(() => {
    writeCryptoUrl(cryptoSettings);
  }, [cryptoSettings]);
  const [securityModalOpen, setSecurityModalOpen] = useUrlState("crypto", false);
  const [requestedUnlockId, setRequestedUnlockId] = useState<string | null>(null);
  const discoveryCryptoOptions = useMemo<ClientCryptoOptions>(() => {
    const options: ClientCryptoOptions = {};
    if (cryptoSettings.authenticationEnabled) {
      const password = getActivePassword(cryptoSettings);
      const identity = getActivePrivateKey(cryptoSettings);
      if (password) options.password = password;
      if (identity) options.identityPrivateKeyText = identity;
    }
    const expected = cryptoSettings.skipServerVerification
      ? undefined
      : getActiveVerificationKey(cryptoSettings, "discovery-service");
    if (expected) options.expectedServerPublicKeyText = expected;
    return options;
  }, [cryptoSettings]);
  const browserSecurityOptions = useMemo<ClientCryptoOptions>(() => {
    const options: ClientCryptoOptions = {};
    if (discoveryCryptoOptions.password) {
      options.password = discoveryCryptoOptions.password;
    }
    if (discoveryCryptoOptions.identityPrivateKeyText) {
      options.identityPrivateKeyText = discoveryCryptoOptions.identityPrivateKeyText;
    }
    const expected = cryptoSettings.skipServerVerification
      ? undefined
      : getActiveVerificationKey(cryptoSettings, "client-server");
    if (expected) options.expectedServerPublicKeyText = expected;
    return options;
  }, [cryptoSettings, discoveryCryptoOptions]);
  const discoveryApplicationEncryption = cryptoSettings.customEncryption ?? undefined;
  const [stunUrls, setStunUrls] = useUrlOption(
    "stunUrls",
    "stun_servers",
    "stun:stun.ascii-chat.com:3478,stun:stun.l.google.com:19302",
  );
  const [turnUrls, setTurnUrls] = useUrlOption(
    "turnUrls",
    "turn_servers",
    "turn:turn.ascii-chat.com:3478",
  );
  const [webcamDisabledByUser, setWebcamDisabledByUser] = useState(false);
  const [displayInput, setDisplayInput] = useState(false);
  const displayInputRef = useRef(displayInput);
  useEffect(() => {
    displayInputRef.current = displayInput;
  }, [displayInput]);
  const [deviceSetupOpen, setDeviceSetupOpen] = useState(() => readUrlValue("devices", false));
  const [rendererReady, setRendererReady] = useState(false);
  const [rendererError, setRendererError] = useState("");
  const [rendererRequested, setRendererRequested] = useState(requestedConnection);
  const pendingConnectRef = useRef(requestedConnection);
  const discoveryJoinGenerationRef = useRef(0);
  useEffect(() => {
    // The discovery join form does not need the Emscripten renderer. Loading a
    // pthread runtime while the user is still editing connection details can
    // monopolize the browser main thread before a session even exists.
    if (!rendererRequested) return;
    let active = true;
    // The client build exports the same terminal-renderer functions used by
    // AsciiRenderer. Share that initialized pthread runtime with the renderer
    // instead of creating a second WASM module and worker pool on this page.
    const initializeRenderer = initClientWasm().then(() => {
      const module = getClientWasmModule();
      if (!module) throw new Error("Client WASM module did not initialize");
      adoptMirrorWasmModule(module as unknown as MirrorModule);
    });
    void initializeRenderer
      .then(() => {
        if (active) setRendererReady(true);
      })
      .catch((error) => {
        if (active) setRendererError(String(error));
      });
    return () => {
      active = false;
    };
  }, [rendererRequested]);
  const [connecting, setConnecting] = useState(requestedConnection);
  const settingsRef = useRef<AsciiChatSettingsState>(DEFAULT_SETTINGS);
  const audioStreamStartedRef = useRef(false);
  const captions = useCaptions("client");
  const mediaAudio = useMediaAudio(() => ({
    onError: (error) => {
      setError(error.message);
    },
    onMicrophoneSamples: (samples) => {
      const current = settingsRef.current;
      if (
        current.animationEnabled
        && (current.animation === "waveform" || current.animation === "fft")
      ) {
        submitAudioVisualizationSamples(samples, "microphone");
        submitAudioVisualizationSamples(samples, "media");
      }
    },
    onPlaybackSamples: (samples) => {
      const current = settingsRef.current;
      if (
        !displayInputRef.current
        && current.animationEnabled
        && (current.animation === "waveform" || current.animation === "fft")
      ) {
        submitAudioVisualizationSamples(samples);
      }
    },
    onAudioData: (payload) => {
      if (
        !audioStreamStartedRef.current
        || clientRef.current?.getState() !== ConnectionState.CONNECTED
      ) {
        return;
      }
      try {
        clientRef.current?.sendPacket(PacketType.AUDIO_OPUS_BATCH, payload);
      } catch (error) {
        console.error("Audio send failed", error);
      }
    },
  }));
  const {
    audioRef,
    audioEnabled,
    setAudioEnabled,
    micEnabled,
    micEnabledRef,
    audioLevels,
    ensureAudio,
    closeAudio,
  } = mediaAudio;
  const [recoveringConnection, setRecoveringConnection] = useState(false);
  const frameQueueRef = useRef<AsciiFrame[]>([]);
  const latestFrameRef = useRef<AsciiFrame | null>(null);
  const presentedFrameRef = useRef<AsciiFrame | null>(null);
  const previousConnectionState = useRef(ConnectionState.DISCONNECTED);
  const onConnectionStateChange = useCallback(
    (state: ConnectionState) => {
      const previous = previousConnectionState.current;
      previousConnectionState.current = state;
      if (
        state === ConnectionState.ERROR
        || (previous === ConnectionState.CONNECTED && state === ConnectionState.CONNECTING)
      ) {
        setRecoveringConnection(true);
        frameQueueRef.current.length = 0;
        latestFrameRef.current = null;
        presentedFrameRef.current = null;
      }
      if (state !== ConnectionState.CONNECTED) {
        audioStreamStartedRef.current = false;
        audioRef.current?.stopCapture();
        void audioRef.current?.setDisplayStream(null);
      }
    },
    [audioRef],
  );

  const discovery = useMemo<DiscoveryOptions | undefined>(
    () =>
      discoveryMode
        ? {
          createSession: creatingSession,
          onCreated: (name: string) => {
            setSessionName(name);
            setCreatedSession(name);
            setCreatingSession(false);
            if (callMode) {
              const request = new AbortController();
              ringRequest.current = request;
              void fetch("https://3pee.egret-sunfish.ts.net:8443/ring", {
                method: "POST",
                body: name,
                signal: request.signal,
              }).then((response) => {
                if (!response.ok) throw new Error("Couldn't ring Zach. Please try again.");
              }).catch(() => {
                if (!request.signal.aborted) setCallNotificationFailed(true);
              });
            }
          },
          ...(callMode ? { onPeerChange: setCallAnswered } : {}),
          sessionName: sessionName.trim(),
          password: sessionPassword,
          signalingUrl: callMode ? CALL_ACDS : signalingUrl,
          allowDirectWithoutRelay: callMode || signalingUrl === TAILNET_CALL_ACDS,
          ...(discoveryApplicationEncryption === undefined
            ? {}
            : { applicationEncryption: discoveryApplicationEncryption }),
          cryptoOptions: browserSecurityOptions,
          signalingCryptoOptions: discoveryCryptoOptions,
          iceTransportPolicy: connectionRoute,
          turnUsername,
          turnCredential,
          stunServers: stunUrls
            .split(",")
            .map((url) => url.trim())
            .filter(Boolean),
          turnServers: turnUrls
            .split(",")
            .map((url) => url.trim())
            .filter(Boolean),
        }
        : undefined,
    [
      discoveryMode,
      callMode,
      creatingSession,
      sessionName,
      setSessionName,
      sessionPassword,
      signalingUrl,
      discoveryApplicationEncryption,
      discoveryCryptoOptions,
      browserSecurityOptions,
      stunUrls,
      turnUrls,
      connectionRoute,
      turnUsername,
      turnCredential,
    ],
  );
  const onAudioPacket = useCallback(
    (type: number, payload: Uint8Array) => {
      try {
        audioRef.current?.playPacket(type, payload);
      } catch (error) {
        console.error("Audio playback failed", error);
      }
    },
    [audioRef],
  );
  const rendererRef = useRef<AsciiRendererHandle>(null);
  const videoRef = useRef<HTMLVideoElement>(null);
  const canvasRef = useRef<HTMLCanvasElement>(null);
  const lastFrameTimeRef = useRef<number>(0);
  const frameIntervalRef = useRef<number>(1000 / 60); // 60 FPS
  const frameCountRef = useRef<number>(0);
  const receivedFrameCountRef = useRef<number>(0);
  const frameReceiptTimesRef = useRef<number[]>([]);

  const [serverUrl, setServerUrl] = useUrlOption(
    "serverUrl",
    "serverUrl",
    params.get("testServerUrl") || "https://localhost:27224/acip",
    false,
    true,
  );
  const [fallbackWebSocketUrl, setFallbackWebSocketUrl] = useUrlOption(
    "fallbackWebSocketUrl",
    "fallbackWebSocketUrl",
    "",
    false,
    true,
  );
  const connectionCryptoTarget: VerificationKeyTarget = discoveryMode
    ? "discovery-service"
    : "client-server";
  const connectionCryptoOptions = useMemo<ClientCryptoOptions>(() => {
    const options: ClientCryptoOptions = {};
    if (cryptoSettings.authenticationEnabled) {
      const password = getActivePassword(cryptoSettings);
      const identity = getActivePrivateKey(cryptoSettings);
      if (password) options.password = password;
      if (identity) options.identityPrivateKeyText = identity;
    }
    const expected = cryptoSettings.skipServerVerification
      ? undefined
      : getActiveVerificationKey(cryptoSettings, connectionCryptoTarget);
    if (expected) options.expectedServerPublicKeyText = expected;
    return options;
  }, [cryptoSettings, connectionCryptoTarget]);
  const applicationEncryption = cryptoSettings.customEncryption ?? undefined;
  const [showSettings, setShowSettings] = useUrlState("settings", false);
  const [requestedFit, setContentFit] = useUrlState("fit", "contain");
  const contentFit = requestedFit === "cover" ? "cover" : "contain";
  const connectionSettingsId = useId();
  const hostInfoId = useId();
  const [hostInfoOpen, setHostInfoOpen] = useState(false);
  const hostTimer = useRef<number | undefined>(undefined);
  const resetHostTimer = useCallback(() => {
    window.clearTimeout(hostTimer.current);
    hostTimer.current = window.setTimeout(() => setHostInfoOpen(false), 30_000);
  }, []);
  useEffect(() => {
    setHostInfoOpen(Boolean(createdSession));
  }, [createdSession]);
  useEffect(() => {
    if (createdSession && hostInfoOpen) resetHostTimer();
    return () => window.clearTimeout(hostTimer.current);
  }, [createdSession, hostInfoOpen, resetHostTimer]);
  const [connectionSettingsOpen, setConnectionSettingsOpen] = useUrlState(
    "connectionSettings",
    false,
  );
  const [terminalDimensions, setTerminalDimensions] = useState({
    cols: 0,
    rows: 0,
  });
  const terminalDimensionsRef = useRef(terminalDimensions);
  useEffect(() => {
    terminalDimensionsRef.current = terminalDimensions;
  }, [terminalDimensions]);
  const [fps, setFps] = useState<number | undefined>(0);

  // Settings state (must be declared before hooks that use it)
  // Discovery shares the native server cadence and targets display refresh.
  const [settings, setSettings, receiveSettings] = useRenderSettings();
  const [captureFps, setCaptureFps] = useUrlState("captureFps", 60);
  const cameraSettings = useMemo(
    () => ({
      ...settings,
      targetFps: captureFps,
    }),
    [settings, captureFps],
  );
  const setCameraSettings = useCallback(
    (next: AsciiChatSettingsState) => setCaptureFps(next.targetFps),
    [setCaptureFps],
  );
  const cameraFrameInterval = useRef(1000 / 60);
  const cameraLastFrameTime = useRef(0);
  useAutoGridSize(setSettings);

  useEffect(() => {
    settingsRef.current = settings;
  }, [settings]);

  // Render loop for displaying received frames at target FPS (decoupled from network arrival rate)

  const renderLoopStartTimeRef = useRef<number>(0);

  const frameHashesRef = useRef<Record<string, number>>({});
  const onFrameAvailableRef = useRef<(() => void) | null>(null);

  // Simple hash function for frame content
  const hashFrame = (content: string): string => {
    let hash = 2_166_136_261;
    for (let i = 0; i < content.length; i++) {
      hash = Math.imul(hash ^ content.charCodeAt(i), 16_777_619);
    }
    return (hash >>> 0).toString(36);
  };

  const diagnosticFrameCountRef = useRef(0);
  const cumulativeUniqueFramesRef = useRef(0);
  const uniqueReceivedFramesRef = useRef<Record<string, number>>({}); // Track unique frames at reception
  const uniqueReceivedFrameCountRef = useRef(0);
  const changedReceivedFrameCountRef = useRef(0);
  const uniqueReceivedFrameOrderRef = useRef<string[]>([]);

  // Use client connection hook
  const {
    clientRef,
    status,
    renderSettingsStatus,
    sendRenderSettings,
    connectionState,
    error,
    setError,
    connectToServer,
    handleDisconnect,
  } = useClientConnection({
    onFrameAvailableRef,
    autoConnect: false,
    ...(applicationEncryption === undefined ? {} : { applicationEncryption }),
    cryptoOptions: connectionCryptoOptions,
    ...(discovery ? { discovery } : {}),
    onAudioPacket,
    onConnectionStateChange,
    serverUrl,
    ...(fallbackWebSocketUrl ? { fallbackWebSocketUrl } : {}),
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
    onWasmInitialized: () => {
      // WASM initialized callback
    },
  });

  const uiReconnect = useMemo<SessionReconnectView | undefined>(() => {
    const failed = connectionState === ConnectionState.ERROR;
    const retrying = recoveringConnection
      && (connectionState === ConnectionState.CONNECTING
        || connectionState === ConnectionState.HANDSHAKE
        || connectionState === ConnectionState.CONNECTED);
    if (!failed && !retrying) return undefined;
    const normalizedUrl = serverUrl.toLowerCase();
    const transport = discoveryMode
      ? "WebRTC / DTLS"
      : normalizedUrl.startsWith("wss://")
      ? "WSS / TLS"
      : normalizedUrl.startsWith("ws://")
      ? "WebSocket"
      : "WebTransport / TLS";
    const encryption = applicationEncryption === false
      ? "DISABLED"
      : applicationEncryption === true
      ? "CUSTOM"
      : "TRANSPORT ONLY";
    return [
      discoveryMode ? signalingUrl : serverUrl,
      failed ? `LOST / ${transport}` : transport,
      encryption,
      connectionState === ConnectionState.CONNECTED
        ? "COMPLETE"
        : connectionState === ConnectionState.HANDSHAKE
        ? "ACTIVE"
        : "WAITING",
      connectionState === ConnectionState.CONNECTED ? "READY" : "WAITING",
      failed ? error || status : "",
      0,
      0,
      0,
      false,
      true,
      failed,
    ];
  }, [
    applicationEncryption,
    connectionState,
    discoveryMode,
    error,
    recoveringConnection,
    serverUrl,
    signalingUrl,
    status,
  ]);

  useEffect(() => {
    const handleMediaDeviceChange = (event: Event) => {
      const change = (event as CustomEvent<MediaDevicePreferencesChange>).detail;
      if (!change) return;

      if (change.changedKeys.includes("microphoneId") && micEnabledRef.current) {
        void audioRef.current
          ?.replaceMicrophone(change.preferences.microphoneId)
          .catch((error: unknown) => setError(String(error)));
      }
      if (change.changedKeys.includes("speakerId")) {
        void audioRef.current
          ?.setSpeakerDevice(change.preferences.speakerId)
          .catch((error: unknown) => setError(String(error)));
      }
    };

    window.addEventListener(MEDIA_DEVICE_PREFERENCES_CHANGED, handleMediaDeviceChange);
    return () => window.removeEventListener(MEDIA_DEVICE_PREFERENCES_CHANGED, handleMediaDeviceChange);
  }, [setError, audioRef, micEnabledRef]);

  useEffect(() => {
    if (connectionState === ConnectionState.CONNECTED) {
      setConnectionRequested(true);
    }
  }, [connectionState, setConnectionRequested]);

  const previousStartupRequest = useRef(requestedConnection);
  useEffect(() => {
    // A query change on an existing page must arm the same renderer-ready
    // startup path as loading a saved connect=true URL.
    if (
      requestedConnection
      && !previousStartupRequest.current
      && connectionState !== ConnectionState.CONNECTED
    ) {
      pendingConnectRef.current = true;
      setRendererRequested(true);
      setConnecting(true);
    } else if (!requestedConnection && previousStartupRequest.current) {
      pendingConnectRef.current = false;
      discoveryJoinGenerationRef.current++;
      setConnecting(false);
    }
    previousStartupRequest.current = requestedConnection;
  }, [requestedConnection, connectionState]);

  // Wait until the renderer reports a settled size before connecting. Discovery
  // sends capabilities as soon as its DataChannel opens, and the direct client
  // also needs the final dimensions before protocol startup.
  useEffect(() => {
    if (!pendingConnectRef.current) return;

    if (rendererError) {
      pendingConnectRef.current = false;
      setError(rendererError);
      setConnecting(false);
      return;
    }
    if (!rendererReady || terminalDimensions.cols <= 0 || terminalDimensions.rows <= 0) {
      return;
    }

    const generation = discoveryJoinGenerationRef.current;
    const settledDimensions = { ...terminalDimensions };
    const joinGeneration = discoveryJoinGenerationRef;
    const timer = window.setTimeout(() => {
      if (!pendingConnectRef.current || generation !== discoveryJoinGenerationRef.current) {
        return;
      }

      pendingConnectRef.current = false;
      void connectToServer()
        .catch(() => {})
        .finally(() => {
          setConnecting(false);
          setCreatingSession(false);
        });
    }, 350);

    return () => {
      window.clearTimeout(timer);
      if (
        terminalDimensions.cols !== settledDimensions.cols
        || terminalDimensions.rows !== settledDimensions.rows
      ) {
        joinGeneration.current++;
      }
    };
  }, [
    connectToServer,
    requestedConnection,
    connectionRequested,
    connecting,
    rendererError,
    rendererReady,
    setError,
    terminalDimensions,
  ]);

  // Update frame interval when target FPS changes

  // Use shared canvas capture hook
  const { captureFrame } = useCanvasCapture(videoRef, canvasRef, cameraSettings);

  // Use webcam stream hook
  const { startWebcam, startVideoStream, stopWebcam, isWebcamRunning, captureLoopFrameCountRef, sendFileFrame } =
    useWebcamStream({
      includeAudio: audioEnabled,
      terminalDimensions,
      clientRef,
      connectionState,
      settings: cameraSettings,
      receiveFps: settings.targetFps,
      captureFrame,
      canvasRef,
      videoRef,
      frameIntervalRef: cameraFrameInterval,
      lastFrameTimeRef: cameraLastFrameTime,
      frameQueueRef,
      setError,
    });
  const fileVideoRef = useRef<HTMLVideoElement>(null);
  const fileCanvasRef = useRef<HTMLCanvasElement>(null);
  const [fileRunning, setFileRunning] = useState(false);
  const ignoreMediaSource = useCallback(() => {}, []);
  const stopCaptureForFile = useCallback(() => {
    stopWebcam();
    setFileRunning(false);
  }, [stopWebcam]);
  const fileMedia = useMirrorFile({
    settings,
    videoRef: fileVideoRef,
    canvasRef: fileCanvasRef,
    stopWebcam: stopCaptureForFile,
    cancelStart: ignoreMediaSource,
    setIsWebcamRunning: setFileRunning,
    setMediaSource: ignoreMediaSource,
    setError,
  });
  const { stop: stopFile, setSuspended: suspendFile } = fileMedia;
  const fileSelected = !!fileMedia.fileName;
  useLayoutEffect(() => {
    cleanupRenderSession();
  }, [rendererReady, fileSelected, fileMedia.fileName, displayInput, isWebcamRunning]);
  const screenRestore = useRef<{ file: boolean; webcam: boolean } | null>(null);
  const screenCapture = useDisplayCapture({
    setError,
    onStart: async (stream, current) => {
      setDisplayInput(true);
      screenRestore.current ??= { file: fileRunning, webcam: isWebcamRunning };
      setWebcamDisabledByUser(true);
      suspendFile(true);
      if (!(await enableAudio(false))) return false;
      if (!current()) return false;
      await audioRef.current?.setDisplayStream(stream);
      if (!current()) {
        await audioRef.current?.setDisplayStream(null);
        return false;
      }
      return startVideoStream(stream);
    },
    onStop: () => {
      void audioRef.current?.setDisplayStream(null);
      setDisplayInput(false);
      stopWebcam();
      const previous = screenRestore.current;
      screenRestore.current = null;
      setWebcamDisabledByUser(!previous?.webcam);
      if (previous?.file) suspendFile(false);
      else if (previous?.webcam) void startVideoStream();
    },
  });
  const { release: releaseDisplay } = screenCapture;
  const releaseScreen = useCallback(() => {
    void audioRef.current?.setDisplayStream(null);
    screenRestore.current = null;
    setDisplayInput(false);
    releaseDisplay();
  }, [releaseDisplay, audioRef]);
  useEffect(() => {
    if (connectionState !== ConnectionState.CONNECTED) releaseScreen();
  }, [connectionState, releaseScreen]);

  const applyWasmSettings = useCallback(
    (next: AsciiChatSettingsState) => applyMirrorWasmSettings(next, fileSelected || displayInput),
    [fileSelected, displayInput],
  );

  const fileCaptureRef = useRef({
    fileMedia,
    sendFileFrame,
    contentFit,
    rendererReady,
  });
  fileCaptureRef.current = {
    fileMedia,
    sendFileFrame,
    contentFit,
    rendererReady,
  };
  useEffect(() => {
    if (!fileRunning || screenCapture.active) return;
    if (connectionState === ConnectionState.CONNECTED) {
      clientRef.current?.sendPacket(PacketType.STREAM_START, buildStreamStartPacket(false));
    }
    const timer = window.setInterval(() => {
      const current = fileCaptureRef.current;
      const frame = current.fileMedia.captureFrame();
      const canvas = fileCanvasRef.current;
      if (!frame || !canvas) return;
      current.sendFileFrame(frame, canvas);
      if (connectionState !== ConnectionState.CONNECTED && current.rendererReady) {
        const ascii = convertFrameToAscii(
          frame.data,
          frame.width,
          frame.height,
          current.contentFit === "cover" ? "cover" : "contain",
        );
        if (ascii) rendererRef.current?.writeFrame(ascii);
      }
    }, 1000 / settings.targetFps);
    return () => window.clearInterval(timer);
  }, [fileRunning, connectionState, clientRef, settings.targetFps, screenCapture.active]);
  const handleDeviceSetupOpenChange = useCallback(
    (open: boolean) => {
      if (open) {
        releaseScreen();
        stopWebcam();
      }
      suspendFile(open);
      setDeviceSetupOpen(open);
    },
    [stopWebcam, suspendFile, releaseScreen],
  );

  useEffect(() => {
    getMirrorModule()?.SessionUiBinding.setAudio(
      Number(audioEnabled || micEnabled || displayInput),
    );
  }, [audioEnabled, micEnabled, displayInput, connectionState, rendererReady]);

  const cameraFps = useCameraFrameRate(
    cameraSettings,
    setCameraSettings,
    isWebcamRunning && !screenCapture.active,
  );
  const displayFps = settings.targetFps > 0 ? settings.targetFps : cameraFps.maximum;
  useEffect(() => {
    frameIntervalRef.current = 1000 / displayFps;
  }, [displayFps]);
  const disconnectMedia = useCallback(
    (event?: { preventDefault(): void }) => {
      // React can reuse this button as Connect before the click's default action.
      event?.preventDefault();
      previousConnectionState.current = ConnectionState.DISCONNECTED;
      ringRequest.current?.abort();
      setCallStarted(0);
      setCallAnswered(false);
      setRecoveringConnection(false);
      setCreatingSession(false);
      setConnectionRequested(false);
      setCreatedSession("");
      setConnecting(false);
      pendingConnectRef.current = false;
      discoveryJoinGenerationRef.current++;
      // Audio callbacks can survive briefly while AudioContext.close() drains.
      // Stop them from sending into a DataChannel that disconnect() just closed.
      audioStreamStartedRef.current = false;
      stopWebcam();
      closeAudio();
      handleDisconnect();
      setFps(0);
      frameQueueRef.current.length = 0;
      latestFrameRef.current = null;
      presentedFrameRef.current = null;
      rendererRef.current?.clear();
      // Retire the raster worker too, so an in-flight frame cannot repaint the canvas.
      if (fileRunning) stopFile();
      setRendererRequested(false);
      setRendererReady(false);
    },
    [stopWebcam, closeAudio, handleDisconnect, setConnectionRequested, fileRunning, stopFile],
  );
  useEffect(() => () => ringRequest.current?.abort(), []);
  useEffect(() => {
    if (!callStarted || callAnswered || error || callNotificationFailed) return;
    const tick = () => {
      const elapsed = Date.now() - callStarted;
      if (elapsed >= CALL_WAIT_MS) {
        setCallTimedOut(true);
        disconnectMedia();
      } else {
        setCallElapsed(Math.floor(elapsed / 1000));
      }
    };
    tick();
    const interval = window.setInterval(tick, 1000);
    return () => window.clearInterval(interval);
  }, [callStarted, callAnswered, error, callNotificationFailed, disconnectMedia]);
  useEffect(() => {
    if (callNotificationFailed && callStarted) disconnectMedia();
  }, [callNotificationFailed, callStarted, disconnectMedia]);
  useEffect(() => {
    if (
      connectionState === ConnectionState.DISCONNECTED
      || connectionState === ConnectionState.ERROR
    ) {
      // AudioWorklet callbacks may already be queued when a discovery peer is
      // replaced. Gate them before stopping capture so they cannot send stale
      // Opus packets on the next DataChannel before its STREAM_START arrives.
      audioStreamStartedRef.current = false;
    }

    if (connectionState === ConnectionState.DISCONNECTED) {
      cleanupRenderSession();
      stopWebcam();
      closeAudio();
    } else if (connectionState === ConnectionState.ERROR) {
      stopWebcam();
      // Keep the user-activated AudioContext alive during automatic discovery
      // reconnects, but stop sending microphone packets until the new server
      // connection has accepted STREAM_START.
      // Otherwise AUDIO_OPUS_BATCH can overtake STREAM_START and the server
      // disconnects the peer for sending audio before enabling the stream.
      if (discovery) audioRef.current?.stopCapture();
      else closeAudio();
    }
  }, [connectionState, stopWebcam, closeAudio, discovery, audioRef]);
  const enableAudio = async (speakers = true) => {
    try {
      const pipeline = ensureAudio();
      const ui = getMirrorModule();
      if (ui) pipeline.setVolume(ui.SessionUiBinding.volume());
      if (speakers) await pipeline.enablePlayback();
      const client = clientRef.current;
      if (!client) throw new Error("Connect before starting the audio stream");
      client.sendPacket(PacketType.STREAM_START, buildStreamStartPacket(true));
      audioStreamStartedRef.current = true;
      if (speakers) setAudioEnabled(true);
      return true;
    } catch (error) {
      setError(String(error));
      return false;
    }
  };
  const toggleMicrophone = () => mediaAudio.toggleMicrophone(() => enableAudio(false));
  const recording = useSessionRecording({
    enabled: connectionState === ConnectionState.CONNECTED,
    rendererRef,
    ensureAudio,
    prepare: () => enableAudio(false),
    fileElement: () => (fileSelected && !displayInput ? fileVideoRef.current : null),
    sourceRevision: `${fileSelected}:${fileMedia.fileName}:${displayInput}`,
  });

  const handleDimensionsChange = useCallback((dims: { cols: number; rows: number }) => {
    frameQueueRef.current = [];
    setTerminalDimensions(dims);
  }, []);

  useEngineSettings(rendererReady, settings, receiveSettings, applyWasmSettings);

  // Send each live rendering update through the shared settings transaction.
  useEffect(() => {
    if (
      connectionState !== ConnectionState.CONNECTED
      || terminalDimensions.cols <= 0
      || terminalDimensions.rows <= 0
      || !clientRef.current
    ) {
      return;
    }
    const timer = setTimeout(() => {
      try {
        sendRenderSettings(renderPreferences(terminalDimensions.cols, terminalDimensions.rows));
      } catch (err) {
        console.error("[Client] Failed to apply rendering settings:", err);
      }
    }, 60);
    return () => clearTimeout(timer);
  }, [clientRef, connectionState, settings, terminalDimensions, sendRenderSettings]);

  // Expose frame count for testing
  useEffect(() => {
    const metrics = {
      lastRenderedFrame: window.__clientFrameMetrics?.lastRenderedFrame ?? "",
      rendered: frameCountRef.current,
      received: receivedFrameCountRef.current,
      changedReceived: changedReceivedFrameCountRef.current,
      queueDepth: frameQueueRef.current.length,
      uniqueRendered: cumulativeUniqueFramesRef.current,
      frameHashes: uniqueReceivedFramesRef.current,
    };
    window.__clientFrameMetrics = metrics;
  });

  // While alone, preview the original capture with Mirror's aspect handling.
  // Once a peer joins, the host compositor owns the shared layout.
  const lastPreviewCapture = useRef(-1);
  const previewHost = !!createdSession && status === "Hosting — waiting for a participant"
    && isWebcamRunning && !fileRunning;
  useEffect(() => {
    if (rendererReady && previewHost) {
      setMirrorWasmDimensions(terminalDimensions.cols, terminalDimensions.rows);
    }
  }, [rendererReady, previewHost, terminalDimensions]);

  const renderFrame = useCallback(
    (_deltaMs: number, networkFrame = false) => {
      // Drain new network frames when they arrive, but keep presenting the most
      // recent complete frame at the selected display cadence. WebSocket frame
      // delivery can be bursty; tying canvas writes directly to packet arrival
      // makes the visible FPS unnecessarily inherit that jitter.
      if (frameQueueRef.current.length > 0) {
        latestFrameRef.current = frameQueueRef.current.pop() ?? null;
        frameQueueRef.current.length = 0;
      }
      const frame = latestFrameRef.current;
      if (rendererRef.current) {
        if (renderLoopStartTimeRef.current === 0) {
          renderLoopStartTimeRef.current = performance.now();
        }

        {
          const activeSettings = settingsRef.current;
          const visualAnimation = activeSettings.animationEnabled
            && (activeSettings.animation === "waveform" || activeSettings.animation === "fft");
          if (visualAnimation === networkFrame) return;
          const dimensions = visualAnimation
            ? terminalDimensionsRef.current
            : frame
            ? { cols: frame.header.width, rows: frame.header.height }
            : null;
          if (!dimensions || dimensions.cols <= 0 || dimensions.rows <= 0) {
            return;
          }

          let frameContent = frame?.ansiString ?? "";
          if (previewHost && !visualAnimation) {
            // Server ticks can outpace capture, particularly on unlimited links.
            if (lastPreviewCapture.current === captureLoopFrameCountRef.current) return;
            lastPreviewCapture.current = captureLoopFrameCountRef.current;
            const image = captureFrame(false);
            if (image) {
              frameContent = convertFrameToAscii(image.data, image.width, image.height, contentFit, videoRef.current)
                ?? "";
            }
          }
          if (visualAnimation) {
            const visualizationSource = micEnabledRef.current ? "microphone" : "media";
            if (syntheticAudio) {
              const samples = new Float32Array(VISUALIZATION_READ_SAMPLES);
              const now = performance.now();
              for (let index = 0; index < samples.length; index++) {
                samples[index] = Math.sin((index / samples.length) * Math.PI * 16 + now / 70) * 0.68
                  + Math.sin((index / samples.length) * Math.PI * 53 + now / 31) * 0.22;
              }
              submitAudioVisualizationSamples(samples, visualizationSource);
            }
            frameContent = renderAudioVisualization(
              dimensions.cols,
              dimensions.rows,
              visualizationSource,
              activeSettings.animation === "fft" ? "fft" : "waveform",
            );
          }
          if (!frameContent) return;
          // The shared UI loop animates overlays independently. Repainting an
          // unchanged network snapshot wastes the next frame's CPU budget.
          if (!visualAnimation && frame === presentedFrameRef.current) return;
          const frameHash = hashFrame(frameContent);
          const drewFrame = rendererRef.current.writeFrame(frameContent, {
            cols: dimensions.cols,
            rows: dimensions.rows,
          });
          if (!drewFrame) {
            return;
          }

          presentedFrameRef.current = visualAnimation ? null : frame;
          if (frame) setRecoveringConnection(false);
          // Track if this is a new unique frame we haven't seen before
          if (!frameHashesRef.current[frameHash]) {
            cumulativeUniqueFramesRef.current++;
          }
          frameHashesRef.current[frameHash] = (frameHashesRef.current[frameHash] || 0) + 1;

          frameCountRef.current++;
          diagnosticFrameCountRef.current++;
          const metrics = window.__clientFrameMetrics;
          if (metrics) {
            metrics.rendered = frameCountRef.current;
            metrics.received = receivedFrameCountRef.current;
            metrics.changedReceived = changedReceivedFrameCountRef.current;
            metrics.uniqueRendered = cumulativeUniqueFramesRef.current;
            metrics.queueDepth = frameQueueRef.current.length;
            metrics.lastRenderedFrame = frameContent;
          }

          // Log render rate every 60 rendered frames (using diagnostic counter)
          if (diagnosticFrameCountRef.current % 60 === 0) {
            renderLoopStartTimeRef.current = performance.now();
            diagnosticFrameCountRef.current = 0;
            frameHashesRef.current = {};
          }
        }
      }
    },
    [syntheticAudio, micEnabledRef, previewHost, captureFrame, contentFit, captureLoopFrameCountRef],
  );

  useEffect(() => {
    const scheduler = new FramePresentationScheduler(
      () => frameIntervalRef.current,
      () => renderFrame(0, true),
    );
    onFrameAvailableRef.current = () => scheduler.request();
    if (frameQueueRef.current.length) scheduler.request();
    return () => {
      onFrameAvailableRef.current = null;
      scheduler.close();
    };
  }, [renderFrame]);

  const { startRenderLoop } = useRenderLoop(renderFrame, frameIntervalRef, lastFrameTimeRef);

  // Cleanup on unmount
  useEffect(() => {
    return () => {
      console.log("[Client] Component unmounting");
      stopWebcam();
      if (clientRef.current) {
        clientRef.current.disconnect();
        clientRef.current = null;
      }
      resetAdoptedMirrorWasmModule();
      cleanupClientWasm();
    };
    // Note: stopWebcam is NOT in deps array to avoid circular dependency issues
    // oxlint-disable-next-line react-hooks/exhaustive-deps
  }, []);

  // Auto-start webcam once connected
  // Start render loop when connected (independent of webcam)
  useEffect(() => {
    if (connectionState === ConnectionState.CONNECTED) {
      console.log("[Client] Connected, starting render loop for server frames...");
      startRenderLoop();
    }
    // Note: startRenderLoop is NOT in deps array to avoid circular dependency issues
    // oxlint-disable-next-line react-hooks/exhaustive-deps
  }, [connectionState]);

  useEffect(() => {
    if (
      !discovery
      || (!audioEnabled && !micEnabled)
      || connectionState !== ConnectionState.CONNECTED
    ) {
      return;
    }
    try {
      const client = clientRef.current;
      if (!client) return;
      client.sendPacket(PacketType.STREAM_START, buildStreamStartPacket(true));
      audioStreamStartedRef.current = true;
      if (micEnabled) {
        void audioRef.current?.startCapture().catch((error) => {
          console.error("[Client] Could not resume microphone after reconnect:", error);
        });
      }
    } catch (error) {
      console.warn("[Client] Could not resume audio stream after reconnect:", error);
    }
  }, [audioEnabled, connectionState, discovery, clientRef, micEnabled, audioRef]);

  const audioVisualization = !!settings.animationEnabled
    && (settings.animation === "waveform" || settings.animation === "fft");
  const webcamAutoStartedRef = useRef(false);
  useEffect(() => {
    if (connectionState !== ConnectionState.CONNECTED) {
      webcamAutoStartedRef.current = false;
      setWebcamDisabledByUser(false);
      return;
    }
    if (fileSelected || screenCapture.active || screenCapture.selecting) return;
    if (deviceSetupOpen) {
      webcamAutoStartedRef.current = false;
      return;
    }
    if (audioVisualization && !screenCapture.active) {
      if (webcamAutoStartedRef.current || isWebcamRunning) stopWebcam();
      webcamAutoStartedRef.current = false;
      return;
    }
    if (!webcamDisabledByUser && !webcamAutoStartedRef.current) {
      webcamAutoStartedRef.current = true;
      console.log("[Client] Connected and ready, auto-starting webcam...");
      void startWebcam();
    }
  }, [
    connectionState,
    isWebcamRunning,
    startWebcam,
    stopWebcam,
    webcamDisabledByUser,
    audioVisualization,
    deviceSetupOpen,
    fileSelected,
    screenCapture.active,
    screenCapture.selecting,
  ]);

  const disableWebcam = useCallback(() => {
    releaseScreen();
    setWebcamDisabledByUser(true);
    stopWebcam();
  }, [stopWebcam, releaseScreen]);

  const enableWebcam = useCallback(() => {
    releaseScreen();
    stopFile();
    setWebcamDisabledByUser(false);
    if (!audioVisualization) void startWebcam();
  }, [startWebcam, audioVisualization, stopFile, releaseScreen]);

  const getStatusDotColor = () => {
    switch (connectionState) {
      case ConnectionState.CONNECTED:
        return "bg-terminal-2";
      case ConnectionState.CONNECTING:
      case ConnectionState.HANDSHAKE:
        return "bg-terminal-3";
      case ConnectionState.ERROR:
        return "bg-terminal-1";
      default:
        return "bg-terminal-8";
    }
  };

  const createSession = () => {
    if (callMode) {
      setCallElapsed(0);
      setCallTimedOut(false);
      setCallNotificationFailed(false);
      setCallStarted(Date.now());
    }
    setCreatingSession(true);
    setCreatedSession("");
    setError("");
    pendingConnectRef.current = true;
    discoveryJoinGenerationRef.current++;
    setRendererRequested(true);
    setConnecting(true);
  };

  const settingsDisabled = creatingSession
    || connecting
    || connectionState === ConnectionState.CONNECTING
    || connectionState === ConnectionState.HANDSHAKE
    || connectionState === ConnectionState.CONNECTED;
  const savedKeyDetails = useKeyDetails(
    cryptoSettings,
    cryptoSettings.customEncryption !== false,
    false,
  );
  const activeKey = cryptoSettings.authenticationEnabled
    ? cryptoSettings.privateKeys.find((key) => key.id === cryptoSettings.activePrivateKeyId)
    : undefined;
  const activeKeyUnlocked = activeKey && unlockedKeys.has(activeKey.contents.trim());
  const activeIdentity = activeKey
    && (!activeKey.protectedOpenPgp || activeKeyUnlocked)
    && savedKeyDetails.privateKeys[activeKey.id];
  const verificationId = cryptoSettings.activeVerificationKeyIds[connectionCryptoTarget];
  const activeVerification = verificationId
    && !cryptoSettings.skipServerVerification
    && savedKeyDetails.publicKeys[verificationId];
  const headerKeys = cryptoSettings.customEncryption === false
    ? []
    : [
      { label: "Identity", details: activeIdentity },
      { label: discoveryMode ? "Discovery" : "Server", details: activeVerification },
    ];
  const cryptoButton = (
    <button
      type="button"
      disabled={settingsDisabled}
      onClick={() => setSecurityModalOpen(true)}
      className="border-0 bg-terminal-8 text-terminal-fg enabled:cursor-pointer enabled:hover:bg-terminal-7 rounded px-3 py-2 disabled:cursor-not-allowed disabled:opacity-50"
    >
      Crypto
    </button>
  );
  const cryptoKeySummary = (activeKey?.protectedOpenPgp
    || headerKeys.some(({ details }) => details)) && (
    <div className="crypto-header-control" role="group" aria-label="Configured crypto keys">
      {headerKeys.map(
        ({ label, details }) =>
          details && (
            <Tooltip
              key={label}
              text={details.fingerprint}
              inline
              showOnFocus
              monospace
              className="crypto-header-key"
            >
              <button
                type="button"
                aria-disabled={settingsDisabled}
                aria-label={`${label} key ${details.fingerprint}${details.comment ? `, ${details.comment}` : ""}`}
                onClick={() => {
                  if (!settingsDisabled) {
                    setSecurityModalOpen(true);
                  }
                }}
              >
                <span>{label}</span>
                <code>{shortFingerprint(details.fingerprint)}</code>
                {details.comment && (
                  <span className="crypto-header-comment" dir="auto">
                    {details.comment}
                  </span>
                )}
              </button>
            </Tooltip>
          ),
      )}
      {activeKey?.protectedOpenPgp && (
        <div className="crypto-header-lock">
          {!activeIdentity && <span>{activeKey.name}</span>}
          <button
            type="button"
            className="crypto-row-button"
            aria-label={`${activeKeyUnlocked ? "Lock" : "Unlock"} active key: ${activeKey.name}`}
            disabled={settingsDisabled}
            onClick={() => {
              if (activeKeyUnlocked) {
                forgetUnlockedBrowserKey(activeKey.contents);
              } else {
                setRequestedUnlockId(activeKey.id);
                setSecurityModalOpen(true);
              }
            }}
          >
            {activeKeyUnlocked ? "Lock key" : "Unlock key"}
          </button>
        </div>
      )}
    </div>
  );
  const connectionInProgress = connectionState === ConnectionState.CONNECTING
    || connectionState === ConnectionState.HANDSHAKE;
  const callError = callTimedOut
    ? "No answer after an hour. Try calling again."
    : callNotificationFailed
    ? "Couldn't ring Zach. Try calling again."
    : error;
  const callPhase = callError ? "error" : callAnswered ? "answered" : callStarted ? "waiting" : "idle";
  const callClock = `${String(Math.floor(callElapsed / 60)).padStart(2, "0")}:${
    String(callElapsed % 60).padStart(2, "0")
  }`;
  const disabledSettingsHelp = settingsDisabled ? LOCKED_SETTINGS_HELP : undefined;
  const {
    enabled: captionsEnabled,
    push: pushCaptionAudio,
    restart: restartCaptions,
    fail: failCaptions,
  } = captions;
  useEffect(() => {
    if (!captionsEnabled || connectionState !== ConnectionState.CONNECTED) return;
    const pipeline = ensureAudio();
    let active = true;
    void pipeline
      .setRemoteCaptionTap(pushCaptionAudio)
      .then(() => {
        if (!active || audioStreamStartedRef.current) return;
        const client = clientRef.current;
        if (!client) throw new Error("Connect before enabling live captions");
        client.sendPacket(PacketType.STREAM_START, buildStreamStartPacket(true));
        audioStreamStartedRef.current = true;
      })
      .catch((error: unknown) => {
        if (active) failCaptions(error instanceof Error ? error.message : String(error));
      });
    return () => {
      active = false;
      void pipeline.setRemoteCaptionTap(null);
      restartCaptions();
    };
  }, [
    captionsEnabled,
    connectionState,
    ensureAudio,
    pushCaptionAudio,
    restartCaptions,
    failCaptions,
    clientRef,
  ]);
  const audioControls = connectionState === ConnectionState.CONNECTED
    ? (
      <>
        {!screenCapture.active && (
          <button
            onClick={isWebcamRunning ? disableWebcam : enableWebcam}
            className={`border rounded px-3 py-1 cursor-pointer text-white ${
              isWebcamRunning
                ? "border-red-700 bg-red-700 hover:bg-red-800"
                : "border-green-700 bg-green-700 hover:bg-green-800"
            }`}
          >
            {isWebcamRunning ? "Disable webcam" : "Enable webcam"}
          </button>
        )}
        <MediaAudioControls
          speakers={audioEnabled}
          microphone={micEnabled}
          onSpeakers={() => {
            if (audioEnabled) {
              audioRef.current?.disablePlayback();
              setAudioEnabled(false);
            } else void enableAudio();
          }}
          onMicrophone={() => void toggleMicrophone()}
          levels={audioLevels}
        />
      </>
    )
    : undefined;

  return (
    <>
      <AsciiChatWebHead
        title={`${discoveryMode ? "Discovery" : "Client"} - ascii-chat Web Client`}
        description="Connect to an ascii-chat server. Real-time encrypted video chat rendered as ASCII art in your browser."
        url={`${SITES.WEB}/client`}
      />
      <video ref={fileVideoRef} playsInline style={{ display: "none" }} />
      <canvas ref={fileCanvasRef} style={{ display: "none" }} />
      <PageLayout
        captions={
          <CaptionControls
            {...captions}
            available={connectionState === ConnectionState.CONNECTED}
          />
        }
        loading={rendererRequested && !rendererReady}
        loadingError={rendererError}
        videoRef={videoRef}
        canvasRef={canvasRef}
        header={
          <ModeHeader
            showSettings={showSettings}
            onDeviceSetupOpenChange={handleDeviceSetupOpenChange}
            settingsPanel={
              <>
                {renderSettingsStatus && (
                  <p role="status" className="px-4 py-2 text-sm">
                    {renderSettingsStatus}
                  </p>
                )}
                <BinarySettings
                  cameraFps={cameraFps}
                  captions={captions}
                  separateCameraFps
                  mode={AsciiChatMode.CLIENT}
                  contentFit={contentFit}
                  onContentFitChange={setContentFit}
                />
              </>
            }
            connectionPanel={callMode
              ? undefined
              : discoveryMode
              ? (
                <div className="flex flex-col">
                  <form
                    className={`flex flex-wrap gap-3 items-end ${settingsDisabled ? "settings-locked" : ""}`}
                    onSubmit={(event) => {
                      event.preventDefault();
                      setConnectionRequested(true);
                      pendingConnectRef.current = true;
                      discoveryJoinGenerationRef.current++;
                      setRendererRequested(true);
                      setConnecting(true);
                    }}
                  >
                    <label className="flex flex-col gap-1 w-56 max-w-full min-w-0">
                      <HelpLabel
                        label="Discovery service URL"
                        text="Use a ws:// or wss:// WebSocket URL reachable from your browser. Include :port when the service uses a non-default port, for example ws://localhost:29327. HTTPS pages should use wss://."
                      />
                      <Tooltip text={disabledSettingsHelp} className="block">
                        <input
                          aria-label="Discovery service URL"
                          disabled={settingsDisabled}
                          value={signalingUrl}
                          onChange={(event) => setSignalingUrl(event.target.value)}
                          className="bg-terminal-bg border border-terminal-8 rounded px-3 py-2 w-full"
                        />
                      </Tooltip>
                    </label>
                    <label className="flex flex-col gap-1 w-56 max-w-full min-w-0">
                      <HelpLabel
                        label="Session name"
                        text="Join with the host's generated name, e.g. swift-river-mountain. Create session generates a name to share. Transport selection is Auto: prefer the advertised QUIC endpoint when supported, otherwise use WebRTC."
                      />
                      <Tooltip text={disabledSettingsHelp} className="block">
                        <input
                          aria-label="Session name"
                          disabled={settingsDisabled}
                          required
                          maxLength={47}
                          value={sessionName}
                          onChange={(event) => setSessionName(event.target.value)}
                          className="bg-terminal-bg border border-terminal-8 rounded px-3 py-2 w-full"
                          placeholder={sessionNamePlaceholder}
                        />
                      </Tooltip>
                    </label>
                    <label className="flex flex-col gap-1 w-56 max-w-full min-w-0">
                      <HelpLabel label="Session password" text="Leave blank for no password." />
                      <Tooltip text={disabledSettingsHelp} className="block">
                        <input
                          aria-label="Session password"
                          disabled={settingsDisabled}
                          type="password"
                          value={sessionPassword}
                          onChange={(event) => setSessionPassword(event.target.value)}
                          className="bg-terminal-bg border border-terminal-8 rounded px-3 py-2 w-full"
                          autoComplete="off"
                        />
                      </Tooltip>
                    </label>
                    {cryptoButton}
                    <button
                      type="submit"
                      disabled={settingsDisabled}
                      className="border border-green-700 bg-green-700 text-white enabled:cursor-pointer enabled:hover:bg-green-800 enabled:hover:border-green-800 rounded px-3 py-2 disabled:cursor-not-allowed disabled:opacity-50"
                    >
                      Join session
                    </button>
                    <button
                      type="button"
                      disabled={settingsDisabled}
                      onClick={createSession}
                      className="border border-blue-600 bg-blue-600 text-white enabled:cursor-pointer enabled:hover:bg-blue-700 enabled:hover:border-blue-700 rounded px-3 py-2 disabled:cursor-not-allowed disabled:opacity-50"
                    >
                      {creatingSession ? "Creating session..." : "Create session"}
                    </button>
                    {(creatingSession
                      || connecting
                      || connectionState === ConnectionState.CONNECTED) && (
                      <button
                        type="button"
                        onClick={disconnectMedia}
                        className="border border-red-700 bg-red-700 text-white cursor-pointer hover:bg-red-800 hover:border-red-800 rounded px-3 py-2"
                      >
                        {creatingSession || connecting ? "Cancel" : "Disconnect"}
                      </button>
                    )}
                    <div className="w-full min-w-0">
                      <div className="flex flex-wrap items-center gap-x-4 gap-y-2">
                        <button
                          type="button"
                          aria-expanded={connectionSettingsOpen}
                          aria-controls={connectionSettingsId}
                          onClick={() => setConnectionSettingsOpen((open) => !open)}
                          className="flex items-center gap-2 cursor-pointer"
                        >
                          <PanelChevron open={connectionSettingsOpen} />
                          Connection settings
                        </button>
                        {createdSession && (
                          <button
                            type="button"
                            aria-expanded={hostInfoOpen}
                            aria-controls={hostInfoId}
                            onClick={() => setHostInfoOpen((open) => !open)}
                            className="flex cursor-pointer items-center gap-1 rounded bg-amber-300 px-2 py-1 font-semibold text-amber-950 hover:bg-amber-200"
                          >
                            <PanelChevron open={hostInfoOpen} />
                            Session host info
                          </button>
                        )}
                      </div>
                      <AnimatedPanel open={connectionSettingsOpen} id={connectionSettingsId}>
                        <div className="flex flex-col gap-2 mt-2">
                          <label className="flex flex-col gap-1 w-56 max-w-full">
                            <HelpLabel
                              label="Connection route"
                              text="Automatic allows direct connections or a TURN relay. Relay only requires a TURN relay and skips direct connections."
                            />
                            <Tooltip text={disabledSettingsHelp} className="block">
                              <select
                                aria-label="Connection route"
                                value={connectionRoute}
                                disabled={settingsDisabled}
                                onChange={(event) => setConnectionRoute(event.target.value as "all" | "relay")}
                                className="bg-terminal-bg border border-terminal-8 rounded px-3 py-2"
                              >
                                <option value="all">Automatic</option>
                                <option value="relay">Relay only</option>
                              </select>
                            </Tooltip>
                          </label>
                          <label>
                            <HelpLabel
                              label="STUN URLs"
                              text="Enter one or more comma-separated STUN URLs, each starting with stun: or stuns:. Example: stun:stun.example.com:3478."
                            />
                            <Tooltip text={disabledSettingsHelp} className="block">
                              <input
                                aria-label="STUN URLs"
                                disabled={settingsDisabled}
                                value={stunUrls}
                                onChange={(event) => setStunUrls(event.target.value)}
                                className="bg-terminal-bg border border-terminal-8 rounded px-2 py-1 w-full"
                              />
                            </Tooltip>
                          </label>
                          <label>
                            <HelpLabel
                              label="TURN URLs"
                              text="Enter one or more comma-separated TURN URLs, each starting with turn: or turns:. TURN uses the manual credentials below, or credentials from the discovery service."
                            />
                            <Tooltip text={disabledSettingsHelp} className="block">
                              <input
                                aria-label="TURN URLs"
                                disabled={settingsDisabled}
                                value={turnUrls}
                                onChange={(event) => setTurnUrls(event.target.value)}
                                className="bg-terminal-bg border border-terminal-8 rounded px-2 py-1 w-full"
                              />
                            </Tooltip>
                          </label>
                          <fieldset disabled={settingsDisabled}>
                            <div className="flex flex-wrap gap-3 mt-2">
                              <label className="flex flex-col gap-1 w-56 max-w-full min-w-0">
                                <HelpLabel
                                  label="TURN username"
                                  text="Leave both TURN fields blank to use the credentials provided by the discovery service."
                                />
                                <Tooltip text={disabledSettingsHelp} className="block">
                                  <input
                                    aria-label="TURN username"
                                    disabled={settingsDisabled}
                                    value={turnUsername}
                                    maxLength={127}
                                    required={!!turnCredential}
                                    onChange={(event) => setTurnUsername(event.target.value)}
                                    autoComplete="off"
                                    className="bg-terminal-bg border border-terminal-8 rounded px-3 py-2 w-full"
                                  />
                                </Tooltip>
                              </label>
                              <label className="flex flex-col gap-1 w-56 max-w-full min-w-0">
                                <HelpLabel
                                  label="TURN password"
                                  text="Leave both TURN fields blank to use the credentials provided by the discovery service."
                                />
                                <Tooltip text={disabledSettingsHelp} className="block">
                                  <input
                                    aria-label="TURN password"
                                    disabled={settingsDisabled}
                                    type="password"
                                    value={turnCredential}
                                    maxLength={127}
                                    required={!!turnUsername}
                                    onChange={(event) => setTurnCredential(event.target.value)}
                                    autoComplete="off"
                                    className="bg-terminal-bg border border-terminal-8 rounded px-3 py-2 w-full"
                                  />
                                </Tooltip>
                              </label>
                            </div>
                          </fieldset>
                        </div>
                      </AnimatedPanel>
                    </div>
                    {error && (
                      <p
                        role="alert"
                        title={error}
                        className="w-full rounded border-2 border-red-500 bg-red-950 px-4 py-3 text-lg font-bold text-red-100"
                      >
                        {error}
                      </p>
                    )}
                  </form>
                  {cryptoKeySummary}
                  {createdSession && (
                    <AnimatedPanel open={hostInfoOpen} id={hostInfoId}>
                      <div
                        onPointerMove={resetHostTimer}
                        onPointerDown={resetHostTimer}
                        onKeyDown={resetHostTimer}
                        onFocus={resetHostTimer}
                        onClick={resetHostTimer}
                      >
                        <SessionInvite
                          sessionName={createdSession}
                          signalingUrl={signalingUrl}
                          sessionPassword={sessionPassword}
                        />
                      </div>
                    </AnimatedPanel>
                  )}
                </div>
              )
              : (
                <div className="flex flex-col">
                  <form
                    className={`flex flex-wrap gap-3 items-end ${settingsDisabled ? "settings-locked" : ""}`}
                    onSubmit={(event) => {
                      event.preventDefault();
                      setConnectionRequested(true);
                      pendingConnectRef.current = true;
                      discoveryJoinGenerationRef.current++;
                      setRendererRequested(true);
                      setConnecting(true);
                    }}
                  >
                    <label className="flex flex-col gap-1 w-80 max-w-full min-w-0">
                      <HelpLabel
                        label="Server URL"
                        text={`The URL chooses the transport: quic://chat.example:${service.acipPort} uses QUIC (WebTransport); wss://chat.example:${service.serverWebSocketPort} uses secure WebSocket; ws://localhost:${service.serverWebSocketPort} uses WebSocket on an HTTP development page. quic:// defaults to port ${service.acipPort} and ${service.webTransportPath}. HTTPS selects Auto: prefer QUIC, with the configured WSS endpoint as fallback when WebTransport is unavailable. Certificate and authentication failures stop the connection. Discovery uses advertised endpoints automatically.`}
                      />
                      <Tooltip text={disabledSettingsHelp} className="block">
                        <input
                          aria-label="Server URL"
                          disabled={settingsDisabled}
                          value={serverUrl}
                          onChange={(event) => setServerUrl(event.target.value)}
                          placeholder="quic://chat.example:27224"
                          className="bg-terminal-bg border border-terminal-8 rounded px-3 py-2 w-full font-mono"
                        />
                      </Tooltip>
                    </label>
                    {serverUrl.startsWith("https://") && (
                      <label className="flex flex-col gap-1 w-80 max-w-full min-w-0">
                        WSS fallback URL (optional; requires a pinned server key)
                        <Tooltip text={disabledSettingsHelp} className="block">
                          <input
                            aria-label="WSS fallback URL"
                            disabled={settingsDisabled}
                            value={fallbackWebSocketUrl}
                            onChange={(event) => setFallbackWebSocketUrl(event.target.value)}
                            placeholder={`wss://example.com:${service.serverWebSocketPort}`}
                            className="bg-terminal-bg border border-terminal-8 rounded px-3 py-2 w-full font-mono"
                          />
                        </Tooltip>
                      </label>
                    )}
                    <label className="flex flex-col gap-1 w-56 max-w-full min-w-0">
                      <HelpLabel
                        label="Crypto password"
                        text="Leave blank for no password. If the server requires a password, enter the same password here."
                      />
                      <Tooltip text={disabledSettingsHelp} className="block">
                        <input
                          aria-label="Crypto password"
                          type="password"
                          autoComplete="current-password"
                          minLength={8}
                          maxLength={255}
                          disabled={settingsDisabled}
                          value={cryptoSettings.password}
                          onChange={(event) => {
                            const next = {
                              ...cryptoSettings,
                              password: event.target.value,
                              authenticationEnabled: true,
                            };
                            saveCryptoSettings(next);
                            setCryptoSettings(next);
                          }}
                          placeholder="Server --password"
                          className="bg-terminal-bg border border-terminal-8 rounded px-3 py-2 w-full font-mono"
                        />
                      </Tooltip>
                    </label>
                    {cryptoButton}
                    {connectionState === ConnectionState.CONNECTED
                      ? (
                        <button
                          type="button"
                          onClick={disconnectMedia}
                          className="border border-red-700 bg-red-700 text-white cursor-pointer hover:bg-red-800 hover:border-red-800 rounded px-3 py-2"
                        >
                          Disconnect
                        </button>
                      )
                      : connectionInProgress
                      ? (
                        <button
                          type="button"
                          onClick={disconnectMedia}
                          className="border border-red-700 bg-red-700 text-white cursor-pointer hover:bg-red-800 hover:border-red-800 rounded px-3 py-2"
                        >
                          Cancel
                        </button>
                      )
                      : (
                        <button
                          type="submit"
                          disabled={settingsDisabled}
                          className="border border-green-700 bg-green-700 text-white enabled:cursor-pointer enabled:hover:bg-green-800 enabled:hover:border-green-800 rounded px-3 py-2 disabled:cursor-not-allowed disabled:opacity-50"
                        >
                          Connect
                        </button>
                      )}
                    {error && (
                      <p
                        role="alert"
                        title={error}
                        className="w-full rounded border-2 border-red-500 bg-red-950 px-4 py-3 text-lg font-bold text-red-100"
                      >
                        {error}
                      </p>
                    )}
                  </form>
                  {cryptoKeySummary}
                </div>
              )}
            controlBar={{
              title: callMode ? "Video call" : discoveryMode ? "Discovery mode" : "Client mode",
              status: fileSelected ? `${fileMedia.status} ${fileMedia.fileName}` : status,
              onFileSelect: (file) => {
                releaseScreen();
                setRendererRequested(true);
                void fileMedia.start(file);
              },
              onStopWebcam: fileSelected ? fileMedia.stop : undefined,
              mediaSource: fileSelected ? MediaSourceType.FILE : MediaSourceType.WEBCAM,
              videoRef: fileSelected ? fileVideoRef : undefined,
              isHost: !!createdSession && connectionState === ConnectionState.CONNECTED,
              statusDotColor: getStatusDotColor(),
              dimensions: terminalDimensions,
              fps,
              targetFps: previewHost ? Math.min(displayFps, cameraFps.target || cameraFps.maximum) : displayFps,
              isWebcamRunning: fileRunning || fileMedia.loading || isWebcamRunning,
              showConnectionButton: false,
              onSettingsClick: () => setShowSettings((open) => !open),
              showSettingsButton: true,
              settingsOpen: showSettings,
              statusControls: (
                <>
                  {callMode && (
                    <>
                      {callStarted && !callError
                        ? (
                          <button type="button" onClick={disconnectMedia} className="px-3 py-1 cursor-pointer">
                            Hang up
                          </button>
                        )
                        : (
                          <button type="button" onClick={createSession} className="px-3 py-1 cursor-pointer">
                            Call Zach
                          </button>
                        )}
                      <span role="status">
                        {callError || (callAnswered ? "Connected" : callStarted ? "Waiting for Zach" : "")}
                      </span>
                      {callStarted > 0 && !callAnswered && !callError && (
                        <time role="timer" className="tabular-nums" dateTime={`PT${callElapsed}S`}>{callClock}</time>
                      )}
                    </>
                  )}
                  <RecordingControls
                    recording={recording}
                    disabled={connectionState !== ConnectionState.CONNECTED}
                  />
                  {audioControls}
                </>
              ),
              uploadControls: (
                <ScreenShareControls
                  capture={screenCapture}
                  disabled={connectionState !== ConnectionState.CONNECTED || fileMedia.loading}
                />
              ),
            }}
          />
        }
        renderer={rendererRequested
          ? (
            <div className={callMode ? "call-preview" : "contents"} data-call-state={callMode ? callPhase : undefined}>
              <AsciiCanvas
                clientLikeKind="client"
                ref={rendererRef}
                workerRendering
                contentFit={contentFit}
                uiMessage={status}
                uiReconnect={uiReconnect}
                connectionError={connectionState === ConnectionState.ERROR
                  ? (status.replace(/^(?:connection )?error:?\s*/i, "").trim() || error)
                    .replace(/^(?:connection )?error:?\s*/i, "")
                    .trim()
                  : undefined}
                onUiAction={(event) => {
                  sessionUiMedia(event, fileSelected ? fileVideoRef.current : videoRef.current);
                  audioRef.current?.setVolume(event.module.SessionUiBinding.volume());
                  if (event.action === 3 || (uiReconnect && event.action === 11)) {
                    disconnectMedia();
                  }
                  if (event.action === 13 && connectionState === ConnectionState.ERROR) {
                    void connectToServer({ showErrors: false }).catch(() => {});
                  }
                }}
                zalgo={settings.zalgo ?? 0}
                columns={settings.width}
                rows={settings.height}
                onDimensionsChange={handleDimensionsChange}
                onFpsChange={setFps}
                error={rendererError || (!discoveryMode && !uiReconnect ? error : "")}
                showFps
                connectionState={connectionState}
                wasmModuleReady={rendererReady}
              />
            </div>
          )
          : <canvas className="h-full w-full bg-black" aria-hidden="true" />}
      />
      <AsciiChatCryptoModal
        persistUrlState
        open={securityModalOpen}
        requestedUnlockId={requestedUnlockId}
        onClose={() => {
          writeCryptoUrl(cryptoSettings);
          setRequestedUnlockId(null);
          setSecurityModalOpen(false);
        }}
        onSave={(next) => {
          saveCryptoSettings(next);
          setRequestedUnlockId(null);
          setSecurityModalOpen(false);
        }}
      />
    </>
  );
}
