import { expect, type Page, test } from "@playwright/test";
import { existsSync } from "node:fs";
import path from "node:path";

const fixture = path.resolve(
  process.env["FACE_FOLLOW_VIDEO"]
    ?? "../../artifacts/face-follow/scenarios.mp4",
);

test.use({ viewport: { width: 1440, height: 1000 } });
const webcam = path.resolve("../../artifacts/face-follow/webcam.y4m");
test.use({
  launchOptions: {
    args: [
      "--use-fake-device-for-media-stream",
      "--use-fake-ui-for-media-stream",
      `--use-file-for-fake-video-capture=${webcam}`,
    ],
  },
});
test.describe("live webcam", () => {
  for (const path of ["track", "video"] as const) {
    test(`crops the ${path} camera path before ASCII conversion`, async ({
      page,
    }, testInfo) => {
      test.skip(!existsSync(webcam), "Generate the webcam fixture first");
      if (path === "video") {
        await page.addInitScript(() => {
          Object.defineProperty(window, "MediaStreamTrackProcessor", {
            value: undefined,
          });
        });
      }
      await page.addInitScript(() => {
        const draw = CanvasRenderingContext2D.prototype.drawImage;
        CanvasRenderingContext2D.prototype.drawImage = function(
          this: CanvasRenderingContext2D,
          ...args: [CanvasImageSource, ...number[]]
        ) {
          if (this.canvas.dataset["faceFollow"] && args.length === 9) {
            (window as unknown as Record<string, unknown>)["__faceDraw"] = Array.from(args).slice(1);
          }
          return Reflect.apply(draw, this, args);
        };
      });
      await page.goto("/mirror?faceFollow&faceFollowDebug&playing=true");
      await expect(page.locator("canvas[data-face-follow]")).toHaveCount(1, {
        timeout: 30_000,
      });
      await expect
        .poll(() => state(page).then((s) => s[8]), { timeout: 20_000 })
        .toBe(1);
      await expect
        .poll(() => state(page).then((s) => s[2]), { timeout: 15_000 })
        .toBeLessThan(0.75);
      let crop: number[] = [];
      await expect
        .poll(
          async () => {
            crop = await state(page);
            return (crop[7] ?? 0) / (crop[3] ?? 1);
          },
          { timeout: 15000 },
        )
        .toBeGreaterThan(0.55);
      const draw = await page.evaluate(
        () => (window as unknown as Record<string, number[]>)["__faceDraw"],
      );
      expect(draw).toHaveLength(8);
      // The sampled source rectangle is smaller than the camera frame, before C receives its pixels.
      expect(draw![2]! / 640).toBeLessThan(0.75);
      expect(draw![2]! / draw![3]!).toBeCloseTo(640 / 480, 2);
      // Release WASM supplies detections; the outline must reach the rendered ASCII pixels.
      const redPixels = (selector: string) =>
        page.locator(selector).evaluate((element) => {
          const canvas = element as HTMLCanvasElement;
          const pixels = canvas
            .getContext("2d")!
            .getImageData(0, 0, canvas.width, canvas.height).data;
          let count = 0;
          for (let i = 0; i < pixels.length; i += 4) {
            if (
              pixels[i]! > 200
              && pixels[i + 1]! < 40
              && pixels[i + 2]! < 40
            ) {
              count++;
            }
          }
          return count;
        });
      await expect
        .poll(() => redPixels("canvas[data-face-follow]"))
        .toBeGreaterThan(100);
      await expect
        .poll(() => redPixels("canvas.ascii-canvas"))
        .toBeGreaterThan(10);
      await page.getByRole("button", { name: "Settings", exact: true }).click();
      await expect(
        page.getByRole("button", { name: /Face Follow.*(debug|outlined)/i }),
      ).toHaveCount(0);
      await page.getByRole("button", { name: "Done", exact: true }).click();
      await expect
        .poll(() => redPixels("canvas.ascii-canvas"))
        .toBeGreaterThan(10);
      await testInfo.attach("camera-framing", {
        body: JSON.stringify({ crop, draw }),
        contentType: "application/json",
      });
      await page.screenshot({
        path: testInfo.outputPath(`browser-webcam-${path}.png`),
      });
    });
  }
});

async function state(page: Page): Promise<number[]> {
  return page
    .locator("canvas[data-face-follow]")
    .first()
    .evaluate(
      (canvas) =>
        JSON.parse(
          (canvas as HTMLCanvasElement).dataset["faceFollow"] ?? "[]",
        ) as number[],
    );
}

test("screen capture honors user-enabled Face Follow and its debug view", async ({
  page,
}, testInfo) => {
  const clip = path.resolve("../../artifacts/face-follow/seated.mp4");
  test.skip(!existsSync(clip), "Generate the moving-face fixture first");
  await page.route("**/display-face-fixture.mp4", (route) => route.fulfill({ path: clip, contentType: "video/mp4" }));
  await page.addInitScript(() => {
    navigator.mediaDevices.getDisplayMedia = async () => {
      const video = document.createElement("video");
      video.src = "/display-face-fixture.mp4";
      video.loop = true;
      video.muted = true;
      await video.play();
      return (
        video as HTMLVideoElement & { captureStream(): MediaStream }
      ).captureStream();
    };
  });
  await page.goto(
    "/mirror?faceFollow=true&faceFollowDebug=true&horizontalFlip=on",
  );
  await page.getByRole("button", { name: "Share screen", exact: true }).click();
  await expect(
    page.getByRole("button", { name: "Stop sharing", exact: true }),
  ).toBeVisible();
  await expect(page.locator("canvas[data-face-follow]")).toHaveCount(1, {
    timeout: 30000,
  });
  await expect
    .poll(() => state(page).then((sample) => sample[8]), { timeout: 20000 })
    .toBe(1);
  await expect
    .poll(() => state(page).then((sample) => sample[2]), { timeout: 20000 })
    .toBeLessThan(0.75);
  await page.getByRole("button", { name: "Settings", exact: true }).click();
  await expect(
    page.getByRole("switch", { name: "Flip horizontally" }),
  ).toHaveAttribute("aria-checked", "true");
  await expect(
    page.getByRole("switch", { name: "Face follow", exact: true }),
  ).toHaveAttribute("aria-checked", "true");
  await page.getByRole("button", { name: "Done", exact: true }).click();
  await page.screenshot({
    path: testInfo.outputPath("screen-face-follow.png"),
    fullPage: true,
  });
  await page.getByRole("button", { name: "Stop sharing", exact: true }).click();
});

async function mediaTime(page: Page): Promise<number> {
  return page
    .locator("video")
    .evaluateAll((videos) =>
      Math.max(
        ...videos.map((video) => (video as HTMLVideoElement).currentTime),
      )
    );
}

declare global {
  interface Window {
    framingSamples?: { time: number; values: number[] }[];
  }
}

async function observeFramingSamples(page: Page) {
  await page.evaluate(() => {
    const canvas = document.querySelector<HTMLCanvasElement>(
      "canvas[data-face-follow]",
    )!;
    const samples = (window.framingSamples = [] as {
      time: number;
      values: number[];
    }[]);
    new MutationObserver(() => {
      samples.push({
        time: Math.max(
          ...Array.from(
            document.querySelectorAll("video"),
            (video) => video.currentTime,
          ),
        ),
        values: JSON.parse(canvas.dataset["faceFollow"] ?? "[]") as number[],
      });
    }).observe(canvas, {
      attributes: true,
      attributeFilter: ["data-face-follow-tick"],
    });
  });
}

test("real detector follows a moving face, retains its subject, widens on loss and reacquires", async ({
  page,
}, testInfo) => {
  test.skip(
    !existsSync(fixture),
    "Run tests/scripts/create_face_follow_fixture.py first",
  );
  test.setTimeout(90_000);
  await page.goto("/mirror?faceFollow&faceFollowDebug");
  await page.getByRole("button", { name: "Done", exact: true }).click();
  await page.getByRole("button", { name: "Upload file", exact: true }).click();
  await page.getByLabel("Choose media file").setInputFiles(fixture);
  await expect(page.locator("canvas[data-face-follow]")).toHaveCount(1, {
    timeout: 30_000,
  });
  await expect
    .poll(() => state(page).then((s) => s[2]), { timeout: 15_000 })
    .toBeLessThan(0.75);
  await page.screenshot({ path: testInfo.outputPath("browser-follow.png") });
  await page.evaluate(() => {
    const canvas = document.querySelector<HTMLCanvasElement>(
      "canvas[data-face-follow]",
    )!;
    const ticks: { time: number; values: number[] }[] = [];
    (window as unknown as Record<string, unknown>)["__faceTicks"] = ticks;
    new MutationObserver(() =>
      ticks.push({
        time: Number(canvas.dataset["faceFollowTick"]),
        values: JSON.parse(canvas.dataset["faceFollow"] ?? "[]") as number[],
      })
    ).observe(canvas, {
      attributes: true,
      attributeFilter: ["data-face-follow-tick"],
    });
  });
  // Sample actual controller updates in the browser. Host RPC/screenshot latency
  // must not create holes in short acquisition/hold/grace windows.
  await observeFramingSamples(page);
  let multipleScreenshot = false;
  let lostScreenshot = false;
  while ((await mediaTime(page)) < 17.5) {
    const time = await mediaTime(page);
    const values = await state(page);
    if (!multipleScreenshot && time > 5 && (values[9] ?? 0) >= 2) {
      await page.screenshot({
        path: testInfo.outputPath("browser-multiple.png"),
      });
      multipleScreenshot = true;
    }
    if (!lostScreenshot && time > 12) {
      await page.screenshot({
        path: testInfo.outputPath("browser-full-frame-fallback.png"),
      });
      lostScreenshot = true;
    }
    await page.waitForTimeout(100);
  }
  const samples = await page.evaluate(() => window.framingSamples!);
  await testInfo.attach("framing-samples", {
    body: JSON.stringify(samples, null, 2),
    contentType: "application/json",
  });
  const multiple = samples.filter(
    (sample) => sample.time > 4.5 && sample.time < 8.5 && (sample.values[9] ?? 0) >= 2,
  );
  expect(multiple.length).toBeGreaterThan(3);
  expect(multiple.every((sample) => (sample.values[4] ?? 1) < 0.6)).toBe(true);
  const positions = samples
    .filter((sample) => sample.time < 8.5)
    .map((sample) => sample.values[0]!);
  expect(Math.max(...positions) - Math.min(...positions)).toBeGreaterThan(0.05);
  const absent = samples.filter(
    (sample) => sample.time > 11.5 && sample.time < 12.8,
  );
  expect(absent.length).toBeGreaterThan(2);
  expect(
    absent.every(
      (sample) => (sample.values[2] ?? 0) > 0.98 && sample.values[8] === 0,
    ),
  ).toBe(true);
  const returned = samples.filter((sample) => sample.time > 16);
  expect(
    returned.some(
      (sample) => (sample.values[2] ?? 1) < 0.75 && sample.values[8] === 1,
    ),
  ).toBe(true);
  const ticks = await page.evaluate(
    () =>
      (
        window as unknown as Record<
          string,
          { time: number; values: number[] }[]
        >
      )["__faceTicks"]!,
  );
  await testInfo.attach("controller-ticks", {
    body: JSON.stringify(ticks),
    contentType: "application/json",
  });
  const speeds = ticks.slice(1).flatMap((tick, i) => {
    const previous = ticks[i]!;
    const dt = tick.time - previous.time;
    return dt > 0
      ? [Math.abs(Math.log(tick.values[2]! / previous.values[2]!)) / dt]
      : [];
  });
  expect(speeds.length).toBeGreaterThan(100);
  expect(Math.max(...speeds)).toBeLessThan(3.1);
  const panSpeeds = ticks.slice(1).flatMap((tick, i) => {
    const previous = ticks[i]!;
    const dt = tick.time - previous.time;
    const center = (values: number[]) => values[0]! + values[2]! / 2;
    return dt > 0
      ? [Math.abs(center(tick.values) - center(previous.values)) / dt]
      : [];
  });
  expect(Math.max(...panSpeeds)).toBeLessThan(3.2);
  await page.screenshot({
    path: testInfo.outputPath("browser-reacquired.png"),
  });
  expect(await page.locator("canvas[data-face-follow-error]").count()).toBe(0);
});

test("seated shifts hold the view, a brief lean is ignored, and a sustained move reframes", async ({
  page,
}, testInfo) => {
  const seated = path.resolve("../../artifacts/face-follow/seated.mp4");
  test.skip(!existsSync(seated), "Generate the seated fixture first");
  await page.goto("/mirror?faceFollow&faceFollowDebug");
  await page.getByRole("button", { name: "Upload file", exact: true }).click();
  await page.getByLabel("Choose media file").setInputFiles(seated);
  await expect(page.locator("canvas[data-face-follow]")).toHaveCount(1, {
    timeout: 30_000,
  });
  await expect
    .poll(() => state(page).then((s) => s[2]), { timeout: 15_000 })
    .toBeLessThan(0.75);
  await observeFramingSamples(page);
  let screenshot = false;
  while ((await mediaTime(page)) < 17) {
    const time = await mediaTime(page);
    if (!screenshot && time > 11) {
      await page.screenshot({
        path: testInfo.outputPath("browser-seated-hold.png"),
      });
      screenshot = true;
    }
    await page.waitForTimeout(100);
  }
  const samples = await page.evaluate(() => window.framingSamples!);
  await testInfo.attach("seated-framing", {
    body: JSON.stringify(samples),
    contentType: "application/json",
  });
  const quiet = samples.filter(
    (sample) => sample.time > 4 && sample.time < 12.8,
  );
  expect(quiet.length).toBeGreaterThan(15);
  for (const axis of [0, 1, 2]) {
    const values = quiet.map((sample) => sample.values[axis]!);
    expect(Math.max(...values) - Math.min(...values)).toBeLessThan(0.001);
  }
  const before = quiet[quiet.length - 1]!.values[0]!;
  const grace = samples.filter(
    (sample) => sample.time > 13 && sample.time < 13.6,
  );
  expect(grace.length).toBeGreaterThan(1);
  expect(
    grace.every((sample) => Math.abs(sample.values[0]! - before) < 0.003),
  ).toBe(true);
  const moved = samples.filter((sample) => sample.time > 15);
  expect(moved.some((sample) => sample.values[0]! - before > 0.06)).toBe(true);
  await page.screenshot({
    path: testInfo.outputPath("browser-deliberate-reframe.png"),
  });
});

test("settings panel toggles real framing and the setting survives reload", async ({
  page,
}, testInfo) => {
  test.skip(
    !existsSync(fixture),
    "Run tests/scripts/create_face_follow_fixture.py first",
  );
  test.setTimeout(90_000);
  await page.goto("/mirror?faceFollowDebug");
  await page.getByRole("button", { name: "Settings", exact: true }).click();
  const toggle = page.getByRole("switch", { name: "Face follow", exact: true });
  await expect(toggle).toHaveAttribute("aria-checked", "false");
  await expect(
    page.getByRole("button", { name: /Face Follow Debug/i }),
  ).toHaveCount(0);
  await page.getByRole("button", { name: "Done", exact: true }).click();
  await page.getByRole("button", { name: "Upload file", exact: true }).click();
  await page.getByLabel("Choose media file").setInputFiles(fixture);
  await expect(page.locator("canvas[data-face-follow]")).toHaveCount(1, {
    timeout: 30_000,
  });
  expect((await state(page))[2]).toBe(1);
  await page.getByRole("button", { name: "Settings", exact: true }).click();
  await toggle.click();
  await expect(toggle).toHaveAttribute("aria-checked", "true");
  await expect
    .poll(() => state(page).then((s) => s[2]), { timeout: 15_000 })
    .toBeLessThan(0.75);
  await page.evaluate(() => window.scrollTo(0, 0));
  await page.screenshot({
    path: testInfo.outputPath("browser-settings.png"),
    fullPage: true,
  });
  await toggle.click();
  await expect
    .poll(() => state(page).then((s) => s[2]), { timeout: 10_000 })
    .toBeGreaterThan(0.99);
  await toggle.click();
  await expect(page).toHaveURL(/faceFollow=true/);
  await page.reload();
  await expect(toggle).toHaveAttribute("aria-checked", "true");
});
