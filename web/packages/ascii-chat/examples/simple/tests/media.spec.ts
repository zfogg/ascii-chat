import { expect, test } from "@playwright/test";

test.beforeEach(async ({ page }) => {
  await page.goto("/");
  await expect(page.getByRole("status")).toContainText("Encode:");
});

test("webcam pixels render live and through the one-shot glyph API", async ({ page }) => {
  await page.getByRole("button", { name: "Webcam" }).click();
  await expect(page.getByLabel("Live ASCII")).toHaveAttribute("data-codec", "raw");
  await page.getByRole("button", { name: "Render one frame" }).click();
  await expect(page.getByLabel("Snapshot")).toHaveText(/\S/);
  await page.getByLabel("Renderer").selectOption({ label: "Luminance" });
  await page.getByLabel("Render mode").selectOption({ label: "Half block" });
  await page.getByRole("button", { name: "Render one frame" }).click();
  await expect(page.getByLabel("Snapshot")).toHaveText(/[░▒▓▀▄█]/);
  await page.getByRole("button", { name: "Stop" }).click();
  await expect(page.getByRole("button", { name: "Render one frame" })).toBeDisabled();
});

test("screen capture feeds the same renderer", async ({ page }) => {
  // The OS picker requires interaction. Inject its result while exercising the screen branch.
  await page.evaluate(() => {
    navigator.mediaDevices.getDisplayMedia = () => navigator.mediaDevices.getUserMedia({ video: true });
  });
  await page.getByRole("button", { name: "Screen" }).click();
  await expect(page.getByLabel("Live ASCII")).toHaveAttribute("data-codec", "raw");
});

test("local video files feed the renderer", async ({ page }) => {
  const bytes = await page.evaluate(async () => {
    const canvas = document.createElement("canvas");
    canvas.width = 160;
    canvas.height = 120;
    const context = canvas.getContext("2d")!;
    const stream = canvas.captureStream(30);
    const recorder = new MediaRecorder(stream);
    const chunks: Blob[] = [];
    recorder.ondataavailable = (event) => chunks.push(event.data);
    const stopped = new Promise<void>((resolve) => recorder.onstop = () => resolve());
    recorder.start();
    for (let frame = 0; frame < 6; frame++) {
      context.fillStyle = frame % 2 ? "white" : "black";
      context.fillRect(0, 0, canvas.width, canvas.height);
      await new Promise((resolve) => setTimeout(resolve, 40));
    }
    recorder.stop();
    await stopped;
    stream.getTracks().forEach((track) => track.stop());
    return Array.from(new Uint8Array(await new Blob(chunks).arrayBuffer()));
  });
  await page.getByLabel("Video file").setInputFiles({
    name: "fixture.webm",
    mimeType: "video/webm",
    buffer: Buffer.from(bytes),
  });
  await expect(page.getByLabel("Live ASCII")).toHaveAttribute("data-codec", "raw");
});

for (const codec of ["h264", "hevc"]) {
  test(`${codec} round-trips captured pixels through WebCodecs into WASM`, async ({ page }) => {
    await page.getByRole("button", { name: "Webcam" }).click();
    await expect(page.getByLabel("Live ASCII")).toHaveAttribute("data-codec", "raw");
    await expect(page.getByRole("status")).toContainText("Encode:");
    const option = page.locator(`select option[value="${codec}"]`);
    test.skip(await option.isDisabled(), `${codec} encode and decode are required on this device`);
    await page.getByLabel("Codec").selectOption(codec);
    await expect(page.getByLabel("Live ASCII")).toHaveAttribute("data-codec", codec);
    await expect(page.getByRole("alert")).toHaveCount(0);
  });
}
