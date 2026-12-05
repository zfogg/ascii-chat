import {
  getMirrorModule,
  runtimeOptions,
  paletteTypes,
  RenderMode,
  TextRenderer,
  isWasmReady,
  type RuntimeOptionsStore,
  type RuntimeValues,
} from "@ascii-chat/shared/wasm";
import type { BinarySettingsConfig } from "../components";
import { mapColorFilterToWasm, mapColorModeToWasm } from "../utils";
import { DEFAULT_PALETTE_CHARS } from "../utils/defaultSettings";

// Compare UI submissions with prior submissions, so an unrelated UI edit cannot
// overwrite an engine change that React has not observed yet.
const submitted = new WeakMap<RuntimeOptionsStore, RuntimeValues>();

/** A C change observed by React is already committed, even before its UI echo. */
export function acknowledgeEngineSettings(
  store: RuntimeOptionsStore,
  values: RuntimeValues,
  changed: (name: string) => boolean,
) {
  const previous = submitted.get(store);
  if (!previous) return;
  const animations = ["matrix_rain", "waveform", "fft"];
  const animationChanged = animations.some(changed);
  const next = { ...previous };
  for (const name of Object.keys(previous)) {
    if (changed(name) || (animationChanged && animations.includes(name)))
      next[name] = values[name]!;
  }
  if (values["flip_x_explicit"]) next["flip_x"] = values["flip_x"]!;
  submitted.set(store, next);
}

export function applyMirrorWasmSettings(
  settings: BinarySettingsConfig,
  mediaInput?: boolean,
): boolean {
  if (!isWasmReady()) return false;
  const module = getMirrorModule();
  if (!module) return false;
  const store = runtimeOptions(module);
  const animation = settings.animation ?? "matrix";
  const enabled = settings.animationEnabled ?? settings.matrixRain ?? false;
  const visualization =
    enabled && (animation === "waveform" || animation === "fft");
  const values: RuntimeValues = {
    color_mode: mapColorModeToWasm(settings.colorMode),
    color_filter: mapColorFilterToWasm(
      visualization ? "none" : settings.colorFilter,
    ),
    render_mode: settings.renderMode ?? RenderMode.Foreground,
    renderer_explicit: settings.rendererExplicit ?? false,
    ...(settings.rendererExplicit
      ? {
          renderer:
            settings.renderer === "glyph"
              ? TextRenderer.Glyph
              : settings.renderer === "braille"
                ? TextRenderer.Braille
                : TextRenderer.Luminance,
        }
      : {}),
    ...(settings.stabilizeExplicit
      ? { stabilize: settings.stabilize ?? true }
      : {}),
    palette_type: paletteTypes[settings.palette],
    palette_custom: settings.paletteChars || DEFAULT_PALETTE_CHARS,
    palette_explicit:
      (settings.paletteExplicit ?? false) || settings.palette !== "standard",
    matrix_rain: enabled && animation === "matrix",
    waveform: enabled && animation === "waveform",
    fft: enabled && animation === "fft",
    ...(settings.flipXExplicit ? { flip_x: settings.flipX ?? false } : {}),
    ...(mediaInput !== undefined ? { media_input: mediaInput } : {}),
    flip_y: settings.flipY ?? false,
    fps: settings.targetFps,
  };
  const previous = submitted.get(store);
  const patch = Object.fromEntries(
    Object.entries(values).filter(
      ([name, value]) => previous?.[name] !== value,
    ),
  );
  // Store the submission before notifying React through the C store.
  // Notifications can synchronously re-enter a settings effect.
  submitted.set(store, values);
  try {
    if (Object.keys(patch).length) store.applyPatch(patch);
  } catch (error) {
    if (previous) submitted.set(store, previous);
    else submitted.delete(store);
    throw error;
  }
  return true;
}

export function setMirrorWasmDimensions(cols: number, rows: number): boolean {
  if (!isWasmReady()) return false;
  const module = getMirrorModule();
  if (!module) return false;
  runtimeOptions(module).applyPatch({ width: cols, height: rows });
  return true;
}
