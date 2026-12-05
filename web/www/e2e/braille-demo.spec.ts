import { expect, test } from "@playwright/test";
import { fileURLToPath } from "node:url";

test("the display guide offers Braille in the palette and renderer demos", async ({
  page,
}) => {
  await page.context().route(/\/wasm\/mirror\.(js|wasm)$/, (route) => {
    const name = new URL(route.request().url()).pathname.split("/").at(-1)!;
    return route.fulfill({
      path: fileURLToPath(
        new URL("../../web/src/wasm/dist/" + name, import.meta.url),
      ),
      contentType: name.endsWith(".wasm")
        ? "application/wasm"
        : "text/javascript",
    });
  });
  await page.goto("/docs/display", { waitUntil: "domcontentloaded" });
  const demo = page.locator("section").filter({
    has: page.getByRole("heading", { name: /ASCII Palettes/ }),
  });
  const braille = demo.getByRole("button", { name: "Braille", exact: true });
  await expect(
    page.getByRole("button", { name: "Braille", exact: true }),
  ).toHaveCount(2);
  await braille.click();
  await demo.getByRole("button", { name: "Demo Video", exact: true }).click();
  await expect
    .poll(
      () =>
        demo.locator("canvas").evaluate((canvas: HTMLCanvasElement) => {
          const context = canvas.getContext("2d");
          if (!context || !canvas.width || !canvas.height) return false;
          const { data } = context.getImageData(
            0,
            0,
            canvas.width,
            canvas.height,
          );
          return data.some((value, index) => index % 4 !== 3 && value > 32);
        }),
      { timeout: 20_000 },
    )
    .toBe(true);
});
