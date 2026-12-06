import {
  AudioSource,
  ColorFilter,
  ColorMode,
  defaultPalettes,
  paletteTypes,
  RenderMode,
  TextRenderer,
  type Palette,
} from "./catalog";

export * from "./catalog";

/** The glyph renderer's default atlas covers printable ASCII, from space to tilde. */
export const defaultGlyphPalette = Array.from({ length: 95 }, (_, index) =>
  String.fromCharCode(index + 32),
).join("");

export const defaultBrowserSettings = {
  colorMode: "truecolor",
  colorFilter: "none",
  palette: "standard",
  renderer: "glyph",
  stabilize: true,
  renderMode: RenderMode.Foreground,
  paletteChars: defaultPalettes.standard,
} as const;

/** Values accepted by the native options registry. */
export type OptionValue = number | string | boolean;
export type OptionValues = Readonly<Record<string, OptionValue>>;
export interface OptionsSnapshot {
  revision: number;
  values: OptionValues;
}
/** Shared Embind options interface, implemented by each browser WASM module. */
export interface OptionsBindings {
  OptionsBinding: {
    revision(): number;
    read(): OptionsSnapshot | null;
    patch(values: OptionValues, expectedRevision: number): number;
  };
}
const paletteNames = new Map<number, Palette>([
  [0, "standard"],
  ...Object.entries(paletteTypes).map(
    ([name, value]) => [value, name as Palette] as const,
  ),
]);

export function paletteName(type: number): Palette {
  const name = paletteNames.get(type);
  if (!name) throw new Error(`Invalid palette type: ${type}`);
  return name;
}

/** The native options buffer reserves one byte for its terminator. */
export const MAX_CUSTOM_PALETTE_BYTES = 255;

/** Validate a patch before it is submitted to the atomic native options API. */
export function validateOptions(values: OptionValues): void {
  const enums: Record<string, readonly number[]> = {
    color_mode: Object.values(ColorMode),
    render_mode: Object.values(RenderMode),
    color_filter: Object.values(ColorFilter),
    renderer: Object.values(TextRenderer),
    palette_type: [0, ...Object.values(paletteTypes)],
    audio_source: Object.values(AudioSource),
  };
  for (const [name, valid] of Object.entries(enums)) {
    if (
      Object.hasOwn(values, name) &&
      !valid.includes(values[name] as number)
    ) {
      throw new Error(`Invalid ${name}: ${String(values[name])}`);
    }
  }
  if (Object.hasOwn(values, "palette_custom")) {
    const palette = values["palette_custom"];
    if (typeof palette !== "string") {
      throw new Error("Custom palette must be a string");
    }
    if (Array.from(palette).length > 1024) {
      throw new Error("Custom palette cannot exceed 1024 characters");
    }
    if (new TextEncoder().encode(palette).length > MAX_CUSTOM_PALETTE_BYTES) {
      throw new Error(
        `Custom palette cannot exceed ${MAX_CUSTOM_PALETTE_BYTES} UTF-8 bytes`,
      );
    }
  }
}
/** Applies a validated patch to the native options state atomically. */
export class Options {
  constructor(private readonly bindings: OptionsBindings) {}
  read(): OptionsSnapshot {
    const snapshot = this.bindings.OptionsBinding.read();
    if (snapshot === null) throw new Error("Unable to read renderer options");
    validateOptions(snapshot.values);
    return snapshot;
  }
  patch(values: OptionValues, expectedRevision = -1): OptionsSnapshot {
    validateOptions(values);
    // Keep the explicit palette decision last in the serialized record. Native
    // palette and custom-character edits imply explicit selection while they
    // are applied; the explicit flag is the caller's final decision.
    const explicitPalette = values["palette_explicit"];
    let patchValues: Readonly<Record<string, OptionValue>> = values;
    if (explicitPalette !== undefined) {
      const orderedPatch: Record<string, OptionValue> = {};
      for (const [name, value] of Object.entries(values)) {
        if (name !== "palette_explicit") orderedPatch[name] = value;
      }
      orderedPatch["palette_explicit"] = explicitPalette;
      patchValues = orderedPatch;
    }
    const code = this.bindings.OptionsBinding.patch(
      patchValues,
      expectedRevision,
    );
    if (code !== 0) {
      throw new Error(
        `Settings update rejected (${code}); refresh the settings and retry.`,
      );
    }
    return this.read();
  }
  palette(name: string, characters?: string): void {
    if (!Object.hasOwn(paletteTypes, name)) {
      throw new Error(`Invalid palette: ${name}`);
    }
    const type = paletteTypes[name as Palette];
    this.patch(
      characters === undefined
        ? { palette_type: type }
        : { palette_type: type, palette_custom: characters },
    );
  }
}
