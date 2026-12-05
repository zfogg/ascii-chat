import { expect, test } from "@playwright/test";

test("the display guide offers Braille only in the palette demo", async ({
  page,
}) => {
  await page.goto("/docs/display", { waitUntil: "domcontentloaded" });
  const paletteDemo = page.locator("section").filter({
    has: page.getByRole("heading", { name: /Built-in Palettes/ }),
  });
  await expect(
    paletteDemo.getByRole("button", { name: "Braille", exact: true }),
  ).toBeVisible();

  const rendererDemo = page.locator("section").filter({
    has: page.getByRole("heading", { name: /Character Renderer/ }),
  });
  await expect(
    rendererDemo.getByRole("button", { name: "Glyph (default)", exact: true }),
  ).toBeVisible();
  await expect(
    rendererDemo.getByRole("button", { name: "Luminance", exact: true }),
  ).toBeVisible();
  await expect(
    rendererDemo.getByRole("button", { name: /braille/i }),
  ).toHaveCount(0);
});

test("the Braille palette demo starts and renders video", async ({ page }) => {
  await page.goto("/docs/display", { waitUntil: "domcontentloaded" });
  const paletteDemo = page.locator("section").filter({
    has: page.getByRole("heading", { name: /Built-in Palettes/ }),
  });
  const braille = paletteDemo.getByRole("button", {
    name: "Braille",
    exact: true,
  });
  await braille.click();
  await paletteDemo
    .getByRole("button", { name: "Demo Video", exact: true })
    .click();

  const pause = paletteDemo.getByRole("button", { name: "Pause", exact: true });
  const startupError = paletteDemo.getByText(/^Demo failed:/);
  await expect(pause.or(startupError)).toBeVisible({ timeout: 20_000 });
  await expect(startupError).toHaveCount(0);
  await expect(braille).toHaveAttribute("aria-pressed", "true");

  await expect
    .poll(
      () =>
        paletteDemo
          .locator("canvas.ascii-canvas")
          .evaluate((element: HTMLCanvasElement) => {
            const { width, height } = element;
            const pixels = element
              .getContext("2d")
              ?.getImageData(0, 0, width, height).data;
            if (!pixels) return false;
            return pixels.some((value, index) => index % 4 !== 3 && value > 64);
          }),
      { timeout: 20_000 },
    )
    .toBe(true);
});
