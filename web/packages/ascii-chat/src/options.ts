import {
  AudioSource,
  ColorFilter,
  ColorMode,
  defaultPalettes,
  MAX_CUSTOM_PALETTE_BYTES,
  type Palette,
  paletteTypes,
  RenderMode,
  TextRenderer,
} from "./catalog";

export * from "./catalog";
export * from "./codecs";

/** The glyph renderer's default atlas covers printable ASCII, from space to tilde. */
export const defaultGlyphPalette = Array.from({ length: 95 }, (_, index) => String.fromCharCode(index + 32)).join("");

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
/**
 * Native option names and numeric enums shared by libasciichat WASM modules.
 * Known fields follow runtime_fields in lib/options/rcu.c; the index signature
 * also permits registry aliases and options added by newer compatible modules.
 */
export type AsciiChatOptions =
  & Readonly<Record<string, OptionValue>>
  & Partial<{
    width: number;
    height: number;
    max_clients: number;
    compression_level: number;
    reconnect_attempts: number;
    microphone_index: number;
    speakers_index: number;
    discovery_port: number;
    port: number;
    fps: number;
    color_mode: ColorMode;
    color_filter: ColorFilter;
    render_mode: RenderMode;
    zalgo: number;
    log_level: number;
    palette_type: (typeof paletteTypes)[Palette] | 0;
    no_compress: boolean;
    encode_audio: boolean;
    flip_x: boolean;
    media_input: boolean;
    flip_y: boolean;
    face_follow: boolean;
    test_pattern: boolean;
    no_audio_mixer: boolean;
    show_capabilities: boolean;
    force_utf8: boolean;
    audio_enabled: boolean;
    audio_analysis_enabled: boolean;
    audio_no_playback: boolean;
    stabilize: boolean;
    renderer: TextRenderer;
    palette_explicit: boolean;
    stretch: boolean;
    snapshot_mode: boolean;
    strip_ansi: boolean;
    quiet: boolean;
    encrypt_enabled: boolean;
    no_encrypt: boolean;
    discovery: boolean;
    discovery_expose_ip: boolean;
    discovery_insecure: boolean;
    lan_discovery: boolean;
    no_mdns_advertise: boolean;
    prefer_webrtc: boolean;
    no_webrtc: boolean;
    webrtc_skip_stun: boolean;
    webrtc_bind_address: string;
    webrtc_relay_only: boolean;
    webrtc_disable_turn: boolean;
    enable_upnp: boolean;
    require_server_identity: boolean;
    require_client_identity: boolean;
    require_server_verify: boolean;
    require_client_verify: boolean;
    palette_custom_set: boolean;
    media_loop: boolean;
    media_from_stdin: boolean;
    auto_width: boolean;
    auto_height: boolean;
    splash_screen: boolean;
    status_screen: boolean;
    matrix_rain: boolean;
    audio_source: AudioSource;
    waveform: boolean;
    fft: boolean;
    fps_counter: boolean;
    address: string;
    address6: string;
    encrypt_key: string;
    password: string;
    encrypt_keyfile: string;
    server_key: string;
    client_keys: string;
    discovery_server: string;
    discovery_service_key: string;
    discovery_database_path: string;
    log_file: string;
    media_file: string;
    media_url: string;
    palette_custom: string;
    stun_servers: string;
    turn_servers: string;
    turn_username: string;
    turn_credential: string;
    turn_secret: string;
    session_string: string;
    snapshot_delay: number;
    microphone_sensitivity: number;
    speakers_volume: number;
  }>;
/** @deprecated Use AsciiChatOptions. */
export type OptionValues = AsciiChatOptions;
export interface OptionsSnapshot {
  revision: number;
  values: AsciiChatOptions;
}
/** Shared Embind options interface, implemented by each browser WASM module. */
export interface OptionsBindings {
  OptionsBinding: {
    revision(): number;
    read(): OptionsSnapshot | null;
    patch(values: AsciiChatOptions, expectedRevision: number): number;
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

/** Validate a patch before it is submitted to the atomic native options API. */
export function validateOptions(values: AsciiChatOptions): void {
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
      Object.hasOwn(values, name)
      && !valid.includes(values[name] as number)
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
  patch(values: AsciiChatOptions, expectedRevision = -1): OptionsSnapshot {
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
