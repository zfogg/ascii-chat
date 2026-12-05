import { expect, test } from "@playwright/test";

test("the shared mirror renderer emits spatial Braille in every style and color mode", async ({ page }) => {
  await page.goto("/mirror?test");

  const frames = await page.evaluate(async () => {
    const { default: createModule } = await import(
      /* @vite-ignore */ String("/wasm/mirror.js")
    );
    const wasm = await createModule({
      print: () => {},
      printErr: () => {},
      getRandomValue: () => crypto.getRandomValues(new Uint32Array(1))[0],
    });
    const session = new wasm.MirrorSessionBinding({ width: 40, height: 12 });
    if (!session.valid()) {
      throw new Error("Cannot initialize the mirror renderer");
    }
    const mirror = new wasm.MirrorFrameBinding();
    try {
      const width = 80;
      const height = 48;
      const rgba = new Uint8Array(width * height * 4);
      for (let y = 0; y < height; y++) {
        for (let x = 0; x < width; x++) {
          // Each 2×4 cell has only its upper-left or lower-right dot lit.
          const active = x < width / 2
            ? x % 2 === 0 && y % 4 === 0
            : x % 2 === 1 && y % 4 === 3;
          const offset = (y * width + x) * 4;
          rgba.set(
            [active ? 255 : 0, active ? 255 : 0, active ? 255 : 0, 255],
            offset,
          );
        }
      }
      const results: { style: number; color: number; text: string }[] = [];
      for (const style of [0, 1, 2]) {
        for (const color of [0, 1, 2, 3]) {
          const status = wasm.OptionsBinding.patch(
            {
              renderer: 2,
              palette_type: 7,
              palette_explicit: true,
              render_mode: style,
              color_mode: color,
              flip_x: false,
              stabilize: false,
              stretch: true,
            },
            -1,
          );
          if (status) throw new Error("Braille option patch rejected");
          results.push({
            style,
            color,
            text: mirror.convert(rgba, width, height, false) ?? "",
          });
        }
      }
      const halves = rgba.slice();
      for (let i = 0; i < halves.length; i += 4) {
        // Equal BT.601 integer luminance. Only the RGB fit sees this edge.
        halves.set((i / 4) % 2 === 0 ? [255, 0, 0, 255] : [0, 131, 0, 255], i);
      }
      const chroma = [1, 2].map((style) => {
        if (wasm.OptionsBinding.patch({ render_mode: style }, -1)) {
          throw new Error("Chroma test settings rejected");
        }
        return mirror.convert(halves, width, height, false) ?? "";
      });
      const status = wasm.OptionsBinding.patch({ matrix_rain: true }, -1);
      if (status) throw new Error("Matrix settings rejected");
      const matrix = mirror.convert(rgba, width, height, false) ?? "";
      const waveform = new Float32Array(4096);
      for (let i = 0; i < waveform.length; i++) {
        waveform[i] = Math.sin((2 * Math.PI * 440 * i) / 48000);
      }
      mirror.submitAudio(waveform, 0);
      const audio = [false, true].map((fft) => {
        if (wasm.OptionsBinding.patch({ fft }, -1)) {
          throw new Error("Audio visualization settings rejected");
        }
        return mirror.renderAudio(40, 12, 0) ?? "";
      });
      if (wasm.OptionsBinding.patch({ fft: false, render_mode: 0, stabilize: false }, -1)) {
        throw new Error("Foreground ramp settings rejected");
      }
      const ramp = rgba.slice();
      for (let i = 0; i < ramp.length; i += 4) {
        const shade = Math.floor(((i / 4) % width) * 255 / (width - 1));
        ramp.set([shade, shade, shade, 255], i);
      }
      const rampMasks = new Set((mirror.convert(ramp, width, height, false) ?? "").match(/[\u2800-\u28ff]/gu));
      return { results, chroma, matrix, audio, rampMasks: rampMasks.size };
    } finally {
      mirror.delete();
      session.close();
      session.delete();
    }
  });

  expect(frames.results).toHaveLength(12);
  expect(frames.rampMasks).toBeGreaterThanOrEqual(16);
  for (const output of frames.chroma) {
    expect(output).toContain("⡇");
    expect(output).toContain("\x1b[38;2;255;0;0m");
    expect(output).toContain("\x1b[48;2;0;131;0m");
  }
  for (const output of [frames.matrix, ...frames.audio]) {
    expect(output).toMatch(/[\u2801-\u28ff]/u);
  }
  for (const { style, color, text } of frames.results) {
    expect(text, `style=${style} color=${color}`).toContain("⠁");
    expect(text).toContain("⢀");
    expect(text.includes("\x1b[")).toBe(color !== 0);
    if (color === 3) expect(text.includes("\x1b[48;2;")).toBe(style !== 0);
  }
});

test("the mirror palette and renderer controls select and clear Braille together", async ({ page }) => {
  await page.goto("/mirror?test");
  await page.getByRole("button", { name: "Settings", exact: true }).click();
  const palette = page.getByLabel("Palette", { exact: true });
  const renderer = page.getByLabel("Text Art Render Algorithm", {
    exact: true,
  });
  await palette.selectOption("braille");
  await expect(renderer).toHaveValue("braille");
  await expect(page).not.toHaveURL(/[?&]renderer=/);
  await palette.selectOption("blocks");
  await expect(renderer).toHaveValue("glyph");
  await palette.selectOption("braille");
  await expect(renderer).toHaveValue("braille");
  await renderer.selectOption("luminance");
  await expect(palette).toHaveValue("standard");
  await expect(palette.locator("option[value=\"braille\"]")).toBeDisabled();
  await renderer.selectOption("braille");
  await expect(palette).toHaveValue("braille");
  await expect(palette).toBeDisabled();
});
