import { expect, test } from "@playwright/test";
import { readFileSync } from "node:fs";

const protectedOpenPgpFixture = {
  armor: new URL("../../../../tests/fixtures/openpgp/secret.asc", import.meta.url),
  binary: new URL("../../../../tests/fixtures/openpgp/secret.pgp", import.meta.url),
  passphrase: "ascii-chat-fixture",
};

test("Crypto header and modal lock and unlock the identity selected by the URL", async ({ page }) => {
  const contents = readFileSync(protectedOpenPgpFixture.armor, "utf8").trim();
  const binary = readFileSync(protectedOpenPgpFixture.binary).toString("base64");
  await page.addInitScript(({ contents, binary }) => {
    localStorage.setItem(
      "ascii-chat.crypto-settings.v1",
      JSON.stringify({
        authenticationEnabled: true,
        activePrivateKeyId: "other",
        privateKeys: [
          { id: "other", name: "Other identity", contents, protectedOpenPgp: true },
          {
            id: "chosen",
            name: "URL identity",
            contents: `ascii-chat:openpgp-binary-base64:${binary}`,
            protectedOpenPgp: true,
          },
        ],
      }),
    );
  }, { contents, binary });

  const unlock = page.getByRole("button", { name: "Unlock active key: URL identity" });
  const lock = page.getByRole("button", { name: "Lock active key: URL identity" });
  const table = page.getByRole("table", { name: "Private keys" });
  const chosen = table.getByRole("row").filter({ hasText: "URL identity" });
  const other = table.getByRole("row").filter({ hasText: "Other identity" });
  const close = page.getByRole("button", { name: "Close", exact: true });
  async function enterPassphrase(name: string) {
    const input = page.getByLabel(`OpenPGP passphrase for ${name}`);
    await expect(input).toBeFocused();
    await input.fill(protectedOpenPgpFixture.passphrase);
    await page.getByRole("button", { name: "Unlock for this session" }).click();
  }

  await page.goto("/client?activePrivateKeyId=chosen");
  await expect(page.getByRole("dialog")).toHaveCount(0);
  await unlock.click();
  await expect(chosen.getByRole("button", { name: "Active", exact: true })).toBeDisabled();
  await enterPassphrase("URL identity");
  await expect(chosen).toContainText("UNLOCKED");
  await expect(other).toContainText(/\bLOCKED\b/);
  await other.getByRole("button", { name: "Unlock key", exact: true }).click();
  await enterPassphrase("Other identity");
  await expect(other).toContainText("UNLOCKED");
  await close.click();
  await lock.click();
  await expect(unlock).toBeVisible();
  await unlock.click();
  await expect(chosen).toContainText(/\bLOCKED\b/);
  await expect(other).toContainText("UNLOCKED");
  await enterPassphrase("URL identity");
  await chosen.getByRole("button", { name: "Lock key", exact: true }).click();
  await expect(chosen.getByRole("button", { name: "Unlock key", exact: true })).toBeVisible();
  await expect(other).toContainText("UNLOCKED");
  await close.click();
  await expect(unlock).toBeVisible();
});
