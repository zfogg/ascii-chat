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
