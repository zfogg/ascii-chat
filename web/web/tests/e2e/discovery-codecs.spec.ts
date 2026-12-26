import { expect, type Page, test } from "@playwright/test";
import { type ChildProcess, spawn } from "node:child_process";
import { existsSync, mkdirSync, readFileSync, writeFileSync } from "node:fs";
import path from "node:path";
import {
  VIDEO_CODEC_CAP_H264,
  VIDEO_CODEC_CAP_H265,
} from "../../src/network/packetBuilders";
import { getRandomPort, waitForPort } from "./server-fixture";

type CodecProbe = {
  start(
    create: boolean,
    name: string,
    signaling: string,
    options: { manualVideo: boolean },
  ): Promise<void>;
  stop(): void;
  name: string;
  art: string;
  frames: number;
  sentVideoPackets: number;
  hostVideoCodecCapabilities: number;
  preferredUploadCodec(): Promise<string>;
  setCodec(): Promise<string>;
  emitPattern(blank: boolean, index: number): Promise<void>;
};
declare global {
  interface Window {
    handoffProbe: CodecProbe;
  }
}

async function probePage(page: Page) {
  const errors: string[] = [];
  const onError = (error: Error) => errors.push(error.message);
  const onRequestFailed = (request: import("@playwright/test").Request) =>
    errors.push(`${request.failure()?.errorText} for ${request.url()}`);
  page.on("pageerror", onError);
  page.on("requestfailed", onRequestFailed);
  await page.goto("/tests/e2e/handoff-probe.html?test");
  try {
    await page.waitForFunction(() => Boolean(window.handoffProbe), null, {
      timeout: 15_000,
    });
  } catch (error) {
    if (
      !errors.some((message) => message.includes("ERR_INSUFFICIENT_RESOURCES"))
    ) {
      throw new Error(`Could not load handoff probe: ${errors.join("\n")}`, {
        cause: error,
      });
    }
    await page.reload();
    await page.waitForFunction(() => Boolean(window.handoffProbe), null, {
      timeout: 15_000,
    });
  } finally {
    page.off("pageerror", onError);
    page.off("requestfailed", onRequestFailed);
  }
}

async function waitForArt(page: Page) {
  await expect
    .poll(
      () =>
        page.evaluate(() => window.handoffProbe.art.replace(/\s/g, "").length),
      { timeout: 30_000 },
    )
    .toBeGreaterThan(10);
}

function artTiles(art: string) {
  const rows = art.split(/\r?\n/);
  return [0, 8].flatMap((y) =>
    [0, 20].map((x) =>
      Array.from({ length: 8 }, (_, row) =>
        (rows[y + row] ?? "").padEnd(40, " ").slice(x, x + 20),
      ).join("\n"),
    ),
  );
}

function artDistance(left: string, right: string) {
  // The standard renderer maps luma to this ramp. Similar glyphs can
  // represent the same structure after lossy compression and range conversion.
  const ramp = "   ...',;:clodxkO0KXNWM";
  const count = Math.max(left.length, right.length);
  if (!count) return 0;
  const density = (glyph: string | undefined) =>
    Math.max(0, ramp.indexOf(glyph ?? " "));
  let difference = 0;
  for (let i = 0; i < count; i++) {
    difference += Math.abs(density(left[i]) - density(right[i]));
  }
  return difference / (count * (ramp.length - 1));
}

async function measure(
  page: Page,
  codec: "raw" | "h264" | "hevc",
  reference?: { tile: number; blank: string },
) {
  const chosen = await page.evaluate(async (codec) => {
    const url = new URL(location.href);
    url.searchParams.set("codec", codec === "h264" ? "h.264" : codec);
    history.replaceState(null, "", url);
    return window.handoffProbe.setCodec();
  }, codec);
  expect(chosen).toBe(codec);
  let index = 0;
  const sample = async (blank: boolean) => {
    const before = await page.evaluate(() => ({
      frames: window.handoffProbe.frames,
      sent: window.handoffProbe.sentVideoPackets,
    }));
    for (let frame = 0; frame < 6; frame++) {
      await expect
        .poll(() =>
          page.evaluate(
            async ({ blank, index, sent }) => {
              const probe = window.handoffProbe;
              if (probe.sentVideoPackets <= sent) {
                await probe.emitPattern(blank, index);
              }
              return probe.sentVideoPackets;
            },
            { blank, index: index++, sent: before.sent + frame },
          ),
        )
        .toBeGreaterThan(before.sent + frame);
    }
    let art = "";
    await expect
      .poll(async () => {
        const output = await page.evaluate(() => ({
          frames: window.handoffProbe.frames,
          art: window.handoffProbe.art,
        }));
        art = output.art;
        // The full-width CLI frame can still be on screen after the guest's
        // first send. Wait until the compositor includes both participants.
        return (
          output.frames > before.frames + 3 &&
          art.split(/\r?\n/).filter((row) => row[19] === "|").length >= 8
        );
      })
      .toBe(true);
    return artTiles(art);
  };
  const tile = reference?.tile;
  let blank = await sample(true);
  const waitForBlank = async (tile: number, expected: string) => {
    await expect
      .poll(
        async () => {
          const distance = artDistance(expected, blank[tile]!);
          if (distance >= 0.07) blank = await sample(true);
          return distance;
        },
        { timeout: 15_000 },
      )
      .toBeLessThan(0.07);
  };
  if (reference) {
    await waitForBlank(reference.tile, reference.blank);
  }
  let rendered = await sample(false);
  let activeTile = tile ?? 0;
  await expect
    .poll(async () => {
      rendered = artTiles(await page.evaluate(() => window.handoffProbe.art));
      const distances = rendered.map((art, i) =>
        new Set(art.replace(/\s/g, "")).size > 3
          ? artDistance(blank[i]!, art)
          : 0,
      );
      if (tile === undefined) {
        activeTile = distances.indexOf(Math.max(...distances));
      }
      return distances[activeTile];
    })
    .toBeGreaterThan(0.1);
  expect(
    new Set(rendered[activeTile]!.replace(/\s/g, "")).size,
  ).toBeGreaterThan(3);
  if (!reference) {
    // The native host can render a gray placeholder before the first raw
    // frame arrives. Record a confirmed black frame from the guest's tile.
    blank = await sample(true);
    await waitForBlank(activeTile, "");
  }
  return {
    blank: blank[activeTile]!,
    rendered: rendered[activeTile]!,
    tile: activeTile,
  };
}

test("both browser codecs render through a browser-to-CLI discovery handoff", async ({
  browser,
}, info) => {
  test.setTimeout(180_000);
  const root = info.outputPath("peers");
  mkdirSync(root, { recursive: true });
  // Keep the CLI's tile static so only the browser guest can change the grid
  // during the raw and compressed frame comparisons.
  const cliVideo = path.join(root, "cli.y4m");
  const width = 40;
  const height = 32;
  const pixels = Buffer.alloc((width * height * 3) / 2, 128);
  for (let y = 0; y < height; y++) {
    for (let x = 0; x < width; x++) pixels[y * width + x] = 20 + 5 * x;
  }
  const frame = Buffer.concat([Buffer.from("FRAME\n"), pixels]);
  writeFileSync(
    cliVideo,
    Buffer.concat([
      Buffer.from(`YUV4MPEG2 W${width} H${height} F20:1 Ip A1:1 C420jpeg\n`),
      ...Array<Buffer>(20).fill(frame),
    ]),
  );
  const binary =
    process.env["ASCII_CHAT_TEST_BINARY"] ||
    path.resolve(
      "../../build/bin/ascii-chat" +
        (process.platform === "win32" ? ".exe" : ""),
    );
  expect(existsSync(binary), binary).toBe(true);
  const processes: ChildProcess[] = [];
  const start = (name: string, args: string[]) => {
    const log = path.join(root, name + ".log");
    const appData = path.join(root, name);
    mkdirSync(appData);
    const processHandle = spawn(
      binary,
      ["--no-check-update", "--log-level", "debug", "--log-file", log, ...args],
      {
        env: { ...process.env, APPDATA: appData },
        stdio: ["ignore", "pipe", "pipe"],
        windowsHide: true,
      },
    );
    processes.push(processHandle);
    let consoleOutput = "";
    processHandle.stderr?.on("data", (chunk) => {
      consoleOutput += String(chunk);
    });
    processHandle.stdout?.on("data", (chunk) => {
      consoleOutput += String(chunk);
    });
    processHandle.on("error", (error) => {
      consoleOutput += String(error);
    });
    processHandle.on("exit", (code, signal) => {
      consoleOutput += `\n${name} exited with ${code ?? signal}`;
    });
    return () =>
      (existsSync(log) ? readFileSync(log, "utf8") : "") + consoleOutput;
  };
  const signalPort = getRandomPort();
  const wsPort = getRandomPort([signalPort]);
  const cliPort = getRandomPort([signalPort, wsPort]);
  const signaling = "ws://127.0.0.1:" + wsPort;
  const host = await browser.newPage();
  let compressedFromCLI = 0;
  host.on("console", (message) => {
    const count = message
      .text()
      .match(/\[BrowserHostTiming\].*"encodedCount":(\d+)/)?.[1];
    if (count) compressedFromCLI += Number(count);
  });
  const guest = await browser.newPage();
  try {
    const acds = start("acds", [
      "discovery-service",
      "--port",
      String(signalPort),
      "--websocket-port",
      String(wsPort),
      "--database",
      path.join(root, "acds.db"),
      "--status-screen=false",
    ]);
    try {
      await waitForPort(wsPort, "127.0.0.1");
    } catch (error) {
      throw new Error(`Discovery service did not start.\n${acds()}`, {
        cause: error,
      });
    }
    await probePage(host);
    await host.evaluate(
      (signaling) =>
        window.handoffProbe.start(true, "", signaling, { manualVideo: true }),
      signaling,
    );
    const name = await host.evaluate(() => window.handoffProbe.name);
    expect(name).toMatch(/^[a-z]+-[a-z]+-[a-z]+$/i);
    const cli = start("cli", [
      name,
      "--discovery-service",
      "127.0.0.1",
      "--discovery-service-port",
      String(signalPort),
      "--port",
      String(cliPort),
      "--file",
      cliVideo,
      "--loop",
      "--audio=false",
      "--stun-servers",
      "",
      "--turn-servers",
      "",
      "--width",
      "40",
      "--height",
      "16",
      "--fps",
      "20",
    ]);
    await expect
      .poll(cli, { timeout: 30_000 })
      .toMatch(/Discovery upload codec: (HEVC|H\.264)/);
    await expect
      .poll(() => compressedFromCLI, { timeout: 30_000 })
      .toBeGreaterThan(0);
    await waitForArt(host);

    const join = async () => {
      await probePage(guest);
      await guest.evaluate(
        ({ name, signaling }) =>
          window.handoffProbe.start(false, name, signaling, {
            manualVideo: true,
          }),
        { name, signaling },
      );
    };
    const assertCodecs = async () => {
      const preferred = await guest.evaluate(() =>
        window.handoffProbe.preferredUploadCodec(),
      );
      expect(["h264", "hevc"]).toContain(preferred);
      const codecs =
        preferred === "hevc"
          ? (["h264", "hevc"] as const)
          : (["h264"] as const);
      const raw = await measure(guest, "raw");
      for (const codec of codecs) {
        await test.step("render the " + codec + " test pattern", async () => {
          const encoded = await measure(guest, codec, raw);
          const rawContrast = artDistance(raw.blank, raw.rendered);
          expect(artDistance(raw.rendered, encoded.rendered)).toBeLessThan(
            Math.min(0.16, rawContrast * 0.66),
          );
        });
      }
    };
    await join();
    const browserMask = await guest.evaluate(
      () => window.handoffProbe.hostVideoCodecCapabilities,
    );
    expect(browserMask & VIDEO_CODEC_CAP_H264).toBeTruthy();
    if (browserMask & VIDEO_CODEC_CAP_H265) {
      expect(cli()).toContain("Discovery upload codec: HEVC");
    } else {
      expect(cli()).toContain("Discovery upload codec: H.264");
    }
    await assertCodecs();
    await guest.evaluate(() => window.handoffProbe.stop());
    await expect
      .poll(acds, { timeout: 15_000 })
      .toContain("(participants=2 remaining)");
    let cliIdentity = "";
    await expect
      .poll(
        () => {
          cliIdentity =
            cli().match(/Handoff identity=([0-9a-f]{8})/)?.[1] ?? "";
          // A ready successor can survive the departure of a different peer.
          // Action 3 prepares a candidate, and action 5 confirms its readiness.
          const latestElection = Array.from(
            acds().matchAll(
              /Handoff action=([35]) generation=\d+ round=(\d+) candidate=([0-9a-f]{4})/g,
            ),
          ).at(-1);
          return (
            cliIdentity.length > 0 &&
            latestElection?.[1] === "5" &&
            latestElection[3] === cliIdentity.slice(0, 4) &&
            new RegExp(
              `Prepared successor ${cliIdentity} round=${latestElection[2]}\\b`,
            ).test(cli())
          );
        },
        { timeout: 35_000 },
      )
      .toBe(true);
    await host.evaluate(() => window.handoffProbe.stop());
    await host.close();
    await expect
      .poll(cli, { timeout: 35_000 })
      .toContain("Committed successor " + cliIdentity.slice(0, 4));
    await join();
    await waitForArt(guest);
    await assertCodecs();
  } finally {
    await guest.close();
    if (!host.isClosed()) await host.close();
    for (const processHandle of processes) {
      if (processHandle.exitCode === null) processHandle.kill();
    }
  }
});
