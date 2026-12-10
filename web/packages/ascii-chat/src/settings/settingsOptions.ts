import {
  type AsciiChatOptions,
  colorFilterValues,
  ColorMode,
  colorModeValues,
  defaultBrowserSettings,
  type OptionValue,
  paletteName,
  paletteTypes,
  RenderMode,
  TextRenderer,
} from "../options.js";
import type {
  AsciiChatSettingsState,
  ColorFilter,
  ColorMode as ColorModeName,
} from "./AsciiChatSettingsModalFields.js";

const nameForValue = <T extends string>(
  values: Record<T, number>,
  value: number | undefined,
  fallback: T,
): T => (Object.entries(values).find(([, number]) => number === value)?.[0] as T | undefined) ?? fallback;

/** Present the native registry's names and numeric values as user-facing choices. */
export function settingsStateFromOptions(
  options: AsciiChatOptions,
  previous?: Pick<AsciiChatSettingsState, "animation">,
): AsciiChatSettingsState {
  const animation = options.waveform
    ? "waveform"
    : options.fft
    ? "fft"
    : options.matrix_rain
    ? "matrix"
    : (previous?.animation ?? "matrix");
  return {
    width: options.width ?? 0,
    height: options.height ?? 0,
    targetFps: options.fps ?? 60,
    colorMode: nameForValue(
      colorModeValues,
      options.color_mode,
      defaultBrowserSettings.colorMode,
    ) as ColorModeName,
    colorFilter: nameForValue(
      colorFilterValues,
      options.color_filter,
      defaultBrowserSettings.colorFilter,
    ) as ColorFilter,
    palette: options.palette_type === undefined
      ? defaultBrowserSettings.palette
      : paletteName(options.palette_type),
    renderer: options.renderer === TextRenderer.Luminance ? "luminance" : "glyph",
    stabilize: options.stabilize ?? defaultBrowserSettings.stabilize,
    paletteExplicit: options.palette_explicit ?? false,
    paletteChars: options.palette_custom ?? defaultBrowserSettings.paletteChars,
    matrixRain: options.matrix_rain ?? false,
    animationEnabled: !!(options.matrix_rain || options.waveform || options.fft),
    animation,
    zalgo: options.zalgo ?? 0,
    faceFollow: options.face_follow ?? false,
    flipX: options.flip_x ?? false,
    flipY: options.flip_y ?? false,
    renderMode: options.render_mode ?? RenderMode.Foreground,
  };
}

/** Only submit edited writable fields; an options snapshot can include read-only metadata. */
export function optionsPatchFromSettings(
  previous: AsciiChatSettingsState,
  next: AsciiChatSettingsState,
): AsciiChatOptions {
  const patch: Record<string, OptionValue> = {};
  if (next.width !== previous.width) patch["width"] = next.width;
  if (next.height !== previous.height) patch["height"] = next.height;
  if (next.targetFps !== previous.targetFps) patch["fps"] = next.targetFps;
  if (next.colorMode !== previous.colorMode) {
    patch["color_mode"] = colorModeValues[next.colorMode] ?? ColorMode.Auto;
  }
  if (next.colorFilter !== previous.colorFilter) {
    patch["color_filter"] = colorFilterValues[next.colorFilter];
  }
  if (next.renderMode !== previous.renderMode) {
    patch["render_mode"] = next.renderMode ?? RenderMode.Foreground;
  }
  if (next.renderer !== previous.renderer) {
    patch["renderer"] = next.renderer === "luminance" ? TextRenderer.Luminance : TextRenderer.Glyph;
  }
  if (next.palette !== previous.palette) patch["palette_type"] = paletteTypes[next.palette];
  if (next.palette === "custom" && next.palette !== previous.palette && !next.paletteChars) {
    patch["palette_custom"] = defaultBrowserSettings.paletteChars;
  }
  if (next.paletteChars !== previous.paletteChars) {
    patch["palette_custom"] = next.paletteChars ?? "";
  }
  if (next.paletteExplicit !== previous.paletteExplicit) {
    patch["palette_explicit"] = next.paletteExplicit ?? false;
  }
  if (next.stabilize !== previous.stabilize) patch["stabilize"] = next.stabilize ?? true;
  if (next.faceFollow !== previous.faceFollow) patch["face_follow"] = next.faceFollow ?? false;
  if (next.flipX !== previous.flipX) patch["flip_x"] = next.flipX ?? false;
  if (next.flipY !== previous.flipY) patch["flip_y"] = next.flipY ?? false;
  if (next.zalgo !== previous.zalgo) patch["zalgo"] = next.zalgo ?? 0;
  if (
    next.animation !== previous.animation
    || next.animationEnabled !== previous.animationEnabled
  ) {
    patch["matrix_rain"] = !!next.animationEnabled && next.animation === "matrix";
    patch["waveform"] = !!next.animationEnabled && next.animation === "waveform";
    patch["fft"] = !!next.animationEnabled && next.animation === "fft";
  }
  return patch;
}
