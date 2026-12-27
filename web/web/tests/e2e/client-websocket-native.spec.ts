import { expect, test } from "@playwright/test";
import { expectMeaningful60Fps, getRandomPort, NativeClientFixture, ServerFixture } from "./server-fixture";

test("native CLI producer and browser WebSocket client render near 60 FPS", async ({ page, context }) => {
  test.setTimeout(45_000);
  const server = new ServerFixture(getRandomPort(), ["--max-clients", "2"]);
  const cli = new NativeClientFixture(server.getPort(), 60, [
    "--audio=false",
    "--splash-screen=false",
    "--video-codec",
    "raw",
  ]);

  await server.start();
  await cli.start();

  try {
    await context.grantPermissions(["camera", "microphone"]);
    await page.addInitScript(() => {
      const canvas = document.createElement("canvas");
      canvas.width = 320;
      canvas.height = 240;
      const context = canvas.getContext("2d");
      if (!context) throw new Error("Could not create test-video canvas");
      let frame = 0;
      const draw = () => {
        context.fillStyle = `hsl(${frame++ % 360} 80% 50%)`;
        context.fillRect(0, 0, canvas.width, canvas.height);
        requestAnimationFrame(draw);
      };
      draw();
      const stream = canvas.captureStream(60);
      const original = navigator.mediaDevices.getUserMedia.bind(
        navigator.mediaDevices,
      );
      navigator.mediaDevices.getUserMedia = (constraints) =>
        constraints?.video
          ? Promise.resolve(stream)
          : original(constraints ?? {});
    });

    await page.goto(
      `http://localhost:3000/client?serverUrl=${encodeURIComponent(server.getUrl())}`,
      { waitUntil: "networkidle" },
    );
    await expect(page.getByText("Disconnected", { exact: true })).toBeVisible();
    await page.getByRole("button", { name: "Connect", exact: true }).click();
    await expect(page.locator(".status")).toHaveText("Connected", {
      timeout: 15_000,
    });

    await expect
      .poll(
        () => page.evaluate(() => window.__clientFrameMetrics?.rendered ?? 0),
        {
          timeout: 15_000,
        },
      )
      .toBeGreaterThan(10);

    const start = await page.evaluate(
      () => window.__clientFrameMetrics?.rendered ?? 0,
    );
    const startedAt = performance.now();
    await page.waitForTimeout(5_000);
    const end = await page.evaluate(
      () => window.__clientFrameMetrics?.rendered ?? 0,
    );
    const fps = (end - start) / ((performance.now() - startedAt) / 1_000);

    console.log(
      `[client-websocket-native] rendered ${fps.toFixed(1)} FPS for 5s`,
    );
    expect(fps).toBeGreaterThanOrEqual(55);
    expect(fps).toBeLessThanOrEqual(62);
    await expect(page.getByText(/FPS: (5\d|60) \/ 60/)).toBeVisible();
    await expectMeaningful60Fps(page, "client", 5_000);
  } finally {
    await cli.stop();
    await server.stop();
  }
});

test("browser sizes every raw upload from the first server render target", async ({ page, context }) => {
  test.setTimeout(45_000);
  const server = new ServerFixture(getRandomPort(), ["--log-level", "dev"]);
  try {
    await server.start();
    await page.setViewportSize({ width: 640, height: 500 });
    await context.grantPermissions(["camera", "microphone"]);
    await page.addInitScript(() => {
      const source = document.createElement("canvas");
      source.width = 1280;
      source.height = 720;
      const ctx = source.getContext("2d")!;
      let frame = 0;
      const draw = () => {
        ctx.fillStyle = "hsl(" + (frame++ % 360) + " 80% 50%)";
        ctx.fillRect(0, 0, source.width, source.height);
        requestAnimationFrame(draw);
      };
      draw();
      const stream = source.captureStream(15);
      const original = navigator.mediaDevices.getUserMedia.bind(
        navigator.mediaDevices,
      );
      navigator.mediaDevices.getUserMedia = (constraints) =>
        constraints?.video
          ? Promise.resolve(stream)
          : original(constraints ?? {});
    });
    await page.goto(
      "/client?codec=raw&settings=true&serverUrl="
        + encodeURIComponent(server.getUrl()),
    );
    await page
      .getByLabel("Renderer", { exact: true })
      .selectOption("luminance");
    const width = page.getByLabel("Width", { exact: true });
    const height = page.getByLabel("Height", { exact: true });
    await width.fill("64");
    await height.fill("18");
    // Observe RGB24 submissions before the transport queue or server can drop them.
    const capture = await page.evaluateHandle(async () => {
      const connectionModule = "/src/network/ClientConnection.ts";
      const protocolModule = "/src/wasm/client.ts";
      const {
        ClientConnection,
      }: typeof import("ascii-chat/network/ClientConnection") = await import(
        connectionModule
      );
      const { PacketType }: typeof import("../../src/wasm/client") = await import(protocolModule);
      const packets: {
        width: number;
        height: number;
        generation: number;
        bytes: number;
      }[] = [];
      const send = ClientConnection.prototype.sendPacket;
      ClientConnection.prototype.sendPacket = function(type, payload) {
        if (type === PacketType.IMAGE_FRAME) {
          const view = new DataView(
            payload.buffer,
            payload.byteOffset,
            payload.byteLength,
          );
          packets.push({
            width: view.getUint32(0),
            height: view.getUint32(4),
            generation: view.getUint32(20),
            bytes: payload.byteLength - 24,
          });
        }
        return send.call(this, type, payload);
      };
      return packets;
    });
    await page.getByRole("button", { name: "Done", exact: true }).click();
    await page.getByRole("button", { name: "Connect", exact: true }).click();
    await expect(page.locator(".status")).toHaveText("Connected", {
      timeout: 15_000,
    });
    const webcam = page.getByRole("button", {
      name: /^(Enable|Disable) webcam$/,
    });
    await expect(webcam).toBeVisible();
    const enable = page.getByRole("button", {
      name: "Enable webcam",
      exact: true,
    });
    if (await enable.isVisible()) await enable.click();
    const uploads = () => capture.evaluate((packets) => packets.slice());
    await expect
      .poll(() => /video upload target 64x36/.test(server.logs))
      .toBe(true);
    await expect
      .poll(
        async () =>
          (await uploads()).filter(
            ({ width, height }) => width === 64 && height === 36,
          ).length,
      )
      .toBeGreaterThanOrEqual(3);
    const firstUploads = await uploads();
    expect
      .soft(
        firstUploads.filter(
          ({ width, height, generation, bytes }) =>
            width !== 64
            || height !== 36
            || !generation
            || bytes !== 64 * 36 * 3,
        ),
        "no initial frame may be submitted without the first target",
      )
      .toEqual([]);

    await page.getByRole("button", { name: "Settings", exact: true }).click();
    await width.fill("48");
    await height.fill("12");
    await expect
      .poll(() => /video upload target 48x24/.test(server.logs))
      .toBe(true);
    await expect
      .poll(
        async () =>
          (await uploads()).filter(
            ({ width, height }) => width === 48 && height === 27,
          ).length,
      )
      .toBeGreaterThanOrEqual(3);
    const allUploads = await uploads();
    const firstResized = allUploads.findIndex(
      ({ width, height }) => width === 48 && height === 27,
    );
    expect(firstResized).toBeGreaterThanOrEqual(firstUploads.length);
    expect(allUploads[firstResized]!.generation).toBeGreaterThan(
      firstUploads.at(-1)!.generation,
    );
    expect(
      allUploads
        .slice(firstResized)
        .filter(
          ({ width, height, generation, bytes }) =>
            width !== 48
            || height !== 27
            || generation !== allUploads[firstResized]!.generation
            || bytes !== 48 * 27 * 3,
        ),
      "all uploads after the resize must match the new generation and dimensions",
    ).toEqual([]);
    await expect
      .poll(() => /CALLBACK_IMAGE_FRAME: .*?width=48 height=27/.test(server.logs))
      .toBe(true);
  } finally {
    await server.stop();
  }
});
