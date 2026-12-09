import { expect, test } from "@playwright/test";

for (const transport of ["WebSocket", "WebRTC"]) {
  test(`returns the native ACIP ping over ${transport}`, async ({ page }) => {
    const errors: Error[] = [];
    page.on("pageerror", (error) => errors.push(error));
    await page.goto("/");
    const wasm = page.waitForResponse((response) => response.url().includes("/client.wasm") && response.ok());
    await page.getByRole("button", { name: `Test ${transport}` }).click();
    await expect(page.getByLabel("Loopback result")).toHaveText(`${transport} returned all 22 ACIP bytes`);
    await wasm;
    expect(errors).toEqual([]);
  });
}
