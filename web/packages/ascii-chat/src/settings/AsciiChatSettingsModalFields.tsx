import { AsciiChatModalSwitch } from "@ascii-chat/shared/components/modal/AsciiChatModal";
import type { ReactNode } from "react";
import { useEffect, useId, useRef, useState } from "react";
import type { CameraRate } from "../capture/cameraRate.js";
import {
  colorFilterChoices,
  colorModeChoices,
  paletteChoices,
  rendererChoices,
  renderModeChoices,
} from "../catalog.js";
import { brailleGlyphPalette, defaultGlyphPalette, defaultPalettes } from "../wasm/index.js";

import { defaultBrowserSettings } from "../wasm/index.js";
const DEFAULT_PALETTE_CHARS = defaultBrowserSettings.paletteChars;
const PALETTE_INPUT_DEBOUNCE_MS = 750;
import { AsciiChatModalHelp as DimensionHelp } from "@ascii-chat/shared/components/modal/AsciiChatModalHelp";
const LOCKED_SETTINGS_HELP =
  "Connection settings cannot be changed live. Disconnect first to change them.";

export type ColorMode = (typeof colorModeChoices)[number][0];
export type ColorFilter = (typeof colorFilterChoices)[number][0];
export type Palette = (typeof paletteChoices)[number][0];
export type Animation = "matrix" | "waveform" | "fft";

export interface AsciiChatSettingsState {
  width: number;
  height: number;
  targetFps: number;
  colorMode: ColorMode;
  colorFilter: ColorFilter;
  palette: Palette;
  renderer?: "luminance" | "glyph";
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

export interface AsciiChatSettingsModalFieldsProps {
  config: AsciiChatSettingsState;
  onChange: (config: AsciiChatSettingsState) => void;
  disabled?: boolean;
  mode: number;
  getOptionHelp?: (mode: number, option: string) => string | null | undefined;
  contentFit?: "contain" | "cover";
  onContentFitChange?: (fit: "contain" | "cover") => void;
  cameraFps?: {
    target: number;
    rate?: CameraRate | undefined;
    maximum: number;
    select: (fps: number) => void;
    followsMaximum: boolean;
  };
  separateCameraFps?: boolean;
  showFaceFollow?: boolean;
  showAudioAnimations?: boolean;
}

function SettingRow({
  label,
  help,
  children,
}: {
  label: string;
  help: string;
  children: ReactNode;
}) {
  return (
    <div className="setting-row">
      <div className="setting-caption">
        <span>{label}</span>
        <DimensionHelp label={label} text={help} />
      </div>
      {children}
    </div>
  );
}

function SettingSection({ title, children }: { title: string; children: ReactNode }) {
  return (
    <section className="setting-section">
      <h3>{title}</h3>
      {children}
    </section>
  );
}

export function AsciiChatSettingsModalFields({
  config,
  onChange,
  disabled = false,
  mode,
  contentFit,
  onContentFitChange,
  cameraFps,
  separateCameraFps = false,
  showFaceFollow = true,
  showAudioAnimations = true,
  getOptionHelp = () => undefined,
}: AsciiChatSettingsModalFieldsProps) {
  const paletteInputId = useId();
  const paletteSelectId = useId();
  const rendererSelectId = useId();
  const configRef = useRef(config);
  const onChangeRef = useRef(onChange);
  const paletteTimerRef = useRef<ReturnType<typeof setTimeout> | null>(null);
  const pendingPaletteRef = useRef<string | null>(null);
  const paletteRouteRef = useRef(typeof window === "undefined" ? null : window.location.pathname);
  const [paletteDraft, setPaletteDraft] = useState(config.paletteChars ?? DEFAULT_PALETTE_CHARS);
  useEffect(() => {
    configRef.current = config;
    onChangeRef.current = onChange;
  }, [config, onChange]);
  useEffect(() => {
    if (paletteTimerRef.current === null) {
      setPaletteDraft(config.paletteChars ?? DEFAULT_PALETTE_CHARS);
    }
  }, [config.paletteChars]);
  useEffect(() => {
    if (disabled && paletteTimerRef.current !== null) {
      clearTimeout(paletteTimerRef.current);
      paletteTimerRef.current = null;
      pendingPaletteRef.current = null;
      setPaletteDraft(configRef.current.paletteChars ?? DEFAULT_PALETTE_CHARS);
    }
  }, [disabled]);
  useEffect(
    () => () => {
      if (paletteTimerRef.current !== null) {
        clearTimeout(paletteTimerRef.current);
        if (
          pendingPaletteRef.current &&
          (paletteRouteRef.current === null || window.location.pathname === paletteRouteRef.current)
        ) {
          onChangeRef.current({
            ...configRef.current,
            palette: "custom",
            paletteExplicit: true,
            paletteChars: pendingPaletteRef.current,
          });
        }
      }
    },
    [],
  );
  const cameraRate = cameraFps?.rate;
  const adaptiveRate = separateCameraFps ? undefined : cameraRate;
  const maximumFps = adaptiveRate ? cameraFps!.maximum : 60;
  const minimumFps = adaptiveRate ? 1 : 15;
  const cameraHelp = cameraRate
    ? `Webcam maximum: ${cameraRate.advertisedMaximum ?? "unknown"} FPS. Configured capture: ${
        cameraRate.configured ?? "unknown"
      } FPS. Current capture: ${
        cameraRate.observed ?? "measuring"
      } FPS. The selectable maximum and C FPS setting follow stable measured capture, rounded near standard rates. Each new camera frame is converted once; idle ticks do not repeat camera frames. Max follows capture changes automatically; a lower selection is preserved. FPS in the control bar counts C frames rendered on the canvas, including identical frames.`
    : "";
  const audioVisualizationSelected =
    config.animationEnabled && (config.animation === "waveform" || config.animation === "fft");
  const updateConfig = (updates: Partial<AsciiChatSettingsState>) => {
    if (!disabled) onChange({ ...config, ...updates });
  };
  const updatePaletteDraft = (value: string) => {
    value = value.replace(/[\r\n]/g, "");
    setPaletteDraft(value);
    pendingPaletteRef.current = value;
    if (paletteTimerRef.current !== null) {
      clearTimeout(paletteTimerRef.current);
    }
    paletteTimerRef.current = setTimeout(() => {
      paletteTimerRef.current = null;
      pendingPaletteRef.current = null;
      if (value.length > 0) {
        onChangeRef.current({
          ...configRef.current,
          palette: "custom",
          paletteExplicit: true,
          paletteChars: value,
        });
      } else {
        setPaletteDraft(configRef.current.paletteChars ?? DEFAULT_PALETTE_CHARS);
      }
    }, PALETTE_INPUT_DEBOUNCE_MS);
  };

  const help = (text: string | undefined) =>
    disabled ? LOCKED_SETTINGS_HELP : (text ?? "Adjust this setting.");
  const renderer = config.renderer ?? "glyph";
  const paletteValue =
    config.palette === "custom"
      ? paletteDraft
      : renderer === "glyph" && !config.paletteExplicit && config.palette === "standard"
        ? defaultGlyphPalette
        : config.palette === "braille" && renderer === "glyph"
          ? brailleGlyphPalette
          : defaultPalettes[config.palette];
  const toggle = (
    label: string,
    text: string | undefined,
    checked: boolean,
    onChange: () => void,
  ) => (
    <SettingRow label={label} help={help(text)}>
      <AsciiChatModalSwitch
        label={label}
        checked={checked}
        disabled={disabled}
        onChange={onChange}
      />
    </SettingRow>
  );
  const range = (
    label: string,
    text: string | undefined,
    value: number,
    min: number,
    max: number,
    step: number,
    onChange: (value: number) => void,
    maxAction?: () => void,
    followsMaximum?: boolean,
  ) => (
    <div className="setting-range">
      <div className="setting-range-head">
        <div className="setting-caption">
          <span>{label}</span>
          <DimensionHelp label={label} text={help(text)} />
        </div>
        <div>
          <output>{value} FPS</output>
          {maxAction && (
            <button
              type="button"
              disabled={disabled}
              aria-pressed={followsMaximum}
              onClick={maxAction}
            >
              Max
            </button>
          )}
        </div>
      </div>
      <input
        aria-label={label}
        type="range"
        min={min}
        max={max}
        step={step}
        value={value}
        disabled={disabled}
        onChange={(event) => onChange(Number(event.target.value))}
        style={{
          background: `linear-gradient(to right, var(--ascii-chat-accent, #b6f36b) ${
            max === min ? 0 : ((value - min) * 100) / (max - min)
          }%, var(--ascii-chat-rule, #33453c) 0)`,
        }}
      />
      <div className="setting-scale">
        <span>{min} FPS</span>
        <span>{max} FPS</span>
      </div>
    </div>
  );
  return (
    <div className="settings-grid">
      <div className="settings-column">
        <SettingSection title="Output">
          <SettingRow
            label="Width"
            help={help("Width in character columns. Set to 0 to fit automatically.")}
          >
            <input
              aria-label="Width"
              type="number"
              min="0"
              max="400"
              value={config.width}
              disabled={disabled}
              onChange={(event) =>
                updateConfig({
                  width: Math.min(400, Math.max(0, Math.trunc(Number(event.target.value) || 0))),
                })
              }
            />
          </SettingRow>
          <SettingRow
            label="Height"
            help={help("Height in character rows. Set to 0 to fit automatically.")}
          >
            <input
              aria-label="Height"
              type="number"
              min="0"
              max="150"
              value={config.height}
              disabled={disabled}
              onChange={(event) =>
                updateConfig({
                  height: Math.min(150, Math.max(0, Math.trunc(Number(event.target.value) || 0))),
                })
              }
            />
          </SettingRow>
          {contentFit && onContentFitChange && (
            <SettingRow
              label="Content fit"
              help={help(
                "Contain shows the entire image with black bars. Cover fills the canvas and crops the edges.",
              )}
            >
              <select
                aria-label="Content fit"
                value={contentFit}
                disabled={disabled}
                onChange={(event) =>
                  onContentFitChange(event.target.value === "cover" ? "cover" : "contain")
                }
              >
                <option value="contain">Contain</option>
                <option value="cover">Cover</option>
              </select>
            </SettingRow>
          )}
          {range(
            "Frame rate",
            adaptiveRate
              ? `${getOptionHelp(mode, "fps") ?? "Set the target rendering frame rate."} ${cameraHelp}`
              : (getOptionHelp(mode, "fps") ?? "Set the target rendering frame rate."),
            config.targetFps,
            minimumFps,
            maximumFps,
            adaptiveRate ? 1 : 15,
            (value) =>
              cameraFps && !separateCameraFps
                ? cameraFps.select(value)
                : updateConfig({ targetFps: value }),
            adaptiveRate && cameraFps ? () => cameraFps.select(maximumFps) : undefined,
            cameraFps?.followsMaximum,
          )}
          {separateCameraFps &&
            cameraRate &&
            cameraFps &&
            range(
              "Camera upload rate",
              cameraHelp,
              cameraFps.target,
              1,
              cameraFps.maximum,
              1,
              cameraFps.select,
              () => cameraFps.select(cameraFps.maximum),
              cameraFps.followsMaximum,
            )}
        </SettingSection>
        <SettingSection title="Framing & stability">
          {showFaceFollow &&
            toggle(
              "Face follow",
              "Automatically zoom and pan to keep your face in view.",
              !!config.faceFollow,
              () => updateConfig({ faceFollow: !config.faceFollow }),
            )}
          {toggle(
            "Reduce flicker",
            audioVisualizationSelected
              ? "Audio visualizations disable temporal stabilization by default."
              : "Reduce character and color flicker between frames.",
            config.stabilize ?? true,
            () => updateConfig({ stabilize: !(config.stabilize ?? true), stabilizeExplicit: true }),
          )}
          {toggle(
            "Flip horizontally",
            getOptionHelp(mode, "flip-x") ?? "Mirror the content horizontally.",
            !!config.flipX,
            () => updateConfig({ flipX: !config.flipX }),
          )}
          {toggle(
            "Flip vertically",
            getOptionHelp(mode, "flip-y") ?? "Flip the content vertically.",
            !!config.flipY,
            () => updateConfig({ flipY: !config.flipY }),
          )}
        </SettingSection>
      </div>
      <div className="settings-column">
        <SettingSection title="Appearance">
          <SettingRow
            label="Renderer"
            help={help("Choose luminance mapping or glyph-shape matching.")}
          >
            <select
              aria-label="Renderer"
              id={rendererSelectId}
              value={config.renderer ?? "glyph"}
              disabled={disabled}
              onChange={(event) =>
                updateConfig({ renderer: event.target.value as "luminance" | "glyph" })
              }
            >
              {rendererChoices.map(([value, label]) => (
                <option key={value} value={value}>
                  {label}
                </option>
              ))}
            </select>
          </SettingRow>
          <SettingRow
            label="Color mode"
            help={help(
              getOptionHelp(mode, "color-mode") ?? "Choose the color depth of the output.",
            )}
          >
            <select
              aria-label="Color mode"
              value={config.colorMode}
              disabled={disabled}
              onChange={(event) => updateConfig({ colorMode: event.target.value as ColorMode })}
            >
              {colorModeChoices.map(([value, label]) => (
                <option key={value} value={value}>
                  {label}
                </option>
              ))}
            </select>
          </SettingRow>
          <SettingRow
            label="Color placement"
            help={help("Color the foreground, background, or half-blocks.")}
          >
            <select
              aria-label="Color placement"
              value={config.renderMode ?? 0}
              disabled={disabled}
              onChange={(event) => updateConfig({ renderMode: Number(event.target.value) })}
            >
              {renderModeChoices.map(([value, label]) => (
                <option key={value} value={value}>
                  {label}
                </option>
              ))}
            </select>
          </SettingRow>
          <SettingRow
            label="Color filter"
            help={help(
              getOptionHelp(mode, "color-filter") ??
                "Tint the output with a color or a cycling rainbow.",
            )}
          >
            <select
              aria-label="Color filter"
              value={config.colorFilter}
              disabled={disabled || audioVisualizationSelected}
              onChange={(event) => updateConfig({ colorFilter: event.target.value as ColorFilter })}
            >
              {colorFilterChoices.map(([value, label]) => (
                <option key={value} value={value}>
                  {label}
                </option>
              ))}
            </select>
          </SettingRow>
          <SettingRow
            label="Palette"
            help={help("Choose a palette or select Custom to edit characters.")}
          >
            <select
              aria-label="Palette"
              id={paletteSelectId}
              value={
                renderer === "glyph" && !config.paletteExplicit && config.palette === "standard"
                  ? "glyph-default"
                  : config.palette
              }
              disabled={disabled}
              onChange={(event) => {
                if (paletteTimerRef.current !== null) {
                  clearTimeout(paletteTimerRef.current);
                  paletteTimerRef.current = null;
                  pendingPaletteRef.current = null;
                  setPaletteDraft(config.paletteChars ?? DEFAULT_PALETTE_CHARS);
                }
                if (event.target.value === "glyph-default") {
                  updateConfig({ palette: "standard", paletteExplicit: false });
                } else
                  updateConfig({ palette: event.target.value as Palette, paletteExplicit: true });
              }}
            >
              {renderer === "glyph" && (
                <option value="glyph-default">Glyph default (95 ASCII)</option>
              )}
              {paletteChoices.map(([value, label]) => (
                <option key={value} value={value}>
                  {label}
                </option>
              ))}
            </select>
          </SettingRow>
          <SettingRow
            label="Palette characters"
            help={help("Select Custom in Palette to edit characters from darkest to brightest.")}
          >
            <textarea
              aria-label="Palette characters"
              id={paletteInputId}
              rows={2}
              value={paletteValue}
              disabled={disabled || config.palette !== "custom"}
              onChange={(event) => updatePaletteDraft(event.target.value)}
              onBlur={() => {
                if (paletteTimerRef.current === null) return;
                clearTimeout(paletteTimerRef.current);
                paletteTimerRef.current = null;
                pendingPaletteRef.current = null;
                if (paletteDraft) {
                  updateConfig({
                    palette: "custom",
                    paletteExplicit: true,
                    paletteChars: paletteDraft,
                  });
                } else setPaletteDraft(configRef.current.paletteChars ?? DEFAULT_PALETTE_CHARS);
              }}
            />
          </SettingRow>
        </SettingSection>
        <SettingSection title="Effects">
          {toggle(
            "Animation",
            getOptionHelp(mode, "matrix") ?? "Show an animation or an audio visualization.",
            !!config.animationEnabled,
            () =>
              updateConfig({
                animationEnabled: !config.animationEnabled,
                matrixRain: !config.animationEnabled && (config.animation ?? "matrix") === "matrix",
                colorFilter:
                  !config.animationEnabled &&
                  (config.animation === "waveform" || config.animation === "fft")
                    ? "none"
                    : config.colorFilter,
              }),
          )}
          {config.animationEnabled && (
            <SettingRow
              label="Animation style"
              help={help("Choose an animation or audio visualization.")}
            >
              <select
                aria-label="Animation style"
                value={config.animation ?? "matrix"}
                disabled={disabled}
                onChange={(event) =>
                  updateConfig({
                    animation: event.target.value as Animation,
                    matrixRain: event.target.value === "matrix",
                    colorFilter:
                      event.target.value === "waveform" || event.target.value === "fft"
                        ? "none"
                        : config.colorFilter,
                  })
                }
              >
                <option value="matrix">Matrix Digital Rain</option>
                {showAudioAnimations && <option value="waveform">Audio Waveform</option>}
                {showAudioAnimations && <option value="fft">Audio Fast Fourier Transform</option>}
              </select>
            </SettingRow>
          )}
          <SettingRow
            label="Zalgo"
            help={help(
              "Add combining marks to the output. Higher levels produce a stronger effect.",
            )}
          >
            <select
              aria-label="Zalgo"
              value={config.zalgo ?? 0}
              disabled={disabled}
              onChange={(event) => updateConfig({ zalgo: Number(event.target.value) })}
            >
              <option value={0}>Off</option>
              {Array.from({ length: 10 }, (_, index) => (
                <option value={index + 1} key={index}>
                  Level {index + 1}
                  {index === 6 ? " (default)" : ""}
                </option>
              ))}
            </select>
          </SettingRow>
        </SettingSection>
      </div>
    </div>
  );
}
