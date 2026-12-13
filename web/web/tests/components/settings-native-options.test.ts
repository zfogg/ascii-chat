import { ColorFilter, ColorMode, paletteTypes, RenderMode, TextRenderer } from "ascii-chat/options";
import { describe, expect, it } from "vite-plus/test";
import {
  optionsPatchFromSettings,
  settingsStateFromOptions,
} from "../../../packages/ascii-chat/src/settings/settingsOptions";

describe("settings modal native options", () => {
  it("maps native names and numeric enum values to controls and back", () => {
    const options = {
      width: 80,
      height: 24,
      fps: 30,
      color_mode: ColorMode.Ansi256,
      color_filter: ColorFilter.Cyan,
      renderer: TextRenderer.Luminance,
      render_mode: RenderMode.HalfBlock,
      palette_type: paletteTypes.braille,
      palette_explicit: true,
      face_follow: true,
      flip_x: true,
    };
    const state = settingsStateFromOptions(options);
    expect(state).toMatchObject({
      targetFps: 30,
      colorMode: "256",
      colorFilter: "cyan",
      renderer: "luminance",
      renderMode: RenderMode.HalfBlock,
      palette: "braille",
      faceFollow: true,
      flipX: true,
    });
    const patch = optionsPatchFromSettings(state, {
      ...state,
      targetFps: 45,
      colorMode: "truecolor",
      palette: "custom",
      paletteChars: " .#",
      faceFollow: false,
    });
    expect(patch).toEqual({
      fps: 45,
      color_mode: ColorMode.Truecolor,
      palette_type: paletteTypes.custom,
      palette_custom: " .#",
      face_follow: false,
    });
    expect({ ...options, ...patch }).toMatchObject({
      color_filter: ColorFilter.Cyan,
      renderer: TextRenderer.Luminance,
      fps: 45,
    });
  });

  it("retains the selected animation when disabled and emits a native patch", () => {
    const initial = settingsStateFromOptions({ waveform: true });
    const disabled = { ...initial, animationEnabled: false };
    expect(optionsPatchFromSettings(initial, disabled)).toEqual({
      matrix_rain: false,
      waveform: false,
      fft: false,
    });
    const restored = settingsStateFromOptions(
      { waveform: false, fft: false, matrix_rain: false },
      disabled,
    );
    expect(restored.animation).toBe("waveform");
    expect(optionsPatchFromSettings(restored, { ...restored, animationEnabled: true })).toEqual({
      matrix_rain: false,
      waveform: true,
      fft: false,
    });
  });

  it("supplies a valid palette when selecting custom from an empty native palette", () => {
    const initial = settingsStateFromOptions({ palette_custom: "" });
    const patch = optionsPatchFromSettings(initial, { ...initial, palette: "custom" });
    expect(patch.palette_type).toBe(paletteTypes.custom);
    expect(typeof patch.palette_custom).toBe("string");
    expect((patch.palette_custom as string).length).toBeGreaterThan(0);
  });
});
