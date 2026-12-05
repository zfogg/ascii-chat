import { useEffect, useId, useRef, useState } from "react";
import { Heading } from "@ascii-chat/shared/components/Heading";
import { defaultGlyphPalette, defaultPalettes } from "@ascii-chat/shared/wasm";
import { getOptionHelp, AsciiChatMode } from "../../utils";
import { Tooltip } from "../Tooltip";
import { HelpIcon as DimensionHelp } from "../HelpIcon";
import { LOCKED_SETTINGS_HELP } from "../lockedSettings";
import type { useCameraFrameRate } from "../../hooks/useCameraFrameRate";
import {
  DEFAULT_PALETTE_CHARS,
  PALETTE_INPUT_DEBOUNCE_MS,
} from "../../utils/defaultSettings";

export type ColorMode = "auto" | "none" | "16" | "256" | "truecolor";
export type ColorFilter =
  | "none"
  | "black"
  | "white"
  | "green"
  | "magenta"
  | "fuchsia"
  | "orange"
  | "teal"
  | "cyan"
  | "pink"
  | "red"
  | "yellow"
  | "rainbow";
export type Palette =
  | "standard"
  | "blocks"
  | "digital"
  | "minimal"
  | "cool"
  | "braille"
  | "custom";
export type Animation = "matrix" | "waveform" | "fft";

export interface BinarySettingsConfig {
  width: number;
  height: number;
  targetFps: number;
  colorMode: ColorMode;
  colorFilter: ColorFilter;
  palette: Palette;
  renderer?: "luminance" | "glyph" | "braille";
  rendererExplicit?: boolean;
  stabilize?: boolean;
  stabilizeExplicit?: boolean;
  paletteExplicit?: boolean;
  paletteChars?: string;
  matrixRain?: boolean;
  zalgo?: number;
  animationEnabled?: boolean;
  animation?: Animation;
  faceFollow?: boolean;
  faceFollowDebug?: boolean;
  flipX?: boolean;
  flipXExplicit?: boolean;
  flipY?: boolean;
  renderMode?: number;
}

interface BinarySettingsProps {
  config: BinarySettingsConfig;
  onChange: (config: BinarySettingsConfig) => void;
  disabled?: boolean;
  mode: AsciiChatMode;
  contentFit?: "contain" | "cover";
  onContentFitChange?: (fit: "contain" | "cover") => void;
  cameraFps?: ReturnType<typeof useCameraFrameRate>;
  separateCameraFps?: boolean;
}

export function BinarySettings({
  config,
  onChange,
  disabled = false,
  mode,
  contentFit,
  onContentFitChange,
  cameraFps,
  separateCameraFps = false,
}: BinarySettingsProps) {
  const dimensionsId = useId();
  const paletteInputId = useId();
  const paletteSelectId = useId();
  const rendererSelectId = useId();
  const configRef = useRef(config);
  const paletteTimerRef = useRef<ReturnType<typeof setTimeout> | null>(null);
  const [paletteDraft, setPaletteDraft] = useState(
    config.paletteChars ?? DEFAULT_PALETTE_CHARS,
  );
  useEffect(() => {
    configRef.current = config;
  }, [config]);
  useEffect(() => {
    if (paletteTimerRef.current === null) {
      setPaletteDraft(config.paletteChars ?? DEFAULT_PALETTE_CHARS);
    }
  }, [config.paletteChars]);
  useEffect(() => {
    if (disabled && paletteTimerRef.current !== null) {
      clearTimeout(paletteTimerRef.current);
      paletteTimerRef.current = null;
      setPaletteDraft(configRef.current.paletteChars ?? DEFAULT_PALETTE_CHARS);
    }
  }, [disabled]);
  useEffect(
    () => () => {
      if (paletteTimerRef.current !== null) {
        clearTimeout(paletteTimerRef.current);
      }
    },
    [],
  );
  const cameraRate = cameraFps?.rate;
  const adaptiveRate = separateCameraFps ? undefined : cameraRate;
  const maximumFps = adaptiveRate ? cameraFps!.maximum : 60;
  const minimumFps = adaptiveRate ? 1 : 15;
  const cameraHelp = cameraRate
    ? `Webcam maximum: ${cameraRate.advertisedMaximum ?? "unknown"} FPS. Configured capture: ${cameraRate.configured ?? "unknown"} FPS. Current capture: ${cameraRate.observed ?? "measuring"} FPS. The selectable maximum and C FPS setting follow stable measured capture, rounded near standard rates. Each new camera frame is converted once; idle ticks do not repeat camera frames. Max follows capture changes automatically; a lower selection is preserved. FPS in the control bar counts C frames rendered on the canvas, including identical frames.`
    : "";
  const audioVisualizationSelected =
    config.animationEnabled &&
    (config.animation === "waveform" || config.animation === "fft");
  const updateConfig = (updates: Partial<BinarySettingsConfig>) => {
    if (!disabled) onChange({ ...config, ...updates });
  };
  const updatePaletteDraft = (value: string) => {
    setPaletteDraft(value);
    if (paletteTimerRef.current !== null) {
      clearTimeout(paletteTimerRef.current);
    }
    paletteTimerRef.current = setTimeout(() => {
      paletteTimerRef.current = null;
      if (value.length > 0) {
        onChange({
          ...configRef.current,
          palette: "custom",
          paletteExplicit: true,
          paletteChars: value,
        });
      } else {
        setPaletteDraft(
          configRef.current.paletteChars ?? DEFAULT_PALETTE_CHARS,
        );
      }
    }, PALETTE_INPUT_DEBOUNCE_MS);
  };

  return (
    <div
      className={`border-b border-terminal-8 bg-terminal-0 overflow-visible ${disabled ? "settings-locked" : ""}`}
    >
      <div className="px-4 py-3 overflow-visible">
        <Heading
          level={3}
          className="text-sm font-semibold text-terminal-fg mb-3"
        >
          Settings
        </Heading>
        <div className="flex flex-wrap gap-3">
          <div className="flex-1 min-w-[100px]">
            <div className="flex items-center gap-1.5 mb-1">
              <label
                htmlFor={`${dimensionsId}-width`}
                className="text-xs font-medium text-terminal-8"
              >
                Width
              </label>
              <DimensionHelp
                label="Width"
                text={
                  disabled
                    ? LOCKED_SETTINGS_HELP
                    : "Width in character columns. Set to 0 to fit automatically."
                }
              />
            </div>
            <input
              id={`${dimensionsId}-width`}
              type="number"
              min="0"
              max="400"
              value={config.width}
              onChange={(e) =>
                updateConfig({
                  width: Math.min(
                    400,
                    Math.max(0, parseInt(e.target.value) || 0),
                  ),
                })
              }
              disabled={disabled}
              className="w-full px-2 py-1 bg-terminal-bg border border-terminal-8 rounded text-sm text-terminal-fg focus:outline-none focus:border-terminal-4"
            />
          </div>

          <div className="flex-1 min-w-[100px]">
            <div className="flex items-center gap-1.5 mb-1">
              <label
                htmlFor={`${dimensionsId}-height`}
                className="text-xs font-medium text-terminal-8"
              >
                Height
              </label>
              <DimensionHelp
                label="Height"
                text={
                  disabled
                    ? LOCKED_SETTINGS_HELP
                    : "Height in character rows. Set to 0 to fit automatically."
                }
              />
            </div>
            <input
              id={`${dimensionsId}-height`}
              type="number"
              min="0"
              max="150"
              value={config.height}
              onChange={(e) =>
                updateConfig({
                  height: Math.min(
                    150,
                    Math.max(0, parseInt(e.target.value) || 0),
                  ),
                })
              }
              disabled={disabled}
              className="w-full px-2 py-1 bg-terminal-bg border border-terminal-8 rounded text-sm text-terminal-fg focus:outline-none focus:border-terminal-4"
            />
          </div>

          {contentFit && onContentFitChange && (
            <Tooltip
              helpLabel="Content fit"
              text="Contain shows the entire image with black bars. Cover fills the canvas and crops the edges."
            >
              <div className="flex-1 min-w-[100px]">
                <label
                  htmlFor={`${dimensionsId}-fit`}
                  className="block text-xs font-medium text-terminal-8 mb-1"
                >
                  Content fit
                </label>
                <select
                  id={`${dimensionsId}-fit`}
                  value={contentFit}
                  disabled={disabled}
                  onChange={(event) =>
                    onContentFitChange(
                      event.target.value === "cover" ? "cover" : "contain",
                    )
                  }
                  className="w-full px-2 py-1 bg-terminal-bg border border-terminal-8 rounded text-sm text-terminal-fg focus:outline-none focus:border-terminal-4"
                >
                  <option value="contain">Contain</option>
                  <option value="cover">Cover</option>
                </select>
              </div>
            </Tooltip>
          )}

          <Tooltip
            helpLabel="Frame Rate"
            text={disabled ? LOCKED_SETTINGS_HELP : getOptionHelp(mode, "fps")}
          >
            <div className="flex-1 min-w-[200px]">
              <label className="block text-xs font-medium text-terminal-8 mb-1">
                Frame Rate: {config.targetFps} FPS
                {adaptiveRate && (
                  <span className="ml-2">
                    <DimensionHelp
                      label="Webcam frame rate"
                      text={cameraHelp}
                    />
                  </span>
                )}
              </label>
              <input
                type="range"
                aria-label="Frame rate"
                min={minimumFps}
                max={maximumFps}
                step={adaptiveRate ? 1 : 15}
                value={config.targetFps}
                onChange={(e) =>
                  cameraFps && !separateCameraFps
                    ? cameraFps.select(parseInt(e.target.value))
                    : updateConfig({ targetFps: parseInt(e.target.value) })
                }
                disabled={disabled}
                className="w-full"
              />
              <div className="flex justify-between text-xs text-terminal-8 mt-1">
                <span>{minimumFps}</span>
                {!adaptiveRate && (
                  <>
                    <span>30</span>
                    <span>45</span>
                  </>
                )}
                <span>{maximumFps}</span>
              </div>
              {adaptiveRate && cameraFps && (
                <div className="mt-1 flex items-center justify-between gap-2 text-xs text-terminal-8">
                  <span>
                    {adaptiveRate.observed === undefined
                      ? "Measuring camera…"
                      : `Capture: ${adaptiveRate.observed} FPS`}
                  </span>
                  <button
                    type="button"
                    disabled={disabled}
                    aria-pressed={cameraFps.followsMaximum}
                    onClick={() => cameraFps.select(maximumFps)}
                    className="rounded border border-terminal-8 px-2 py-0.5 hover:text-terminal-fg"
                  >
                    Max
                  </button>
                </div>
              )}
            </div>
          </Tooltip>

          {separateCameraFps && cameraRate && cameraFps && (
            <div className="flex-1 min-w-[200px]">
              <label className="block text-xs font-medium text-terminal-8 mb-1">
                Camera upload: {cameraFps.target} FPS
                <span className="ml-2">
                  <DimensionHelp label="Webcam frame rate" text={cameraHelp} />
                </span>
              </label>
              <input
                aria-label="Camera upload frame rate"
                type="range"
                min={1}
                max={cameraFps.maximum}
                step={1}
                value={cameraFps.target}
                onChange={(event) =>
                  cameraFps.select(Number(event.target.value))
                }
                disabled={disabled}
                className="w-full"
              />
              <div className="mt-1 flex items-center justify-between gap-2 text-xs text-terminal-8">
                <span>
                  {cameraRate.observed === undefined
                    ? "Measuring camera…"
                    : `Capture: ${cameraRate.observed} FPS`}
                </span>
                <button
                  type="button"
                  disabled={disabled}
                  aria-pressed={cameraFps.followsMaximum}
                  onClick={() => cameraFps.select(cameraFps.maximum)}
                  className="rounded border border-terminal-8 px-2 py-0.5 hover:text-terminal-fg"
                >
                  Max
                </button>
              </div>
            </div>
          )}

          <Tooltip
            helpLabel="Color Mode"
            text={
              disabled
                ? LOCKED_SETTINGS_HELP
                : getOptionHelp(mode, "color-mode")
            }
          >
            <div className="flex-1 min-w-[200px]">
              <label className="block text-xs font-medium text-terminal-8 mb-1">
                Color Mode
              </label>
              <select
                value={config.colorMode}
                onChange={(e) =>
                  updateConfig({ colorMode: e.target.value as ColorMode })
                }
                disabled={disabled}
                className="w-full px-2 py-1 bg-terminal-bg border border-terminal-8 rounded text-sm text-terminal-fg focus:outline-none focus:border-terminal-4"
              >
                <option value="auto">Auto</option>
                <option value="none">Monochrome</option>
                <option value="16">16-color</option>
                <option value="256">256-color</option>
                <option value="truecolor">Truecolor (24-bit)</option>
              </select>
            </div>
          </Tooltip>

          <Tooltip
            helpLabel="Render Mode"
            text={
              disabled
                ? LOCKED_SETTINGS_HELP
                : "Foreground colors the text; Background colors each character cell; Half-block uses two vertically stacked pixels per cell for more detail."
            }
          >
            <div className="flex-1 min-w-[200px]">
              <label
                htmlFor={`${dimensionsId}-render-mode`}
                className="block text-xs font-medium text-terminal-8 mb-1"
              >
                Render Mode
              </label>
              <select
                id={`${dimensionsId}-render-mode`}
                value={config.renderMode ?? 0}
                onChange={(e) =>
                  updateConfig({ renderMode: Number(e.target.value) })
                }
                disabled={disabled}
                className="w-full px-2 py-1 bg-terminal-bg border border-terminal-8 rounded text-sm text-terminal-fg focus:outline-none focus:border-terminal-4"
              >
                <option value={0}>Foreground</option>
                <option value={1}>Background</option>
                <option value={2}>Half-block</option>
              </select>
            </div>
          </Tooltip>

          <Tooltip
            helpLabel="Color Filter"
            text={
              disabled
                ? LOCKED_SETTINGS_HELP
                : getOptionHelp(mode, "color-filter")
            }
          >
            <div className="flex-1 min-w-[200px]">
              <label className="block text-xs font-medium text-terminal-8 mb-1">
                Color Filter
              </label>
              <select
                value={config.colorFilter}
                onChange={(e) =>
                  updateConfig({ colorFilter: e.target.value as ColorFilter })
                }
                disabled={disabled || audioVisualizationSelected}
                className="w-full px-2 py-1 bg-terminal-bg border border-terminal-8 rounded text-sm text-terminal-fg focus:outline-none focus:border-terminal-4"
              >
                <option value="none">None</option>
                <option value="black">Black</option>
                <option value="white">White</option>
                <option value="green">Green</option>
                <option value="magenta">Magenta</option>
                <option value="fuchsia">Fuchsia</option>
                <option value="orange">Orange</option>
                <option value="teal">Teal</option>
                <option value="cyan">Cyan</option>
                <option value="pink">Pink</option>
                <option value="red">Red</option>
                <option value="yellow">Yellow</option>
                <option value="rainbow">Rainbow (3.5s cycle)</option>
              </select>
            </div>
          </Tooltip>

          <Tooltip
            helpLabel="Text Art Render Algorithm"
            text="Choose luminance mapping, glyph-shape matching, or spatial Braille."
          >
            <div className="flex-1 min-w-[200px]">
              <label
                htmlFor={rendererSelectId}
                className="block text-xs font-medium text-terminal-8 mb-1"
              >
                Text Art Render Algorithm
              </label>
              <select
                id={rendererSelectId}
                value={config.renderer ?? "glyph"}
                onChange={(e) =>
                  updateConfig({
                    renderer: e.target.value as NonNullable<
                      BinarySettingsConfig["renderer"]
                    >,
                    rendererExplicit: true,
                  })
                }
                disabled={disabled}
                className="w-full px-2 py-1 bg-terminal-bg border border-terminal-8 rounded text-sm text-terminal-fg focus:outline-none focus:border-terminal-4"
              >
                <option value="luminance">Luminance</option>
                <option value="glyph">Glyph matching</option>
                <option value="braille">Braille</option>
              </select>
            </div>
          </Tooltip>

          <Tooltip
            helpLabel="Palette"
            text={
              disabled
                ? LOCKED_SETTINGS_HELP
                : config.rendererExplicit
                  ? "Braille works with the Braille renderer. To switch to or from Braille, change the render algorithm first."
                  : "Enter characters from darkest to brightest. Typing selects Custom after 750 ms."
            }
          >
            <div className="flex-1 min-w-[200px]">
              <label
                htmlFor={paletteSelectId}
                className="block text-xs font-medium text-terminal-8 mb-1"
              >
                Palette
              </label>
              <select
                id={paletteSelectId}
                value={
                  config.renderer === "glyph" &&
                  !config.paletteExplicit &&
                  config.palette === "standard"
                    ? "glyph-default"
                    : config.palette
                }
                onChange={(e) => {
                  if (paletteTimerRef.current !== null) {
                    clearTimeout(paletteTimerRef.current);
                    paletteTimerRef.current = null;
                    setPaletteDraft(
                      config.paletteChars ?? DEFAULT_PALETTE_CHARS,
                    );
                  }
                  if (e.target.value === "glyph-default") {
                    updateConfig({
                      palette: "standard",
                      paletteExplicit: false,
                    });
                  } else {
                    updateConfig({
                      palette: e.target.value as Palette,
                      paletteExplicit: true,
                    });
                  }
                }}
                disabled={
                  disabled ||
                  (config.rendererExplicit && config.renderer === "braille")
                }
                className="w-full px-2 py-1 bg-terminal-bg border border-terminal-8 rounded text-sm text-terminal-fg focus:outline-none focus:border-terminal-4"
              >
                {config.renderer === "glyph" && (
                  <option value="glyph-default">
                    Glyph default (95 ASCII)
                  </option>
                )}
                <option value="standard">Standard</option>
                <option value="blocks">Blocks</option>
                <option value="digital">Digital</option>
                <option value="minimal">Minimal</option>
                <option value="cool">Cool</option>
                <option
                  value="braille"
                  disabled={
                    config.rendererExplicit && config.renderer !== "braille"
                  }
                >
                  Braille
                </option>
                <option value="custom">Custom</option>
              </select>
            </div>
          </Tooltip>

          <div className="flex-1 min-w-[200px]">
            <div className="flex items-center gap-1.5 mb-1">
              <label
                htmlFor={paletteInputId}
                className="text-xs font-medium text-terminal-8"
              >
                Palette characters
              </label>
              <DimensionHelp
                label="Palette characters"
                text={
                  disabled
                    ? LOCKED_SETTINGS_HELP
                    : "Select Custom in Palette to edit these characters. Enter custom characters from darkest to brightest."
                }
              />
            </div>
            <input
              id={paletteInputId}
              type="text"
              value={
                config.palette === "custom"
                  ? paletteDraft
                  : config.renderer === "glyph" &&
                      !config.paletteExplicit &&
                      config.palette === "standard"
                    ? defaultGlyphPalette
                    : defaultPalettes[config.palette]
              }
              onChange={(event) => updatePaletteDraft(event.target.value)}
              disabled={disabled || config.palette !== "custom"}
              className="w-full px-2 py-1 bg-terminal-bg border border-terminal-8 rounded text-sm text-terminal-fg focus:outline-none focus:border-terminal-4 font-mono"
            />
          </div>

          <Tooltip
            helpLabel="Animation"
            text={
              disabled ? LOCKED_SETTINGS_HELP : getOptionHelp(mode, "matrix")
            }
          >
            <div className="flex-1 min-w-[200px]">
              <label className="block text-xs font-medium text-terminal-8 mb-1">
                Animation
              </label>
              <button
                onClick={() =>
                  updateConfig({
                    animationEnabled: !config.animationEnabled,
                    matrixRain:
                      !config.animationEnabled &&
                      (config.animation ?? "matrix") === "matrix",
                    colorFilter:
                      !config.animationEnabled &&
                      ((config.animation ?? "matrix") === "waveform" ||
                        (config.animation ?? "matrix") === "fft")
                        ? "none"
                        : config.colorFilter,
                  })
                }
                disabled={disabled}
                className={`w-full px-4 py-2 rounded text-sm font-medium transition-colors ${
                  config.animationEnabled
                    ? "bg-terminal-2 text-terminal-bg hover:bg-terminal-10"
                    : "bg-terminal-8 text-terminal-fg hover:bg-terminal-7"
                }`}
              >
                {config.animationEnabled ? "🟢 Animation" : "Animation"}
              </button>
            </div>
          </Tooltip>

          <div className="flex-1 min-w-[200px]">
            <label
              htmlFor={`${dimensionsId}-zalgo`}
              className="block text-xs font-medium text-terminal-8 mb-1"
            >
              Zalgo
            </label>
            <select
              id={`${dimensionsId}-zalgo`}
              value={config.zalgo ?? 0}
              onChange={(e) => updateConfig({ zalgo: Number(e.target.value) })}
              disabled={disabled}
              className="w-full px-2 py-1 bg-terminal-bg border border-terminal-8 rounded text-sm text-terminal-fg focus:outline-none focus:border-terminal-4"
            >
              <option value={0}>Off</option>
              {Array.from({ length: 10 }, (_, i) => i + 1).map((level) => (
                <option key={level} value={level}>
                  Level {level}
                  {level === 7 ? " (default)" : ""}
                </option>
              ))}
            </select>
          </div>

          {config.animationEnabled && (
            <div className="flex-1 min-w-[200px]">
              <label className="block text-xs font-medium text-terminal-8 mb-1">
                Animation Selection
              </label>
              <select
                value={config.animation ?? "matrix"}
                onChange={(e) => {
                  updateConfig({
                    animation: e.target.value as Animation,
                    matrixRain: e.target.value === "matrix",
                    colorFilter:
                      e.target.value === "waveform" || e.target.value === "fft"
                        ? "none"
                        : config.colorFilter,
                  });
                }}
                disabled={disabled}
                className="w-full px-2 py-1 bg-terminal-bg border border-terminal-8 rounded text-sm text-terminal-fg focus:outline-none focus:border-terminal-4"
              >
                <option value="matrix">Matrix Digital Rain</option>
                <option value="waveform">Audio Waveform</option>
                <option value="fft">Audio Fast Fourier Transform</option>
              </select>
            </div>
          )}

          <div className="flex-1 min-w-[200px]">
            <div className="flex items-center gap-1.5 mb-1">
              <label className="text-xs font-medium text-terminal-8">
                Camera Framing
              </label>
              <DimensionHelp
                label="Camera Framing"
                text={
                  disabled
                    ? LOCKED_SETTINGS_HELP
                    : "Automatically zoom and pan to keep your face in view. Widens smoothly when your face is lost."
                }
              />
            </div>
            <button
              type="button"
              aria-label="Face Follow"
              aria-pressed={!!config.faceFollow}
              disabled={disabled}
              onClick={() => updateConfig({ faceFollow: !config.faceFollow })}
              className={`w-full px-4 py-2 border rounded text-sm font-medium transition-colors ${config.faceFollow ? "border-transparent bg-terminal-2 text-terminal-bg hover:bg-terminal-10" : "bg-terminal-bg text-terminal-fg border-terminal-8 hover:border-terminal-fg"}`}
            >
              Face Follow{config.faceFollow ? " On" : " Off"}
            </button>
          </div>

          <Tooltip
            helpLabel="Stabilization"
            text={
              disabled
                ? LOCKED_SETTINGS_HELP
                : audioVisualizationSelected
                  ? "Audio visualizations disable temporal stabilization by default. Enable it explicitly to keep it on when switching back to video."
                  : "Reduce character and color flicker between webcam frames. Enabled by default for video."
            }
          >
            <div className="flex-1 min-w-[200px]">
              <label className="block text-xs font-medium text-terminal-8 mb-1">
                Stabilization
              </label>
              <button
                type="button"
                aria-label="Reduce flicker"
                aria-pressed={config.stabilize ?? true}
                disabled={disabled}
                onClick={() =>
                  updateConfig({
                    stabilize: !(config.stabilize ?? true),
                    stabilizeExplicit: true,
                  })
                }
                className={`w-full px-4 py-2 border rounded text-sm font-medium transition-colors ${
                  (config.stabilize ?? true)
                    ? "border-transparent bg-terminal-2 text-terminal-bg hover:bg-terminal-10"
                    : "bg-terminal-bg text-terminal-fg border-terminal-8 hover:border-terminal-fg"
                }`}
              >
                Reduce flicker{(config.stabilize ?? true) ? " On" : " Off"}
              </button>
            </div>
          </Tooltip>
          <Tooltip
            helpLabel="Content Horizontal Flip"
            text={
              disabled ? LOCKED_SETTINGS_HELP : getOptionHelp(mode, "flip-x")
            }
          >
            <div className="flex-1 min-w-[200px]">
              <label className="block text-xs font-medium text-terminal-8 mb-1">
                Content Horizontal Flip
              </label>
              <button
                aria-pressed={!!config.flipX}
                onClick={() => updateConfig({ flipX: !config.flipX })}
                disabled={disabled}
                className={`w-full px-4 py-2 border rounded text-sm font-medium transition-colors ${
                  config.flipX
                    ? "border-transparent bg-terminal-2 text-terminal-bg hover:bg-terminal-10"
                    : "bg-terminal-bg text-terminal-fg border-terminal-8 hover:border-terminal-fg"
                }`}
              >
                {config.flipX ? "🟢 Flip Horizontal" : "Flip Horizontal"}
              </button>
            </div>
          </Tooltip>

          <Tooltip
            helpLabel="Content Vertical Flip"
            text={
              disabled ? LOCKED_SETTINGS_HELP : getOptionHelp(mode, "flip-y")
            }
          >
            <div className="flex-1 min-w-[200px]">
              <label className="block text-xs font-medium text-terminal-8 mb-1">
                Content Vertical Flip
              </label>
              <button
                aria-pressed={!!config.flipY}
                onClick={() => updateConfig({ flipY: !config.flipY })}
                disabled={disabled}
                className={`w-full px-4 py-2 border rounded text-sm font-medium transition-colors ${
                  config.flipY
                    ? "border-transparent bg-terminal-2 text-terminal-bg hover:bg-terminal-10"
                    : "bg-terminal-bg text-terminal-fg border-terminal-8 hover:border-terminal-fg"
                }`}
              >
                {config.flipY ? "🟢 Flip Vertical" : "Flip Vertical"}
              </button>
            </div>
          </Tooltip>
        </div>
      </div>
    </div>
  );
}
