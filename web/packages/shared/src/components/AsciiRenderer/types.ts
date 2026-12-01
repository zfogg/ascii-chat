import type { ClientLikeKind } from "../../wasm/assetUrl";
import type { MirrorModule } from "../../wasm/mirror";
import type { SessionUiBinding } from "../../wasm/generated/mirror-bindings";

export type SessionReconnectView =
  Parameters<SessionUiBinding["reconnecting"]> extends [
    boolean,
    ...infer Details,
  ]
    ? Details
    : never;

export interface SessionUiEvent {
  action: number;
  key: string;
  module: MirrorModule;
}

export interface AsciiRendererHandle {
  /** The presented C/WASM raster; null until painted and during resize replacement. */
  getCanvas(): HTMLCanvasElement | null;
  writeFrame(
    ansiString: string,
    dimensions?: { cols: number; rows: number },
  ): boolean;
  /** Whether the last successful writeFrame call changed displayed pixels. */
  getLastFrameChanged?(): boolean;
  getDimensions(): { cols: number; rows: number };
  clear(): void;
  recreateRenderer(): void;
}

export interface AsciiRendererProps {
  /** Mirror uses its local module; client and discovery use the network module. */
  clientLikeKind: ClientLikeKind;
  /** Rasterize network frames away from capture and transport callbacks. */
  workerRendering?: boolean;
  /** Contain the complete terminal grid by default, or crop it with cover. */
  contentFit?: "contain" | "cover";
  /** Disable interactive terminal shortcuts for embedded demos. */
  keyboardEnabled?: boolean;
  /** Allow the loading splash; embedded demos can keep their own placeholder. */
  splashEnabled?: boolean;
  uiLoading?: boolean;
  uiMessage?: string;
  /** Connection details for the canvas session's reconnect view. */
  uiReconnect?: SessionReconnectView | undefined;
  onUiAction?: (event: SessionUiEvent) => void;
  onDimensionsChange?: (dims: { cols: number; rows: number }) => void;
  onFpsChange?: (fps: number) => void;
  error?: string;
  connectionError?: string | undefined;
  showFps?: boolean;
  connectionState?: number;
  wasmModuleReady?: boolean;
  matrixMode?: boolean;
  /** Zero disables Zalgo; 1-10 selects its intensity. */
  zalgo?: number;
  /** Requested grid dimensions; zero fits that axis to the container. */
  columns?: number;
  rows?: number;
}
