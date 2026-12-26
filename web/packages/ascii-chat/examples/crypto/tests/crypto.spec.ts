import { expect, test } from "@playwright/test";

test("inspects the fingerprint in the installed package's crypto WASM worker", async ({ page }) => {
  const errors: Error[] = [];
  page.on("pageerror", (error) => errors.push(error));
  await page.goto("/");
  const wasm = page.waitForResponse((response) => response.url().includes("/crypto.wasm") && response.ok());
  await page.getByRole("button", { name: "Inspect key" }).click();
  await expect(page.getByLabel("Inspection result")).toHaveText(
    "SHA256:0heqbqgCKuv8bFpUHhXPnbjDZ31KzWgXHoJiXEDFeb8 ascii-chat-e2e-server",
  );
  await wasm;
  expect(errors).toEqual([]);
});

test("imports public key files and rejects malformed keys", async ({ page }) => {
  await page.goto("/");
  await page.getByLabel("Import public key file").setInputFiles({
    name: "test.pub",
    mimeType: "text/plain",
    buffer: Buffer.from(
      "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIMZfWgP4Ej4hd1BWKsopS/M0ubqx8NQO8uoiZ9mPrkad file-comment",
    ),
  });
  await expect(page.getByRole("textbox", { name: "Public key", exact: true })).toHaveValue(/file-comment$/);
  await page.getByRole("button", { name: "Inspect key" }).click();
  await expect(page.getByLabel("Inspection result")).toContainText("file-comment");
  await page.getByRole("textbox", { name: "Public key", exact: true }).fill("bad key");
  await page.getByRole("button", { name: "Inspect key" }).click();
  await expect(page.getByLabel("Inspection result")).toHaveText("Invalid Ed25519 public key");
});
