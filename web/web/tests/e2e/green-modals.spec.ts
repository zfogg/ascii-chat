import { expect, test } from "@playwright/test";

test("device previews start only when requested", async ({ page }) => {
  await page.addInitScript(() => {
    const media = navigator.mediaDevices;
    const original = media.getUserMedia.bind(media);
    const requests: MediaStreamConstraints[] = [];
    Object.assign(window, { previewRequests: requests });
    media.getUserMedia = (constraints) => {
      requests.push(constraints ?? {});
      return original(constraints);
    };
  });
  await page.goto("/mirror");
  await expect(page.getByText("Failed to load WASM module")).toHaveCount(0);
  await page.getByRole("button", { name: "Device setup", exact: true }).click();
  const dialog = page.getByRole("dialog", { name: "Device setup" });
  await expect(dialog).toBeVisible();
  for (const name of [
    "Camera",
    "Fast camera exposure",
    "Video encoding",
    "Speakers",
    "Microphone layout",
    "First microphone input",
    "Microphone",
  ]) {
    const help = dialog.getByRole("button", { name: `${name} help`, exact: true });
    await help.focus();
    const id = await help.getAttribute("aria-describedby");
    await expect(page.locator(`[id="${id}"]`)).toBeVisible();
  }
  const requests = () =>
    page.evaluate(
      () => (window as unknown as { previewRequests: MediaStreamConstraints[] }).previewRequests,
    );
  await expect.poll(async () => (await requests()).length).toBe(0);
  const camera = dialog.getByRole("combobox", { name: "Camera", exact: true });
  if (await camera.isEnabled()) await camera.selectOption({ index: 0 });
  const microphone = dialog.getByRole("combobox", { name: "Microphone", exact: true });
  if (await microphone.isEnabled()) await microphone.selectOption({ index: 0 });
  expect(await requests()).toHaveLength(0);
  await dialog.getByRole("button", { name: "Test camera", exact: true }).click();
  await expect
    .poll(async () => (await requests()).filter((request) => !!request.video).length)
    .toBeGreaterThan(0);
  expect((await requests()).filter((request) => !!request.audio)).toHaveLength(0);
  await dialog.getByRole("button", { name: "Test microphone", exact: true }).click();
  await expect
    .poll(async () => (await requests()).filter((request) => !!request.audio).length)
    .toBeGreaterThan(0);
  await expect(dialog.getByRole("button", { name: "Stop test" })).toBeVisible();
  await dialog.getByRole("button", { name: "Stop test" }).click();
  await expect(dialog.getByRole("button", { name: "Test microphone" })).toBeVisible();
  await dialog.getByRole("button", { name: "Done", exact: true }).click();
  await expect(dialog).toBeHidden();
});

test("settings modal exposes wrapping palette and accessible switches", async ({ page }) => {
  await page.goto("/mirror");
  await page.getByRole("button", { name: "Settings", exact: true }).click();
  const dialog = page.getByRole("dialog", { name: "Settings" });
  await expect(dialog).toBeVisible();
  const help = dialog.getByRole("button", { name: "Width help" });
  await help.focus();
  const helpId = await help.getAttribute("aria-describedby");
  const tooltip = page.locator(`[id="${helpId}"]`);
  await expect(tooltip).toBeVisible();
  await expect(tooltip).toContainText("Width in character columns");
  expect(
    await tooltip.evaluate((element) => {
      const bounds = element.getBoundingClientRect();
      return (
        document.elementFromPoint(
          bounds.left + bounds.width / 2,
          bounds.top + bounds.height / 2,
        ) === element
      );
    }),
  ).toBe(true);
  await dialog.getByLabel("Palette", { exact: true }).selectOption("custom");
  const palette = dialog.getByLabel("Palette characters", { exact: true });
  await palette.fill(" .:-=+*#%@ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789");
  expect(await palette.evaluate((node) => node.tagName)).toBe("TEXTAREA");
  expect(await palette.evaluate((node) => node.scrollWidth <= node.clientWidth)).toBe(true);
  await expect(dialog.getByRole("switch", { name: "Reduce flicker" })).toHaveAttribute(
    "aria-checked",
    "true",
  );
  await dialog.getByRole("switch", { name: "Reduce flicker" }).click();
  await expect(dialog.getByRole("switch", { name: "Reduce flicker" })).toHaveAttribute(
    "aria-checked",
    "false",
  );
  await dialog.getByRole("button", { name: "Done" }).click();
  await expect(dialog).toBeHidden();
});

test("settings labels fit on a narrow screen", async ({ page }) => {
  await page.setViewportSize({ width: 320, height: 720 });
  await page.goto("/mirror");
  await page.getByRole("button", { name: "Settings", exact: true }).click();
  const dialog = page.getByRole("dialog", { name: "Settings" });
  await expect(dialog).toBeVisible();
  const badLabels = await dialog.locator(".setting-caption > span").evaluateAll((labels) =>
    labels
      .filter((label) => {
        const row = label.closest(".setting-row, .setting-range-head")!.getBoundingClientRect();
        const box = label.getBoundingClientRect();
        return box.right > row.right || box.left < row.left;
      })
      .map((label) => label.textContent),
  );
  expect(badLabels).toEqual([]);
  await dialog.getByRole("button", { name: "Done" }).click();
  await page.getByRole("button", { name: "Device setup", exact: true }).click();
  const deviceDialog = page.getByRole("dialog", { name: "Device setup" });
  const badDeviceLabels = await deviceDialog.locator(".device-caption").evaluateAll((captions) =>
    captions
      .filter((caption) => {
        const row = caption.parentElement!.getBoundingClientRect();
        const box = caption.getBoundingClientRect();
        const text = caption.querySelector("label, :scope > span")!.getBoundingClientRect();
        return box.right > row.right || text.height > 20;
      })
      .map((caption) => caption.textContent),
  );
  expect(badDeviceLabels).toEqual([]);
});

for (const theme of ["light", "dark"] as const) {
  test(`package settings ${theme} theme applies yellow accents and remains interactive`, async ({
    page,
  }) => {
    await page.goto(`/tests/e2e/modal-harness.html?modal=settings-${theme}`);
    await page.getByRole("button", { name: "Open modal" }).click();
    const dialog = page.getByRole("dialog", { name: "Settings" });
    await expect(dialog).toBeVisible();
    const panel = dialog.locator(".settings-modal");
    await expect(panel).toHaveCSS(
      "background-color",
      theme === "light" ? "rgb(255, 255, 255)" : "rgb(9, 9, 9)",
    );
    expect(
      await panel.evaluate((node) =>
        getComputedStyle(node).getPropertyValue("--ascii-chat-accent").trim(),
      ),
    ).toBe(theme === "light" ? "#a57800" : "#f5cb36");
    const toggle = dialog.getByRole("switch", { name: "Reduce flicker" });
    const checked = await toggle.getAttribute("aria-checked");
    await toggle.click();
    await expect(toggle).toHaveAttribute("aria-checked", checked === "true" ? "false" : "true");
    const nativeOptions = page.getByTestId("native-options");
    await expect
      .poll(async () => JSON.parse((await nativeOptions.textContent())!))
      .toMatchObject({
        fps: 60,
        color_mode: 3,
        stabilize: checked !== "true",
      });
    expect(JSON.parse((await nativeOptions.textContent())!)).not.toHaveProperty("colorMode");
    await expect
      .poll(async () => JSON.parse((await page.getByTestId("native-patch").textContent())!))
      .toEqual({ stabilize: checked !== "true" });
  });
}

test("package crypto modal leaves URL and storage to its consumer by default", async ({ page }) => {
  await page.goto("/tests/e2e/modal-harness.html?modal=crypto");
  const initialUrl = page.url();
  await page.getByRole("button", { name: "Open modal" }).click();
  const dialog = page.getByRole("dialog", { name: "Crypto" });
  await expect(dialog).toBeVisible();
  const toggle = dialog.getByRole("switch", { name: "Require authentication" });
  await expect(toggle).toHaveAttribute("aria-checked", "true");
  await toggle.click();
  await expect(toggle).toHaveAttribute("aria-checked", "false");
  expect(page.url()).toBe(initialUrl);
  expect(await page.evaluate(() => sessionStorage.getItem("ascii-chat.crypto-draft"))).toBeNull();
});

test("package settings preserve native animation selection when toggled", async ({ page }) => {
  await page.goto("/tests/e2e/modal-harness.html?modal=settings-dark");
  await page.getByRole("button", { name: "Open modal" }).click();
  const dialog = page.getByRole("dialog", { name: "Settings" });
  const animation = dialog.getByRole("switch", { name: "Animation" });
  await animation.click();
  await dialog.getByLabel("Animation style", { exact: true }).selectOption("waveform");
  await animation.click();
  await dialog.getByRole("button", { name: "Done" }).click();
  await page.getByRole("button", { name: "Open modal" }).click();
  await animation.click();
  await expect(dialog.getByLabel("Animation style", { exact: true })).toHaveValue("waveform");
  await expect
    .poll(async () => JSON.parse((await page.getByTestId("native-patch").textContent())!))
    .toEqual({ matrix_rain: false, waveform: true, fft: false });
});

test("package settings update face follow through native options", async ({ page }) => {
  await page.goto("/tests/e2e/modal-harness.html?modal=settings-dark");
  await page.getByRole("button", { name: "Open modal" }).click();
  const follow = page
    .getByRole("dialog", { name: "Settings" })
    .getByRole("switch", { name: "Face follow" });
  await expect(follow).toHaveAttribute("aria-checked", "false");
  await follow.click();
  await expect(follow).toHaveAttribute("aria-checked", "true");
  await expect
    .poll(async () => JSON.parse((await page.getByTestId("native-patch").textContent())!))
    .toEqual({ face_follow: true });
});

test("client settings use shared context and persist their option changes", async ({ page }) => {
  await page.goto("/client");
  await page.getByRole("button", { name: "Settings", exact: true }).click();
  const follow = page
    .getByRole("dialog", { name: "Settings" })
    .getByRole("switch", { name: "Face follow" });
  await follow.click();
  await expect(follow).toHaveAttribute("aria-checked", "true");
  await expect(page).toHaveURL(/faceFollow=true/);
});
