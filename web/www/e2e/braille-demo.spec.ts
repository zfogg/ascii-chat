import { expect, test } from "@playwright/test";

test("the display guide demos offer Braille in both text renderers", async ({ page }) => {
  await page.goto("/docs/display", { waitUntil: "domcontentloaded" });
  await expect(page.getByRole("button", { name: "Braille", exact: true })).toBeVisible();
  await expect(page.getByRole("button", { name: "Luminance Braille", exact: true })).toBeVisible();
  await expect(page.getByRole("button", { name: "Glyph Braille", exact: true })).toBeVisible();
});
