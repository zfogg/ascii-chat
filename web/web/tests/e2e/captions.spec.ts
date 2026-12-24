import { spawn } from "node:child_process";
import { once } from "node:events";
import path from "node:path";
import { expect, type Page, test } from "./browser-fixture";
import {
  getAsciiChatBinaryPath,
  getRandomPort,
  NativeClientFixture,
  ServerFixture,
  waitForPort,
} from "./server-fixture";

const lighthouse = path.resolve("../../tests/fixtures/video/lighthouse.mp4");
const tooltip = "Use AI to automatically generate captions from the audio.";

async function routeCaptionWorker(page: Page) {
  // Keep the actual browser capture, audio graph, and worker-message path.
  // Replace inference so CI can check the inputs without a model download.
  await page.context().route(/\/caption\.worker\.ts(?:\?|$)/, (route) =>
    route.fulfill({
      contentType: "text/javascript",
      headers: { "cross-origin-embedder-policy": "require-corp" },
      body: `
        let kind;
        self.onmessage = ({ data }) => {
          if (data.type === "load") {
            kind = data.kind;
            self.postMessage({ type: "ready" });
          } else {
            const speech = data.type === "audio" && data.samples.some(value => Math.abs(value) > 0.01);
            self.postMessage({ type: "processed", epoch: data.epoch, text: speech ? kind + " caption audio reached worker" : undefined });
          }
        };
      `,
    }));
}

async function enableCaptions(page: Page) {
  const captions = page.getByRole("switch", { name: "Captions", exact: true });
  if (!(await captions.isVisible())) {
    await page.getByRole("button", { name: "Settings", exact: true }).click();
  }
  await expect(captions).toHaveAttribute("aria-checked", "false");
  await page.getByRole("button", { name: "Captions help", exact: true }).focus();
  await expect(page.getByRole("tooltip", { name: tooltip, exact: true })).toBeVisible();
  await captions.click();
  await expect(captions).toHaveAttribute("aria-checked", "true");
  await page.getByRole("button", { name: "Done", exact: true }).click();
  return captions;
}

test("Mirror renders progressively with real Whisper", async ({ page, context }) => {
  const modelPath = process.env["ASCII_CHAT_TEST_WHISPER_MODEL"];
  if (!modelPath) {
    test.skip(true, "Set ASCII_CHAT_TEST_WHISPER_MODEL to a local ggml-tiny-q5_1.bin");
    return;
  }
  test.setTimeout(90000);
  const whisperLogs: string[] = [];
  page.on("worker", (worker) => {
    worker.on("console", (message) => {
      if (message.text().startsWith("[Whisper]")) whisperLogs.push(message.text());
    });
  });
  await context.route("**/ggml-tiny-q5_1.bin", (route) =>
    route.fulfill({
      path: modelPath,
      headers: { "access-control-allow-origin": "*" },
    }));
  await page.goto("/mirror");
  await page.getByRole("button", { name: "Settings", exact: true }).click();
  await expect(page.getByRole("slider", { name: "Frame rate", exact: true })).toHaveValue("60");
  await enableCaptions(page);
  await expect(page.getByText("Listening", { exact: true })).toBeVisible({ timeout: 45000 });
  await expect.poll(() => whisperLogs.join("\n")).toContain("whisper_model_load");
  await page.getByRole("button", { name: "Upload file", exact: true }).click();
  await page.getByLabel("Choose media file").setInputFiles(lighthouse);

  const caption = page.getByRole("status").filter({ hasText: /lighthouse/i });
  await expect(caption).toBeVisible({ timeout: 18000 });
  const first = await caption.innerText();
  expect(first).not.toMatch(/water/i);
  await expect(caption).toContainText(/water/i, { timeout: 12000 });
  expect((await caption.innerText()).length).toBeGreaterThan(first.length);
  await expect(page.locator("video[src^=\"blob:\"]")).toHaveJSProperty("ended", false);
});

test("Mirror captions receive uploaded file audio", async ({ page }) => {
  await routeCaptionWorker(page);
  await page.addInitScript(() => {
    const addModule = Worklet.prototype.addModule;
    Worklet.prototype.addModule = async function(module, options) {
      await new Promise((resolve) => setTimeout(resolve, 700));
      await addModule.call(this, module, options);
      document.documentElement.dataset["audioWorkletReady"] = "true";
    };
    const play = HTMLMediaElement.prototype.play;
    HTMLMediaElement.prototype.play = function() {
      const captureSetup = document.documentElement.dataset;
      captureSetup["audioWorkletReadyOnPlay"] = captureSetup["audioWorkletReady"] ?? "false";
      return play.call(this);
    };
  });
  await page.goto("/mirror");
  const captions = await enableCaptions(page);
  await expect(page.getByText("Listening", { exact: true })).toBeVisible();
  await page.getByRole("button", { name: "Upload file", exact: true }).click();
  await page.getByLabel("Choose media file").setInputFiles(lighthouse);
  await expect(page.getByText("mirror caption audio reached worker")).toBeVisible({ timeout: 20000 });
  await expect(page.locator("html")).toHaveAttribute("data-audio-worklet-ready-on-play", "true");
  await page.getByRole("button", { name: "Settings", exact: true }).click();
  await captions.click();
  await expect(captions).toHaveAttribute("aria-checked", "false");
  await expect(page.getByText("mirror caption audio reached worker")).toHaveCount(0);
  await captions.click();
  await page.getByRole("button", { name: "Done", exact: true }).click();
  await expect(page.getByText("mirror caption audio reached worker")).toBeVisible({ timeout: 10000 });
});

test("Mirror captions receive display audio with the microphone off", async ({ page }) => {
  await routeCaptionWorker(page);
  await installAudioStream(page, "getDisplayMedia");
  await page.goto("/mirror");
  await enableCaptions(page);
  await expect(page.getByText("Listening", { exact: true })).toBeVisible();
  await page.getByRole("button", { name: "Share screen", exact: true }).click();
  await expect(page.getByRole("button", { name: "Enable microphone", exact: true })).toBeVisible();
  await expect(page.getByText("mirror caption audio reached worker")).toBeVisible({ timeout: 20000 });
});

async function installAudioStream(page: Page, method: "getDisplayMedia" | "getUserMedia") {
  await page.addInitScript((capture) => {
    const getUserMedia = navigator.mediaDevices.getUserMedia.bind(navigator.mediaDevices);
    navigator.mediaDevices[capture] = async (constraints) => {
      if (capture === "getUserMedia" && !constraints?.audio) return getUserMedia(constraints);
      const audio = new AudioContext({ sampleRate: 48000 });
      const oscillator = audio.createOscillator();
      const destination = audio.createMediaStreamDestination();
      oscillator.connect(destination);
      oscillator.start();
      await audio.resume();
      if (capture === "getUserMedia") return destination.stream;
      const canvas = document.createElement("canvas");
      canvas.width = 320;
      canvas.height = 180;
      const paint = canvas.getContext("2d")!;
      paint.fillStyle = "#f35525";
      paint.fillRect(0, 0, 320, 180);
      const stream = canvas.captureStream(15);
      stream.addTrack(destination.stream.getAudioTracks()[0]!);
      return stream;
    };
  }, method);
}

test(
  "Client captions receive call audio with speakers and microphone off",
  { tag: "@native-captions" },
  async ({ page }) => {
    test.setTimeout(60000);
    await routeCaptionWorker(page);
    const port = getRandomPort();
    const server = new ServerFixture(port);
    const speaker = new NativeClientFixture(port, 24, ["--audio", "--test-audio", "--no-audio-playback"]);
    try {
      await server.start();
      await speaker.start();
      await page.goto(`/client?connect=true&serverUrl=${encodeURIComponent(server.getUrl())}`);
      await expect(page.getByRole("button", { name: "Disconnect", exact: true })).toBeVisible({ timeout: 20000 });
      await enableCaptions(page);
      await expect(page.getByText("client caption audio reached worker")).toBeVisible({ timeout: 20000 });
      await expect(page.getByRole("button", { name: "Enable speakers", exact: true })).toBeVisible();
      await expect(page.getByRole("button", { name: "Enable microphone", exact: true })).toBeVisible();
    } finally {
      await speaker.stop();
      await server.stop();
    }
  },
);

test(
  "Discovery captions receive call audio after joining a session",
  { tag: "@native-captions" },
  async ({ context, page }, info) => {
    test.setTimeout(90000);
    await routeCaptionWorker(page);
    const discoveryPort = getRandomPort();
    const discoveryWsPort = getRandomPort([discoveryPort]);
    const discovery = spawn(getAsciiChatBinaryPath(), [
      "--no-check-update",
      "discovery-service",
      "--port",
      String(discoveryPort),
      "--websocket-port",
      String(discoveryWsPort),
      "--database",
      info.outputPath("captions.sqlite"),
      "--stun-servers",
      "",
      "--turn-servers",
      "",
    ], { stdio: "ignore", windowsHide: true });
    const stopped = once(discovery, "close");
    const host = await context.newPage();
    try {
      await Promise.race([
        waitForPort(discoveryWsPort, "127.0.0.1", { timeoutMs: 15000 }),
        stopped.then(() => {
          throw new Error("Discovery service exited before it was ready");
        }),
      ]);
      await installAudioStream(host, "getUserMedia");
      const query = new URLSearchParams({
        signalingUrl: `ws://127.0.0.1:${discoveryWsPort}`,
        stunUrls: "",
        turnUrls: "",
      });
      await host.goto(`/discovery?${query}`);
      await host.getByRole("button", { name: "Create session", exact: true }).click();
      await expect(host).toHaveURL(/[?&]session=[a-z]+-[a-z]+-[a-z]+/, { timeout: 25000 });
      query.set("session", new URL(host.url()).searchParams.get("session")!);
      await page.goto(`/discovery?${query}`);
      await enableCaptions(page);
      await page.getByRole("button", { name: "Join session", exact: true }).click();
      await expect(page.getByRole("button", { name: "Disconnect", exact: true })).toBeVisible({ timeout: 35000 });
      await host.getByRole("button", { name: "Enable microphone", exact: true }).click();
      await expect(page.getByText("client caption audio reached worker")).toBeVisible({ timeout: 15000 });
    } finally {
      await host.close();
      discovery.kill();
      await stopped;
    }
  },
);
