import type { ReactNode, RefObject } from "react";
import { type MediaSource, MediaSourceType } from "../hooks/useClientLike";
import { PanelChevron } from "./AnimatedPanel";
import { BandwidthMeter } from "./BandwidthMeter";
import { HelpIcon } from "./HelpIcon";
import { UploadFile } from "./UploadFile";

export interface PageControlBarProps {
  title?: string | undefined;
  status?: string | undefined;
  isHost?: boolean | undefined;
  statusDotColor?: string | undefined;
  dimensions?: { cols: number; rows: number } | undefined;
  fps?: number | undefined;
  targetFps?: number | undefined;
  showBandwidth?: boolean | undefined;
  isWebcamRunning?: boolean | undefined;
  mediaSource?: MediaSource | undefined;
  onStartWebcam?: (() => void) | undefined;
  onStopWebcam?: (() => void) | undefined;
  webcamActionLabels?: { start: string; stop: string } | undefined;
  onFileSelect?: ((file: File) => void) | undefined;
  videoRef?: RefObject<HTMLVideoElement | null> | undefined;
  showConnectionButton?: boolean | undefined;
  onConnectionClick?: (() => void) | undefined;
  onSettingsClick?: (() => void) | undefined;
  onDeviceSetupClick?: (() => void) | undefined;
  showSettingsButton?: boolean | undefined;
  settingsOpen?: boolean | undefined;
  compactVerticalSpacing?: boolean | undefined;
  statusControls?: ReactNode | undefined;
  uploadControls?: ReactNode | undefined;
}

export function PageControlBar({
  title,
  status,
  isHost = false,
  statusDotColor,
  dimensions,
  fps,
  targetFps,
  showBandwidth = true,
  isWebcamRunning = false,
  mediaSource,
  onStartWebcam,
  onStopWebcam,
  webcamActionLabels,
  onFileSelect,
  videoRef,
  showConnectionButton = false,
  onConnectionClick,
  onSettingsClick,
  onDeviceSetupClick,
  showSettingsButton = true,
  settingsOpen = false,
  compactVerticalSpacing = false,
  statusControls,
  uploadControls,
}: PageControlBarProps) {
  const getFpsColor = () => {
    if (fps === undefined || fps === null) return "text-terminal-8";
    if (targetFps === undefined) return "text-terminal-2"; // default green

    const difference = targetFps - fps;
    if (difference >= 10) return "text-terminal-1"; // red if 10+ fps slower
    return "text-terminal-2"; // green if near target
  };

  const showWebcamButton = onStartWebcam || onStopWebcam;

  const handleTogglePause = () => {
    if (!videoRef?.current) return;
    if (videoRef.current.paused) {
      void videoRef.current.play();
    } else {
      videoRef.current.pause();
    }
  };

  const handleRestart = () => {
    if (!videoRef?.current) return;
    videoRef.current.currentTime = 0;
    void videoRef.current.play();
  };

  const handleToggleMute = () => {
    if (!videoRef?.current) return;
    videoRef.current.muted = !videoRef.current.muted;
  };

  return (
    <div
      className={`${
        compactVerticalSpacing
          ? "px-0 py-0 border-0"
          : "px-4 py-3 border-b border-terminal-8"
      } flex-shrink-0`}
    >
      <div className="flex flex-wrap items-center justify-between gap-3">
        <div className="flex flex-wrap items-center gap-3 min-w-0 max-w-full">
          {statusDotColor && (
            <div className="flex items-center gap-2">
              <div className={`w-2 h-2 rounded-full ${statusDotColor}`} />
              {title && <span className="text-sm font-semibold">{title}</span>}
            </div>
          )}
          {!statusDotColor && title && (
            <h2 className="text-sm font-semibold">{title}</h2>
          )}
          {dimensions && dimensions.cols > 0 && (
            <span className="text-xs text-terminal-8 tabular-nums inline-block w-[7ch] shrink-0">
              {dimensions.cols}x{dimensions.rows}
            </span>
          )}
          {status && (
            <span className="status text-xs text-terminal-8">{status}</span>
          )}
          {isHost && (
            <span className="text-xs font-semibold text-purple-400">Host</span>
          )}
          {fps !== undefined && (
            <span className="inline-flex items-center gap-1 shrink-0">
              <span
                className={`text-xs tabular-nums inline-block w-[13ch] ${getFpsColor()}`}
              >
                FPS: {fps}
                {targetFps && ` / ${targetFps}`}
              </span>
              <HelpIcon
                label="FPS"
                text="Counts C frames rendered on the canvas, including identical frames."
              />
            </span>
          )}
          {fps !== undefined && showBandwidth && <BandwidthMeter />}
          {statusControls && (
            <div className="flex flex-wrap items-center gap-2 min-w-0 max-w-full">
              {statusControls}
            </div>
          )}
        </div>
        <div className="ml-auto flex flex-wrap gap-2">
          {/* File playback controls (shown when playing a video file) */}
          {isWebcamRunning &&
            mediaSource === MediaSourceType.FILE &&
            videoRef && (
              <>
                <button
                  onClick={handleTogglePause}
                  className="px-3 py-2 bg-terminal-4 text-terminal-bg rounded hover:bg-terminal-12 text-sm font-medium"
                >
                  Pause/Play
                </button>
                <button
                  onClick={handleRestart}
                  className="px-3 py-2 bg-terminal-8 text-terminal-fg rounded hover:bg-terminal-7 text-sm"
                >
                  Restart
                </button>
                <button
                  onClick={handleToggleMute}
                  className="px-3 py-2 bg-terminal-8 text-terminal-fg rounded hover:bg-terminal-7 text-sm"
                >
                  Mute/Unmute
                </button>
              </>
            )}
          {showWebcamButton &&
            (isWebcamRunning ? (
              <button
                onClick={onStopWebcam}
                className="px-4 py-2 bg-terminal-1 text-terminal-bg rounded hover:bg-terminal-9 text-sm font-medium"
              >
                {webcamActionLabels?.stop ?? "Stop"}
              </button>
            ) : (
              <button
                onClick={onStartWebcam}
                className="px-4 py-2 bg-terminal-2 text-terminal-bg rounded hover:bg-terminal-10 text-sm font-medium"
              >
                {webcamActionLabels?.start ?? "Start Webcam"}
              </button>
            ))}
          {onFileSelect && <UploadFile onFileSelect={onFileSelect} />}
          {uploadControls}
          {showConnectionButton && (
            <button
              onClick={onConnectionClick}
              className="px-4 py-2 bg-terminal-8 text-terminal-fg rounded hover:bg-terminal-7 text-sm"
            >
              Connection
            </button>
          )}
          {showSettingsButton && (
            <button
              onClick={onSettingsClick}
              aria-expanded={settingsOpen}
              className="inline-flex items-center gap-2 px-4 py-2 bg-terminal-8 text-terminal-fg rounded hover:bg-terminal-7 text-sm"
            >
              <PanelChevron open={settingsOpen ?? false} />
              Settings
            </button>
          )}
          {onDeviceSetupClick && (
            <button
              onClick={onDeviceSetupClick}
              className="px-4 py-2 bg-terminal-8 text-terminal-fg rounded hover:bg-terminal-7 text-sm"
            >
              Device setup
            </button>
          )}
        </div>
      </div>
    </div>
  );
}
