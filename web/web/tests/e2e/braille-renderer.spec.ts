import { expect, test } from "./browser-fixture";

test("the mirror keeps Braille available with either text renderer", async ({
  page,
}) => {
  await page.goto("/mirror?test");
  await page.getByRole("button", { name: "Settings", exact: true }).click();
  const palette = page.getByLabel("Palette", { exact: true });
  const renderer = page.getByLabel("Text Art Render Algorithm", {
    exact: true,
  });
  await renderer.selectOption("luminance");
  await palette.selectOption("braille");
  await expect(renderer).toHaveValue("luminance");
  await expect(
    page.getByLabel("Palette characters", { exact: true }),
  ).toHaveValue("⠀⠁⢁⢑⢕⢝⣝⣟⣿");
  await renderer.selectOption("glyph");
  await expect(palette).toHaveValue("braille");
  await expect(
    page.getByLabel("Palette characters", { exact: true }),
  ).toHaveValue(/^[\u2800-\u28ff]{83}$/u);
  await expect(renderer.locator("option")).toHaveCount(2);
});

test("both native WASM algorithms emit Braille", async ({ page }) => {
  await page.goto("/mirror?test");
  const frames = await page.evaluate(async () => {
    const { default: create } = await import(
      /* @vite-ignore */ String("/wasm/mirror.js")
    );
    const wasm = await create({
      print: () => {},
      printErr: () => {},
      getRandomValue: () => crypto.getRandomValues(new Uint32Array(1))[0],
    });
    const session = new wasm.MirrorSessionBinding({ width: 40, height: 12 });
    if (!session.valid()) throw new Error("Mirror initialization failed");
    const mirror = new wasm.MirrorFrameBinding();
    try {
      const width = 80,
        height = 48;
      const pixels = new Uint8Array(width * height * 4);
      for (let y = 0; y < height; y++) {
        for (let x = 0; x < width; x++) {
          const shade = (x * 3 + (y % 4) * 30) % 256;
          pixels.set([shade, shade, shade, 255], (y * width + x) * 4);
        }
      }
      return [0, 1].map((renderer) => {
        if (
          wasm.OptionsBinding.patch(
            {
              renderer,
              palette_type: 7,
              palette_explicit: true,
              color_mode: 0,
            },
            -1,
          )
        ) {
          throw new Error("Braille settings rejected");
        }
        return mirror.convert(pixels, width, height, false) ?? "";
      });
    } finally {
      mirror.delete();
      session.close();
      session.delete();
    }
  });
  for (const frame of frames) expect(frame).toMatch(/[\u2801-\u28ff]/u);
  const luminance = frames[0]!.replace(/\x1b\[\d*b/g, "");
  expect(luminance).toMatch(/^[⠀⠁⢁⢑⢕⢝⣝⣟⣿\r\n]+$/u);
  expect(frames[1]).not.toBe(frames[0]);
});
