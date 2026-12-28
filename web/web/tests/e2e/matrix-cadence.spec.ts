import { expect, test } from "@playwright/test";

test.describe("Matrix rain cadence, FPS, and flicker regressions", () => {
  test.use({ viewport: { width: 1920, height: 1080 } });

  test("Matrix sustains near-60-FPS raster cadence at 1080p without CSI REP flicker", async ({
    page,
  }, info) => {
    await page.goto(
      "/mirror?test2&fpsLimit=auto&playing=true&animationEnabled=true&matrixRain=true",
    );
    await expect(
      page.getByRole("button", { name: "Stop", exact: true }),
    ).toBeVisible();
    await expect
      .poll(() =>
        page
          .locator("canvas.ascii-canvas")
          .evaluate((c: HTMLCanvasElement) => c.height)
      )
      .toBeGreaterThan(300);
    // Let WASM/JIT warmup settle before measuring sustained FPS.
    await page.waitForTimeout(1500);
    const cadence = await page
      .locator("canvas.ascii-canvas")
      .evaluate(async (canvas: HTMLCanvasElement) => {
        const w = window as unknown as Record<string, unknown>;
        const ctx = canvas.getContext("2d")!;
        const startCount = (w["__lastAnsiFrameCount"] as number) || 0;
        let previous = 0,
          changes = 0,
          samples = 0,
          maxRepSequences = 0;
        const start = performance.now();
        return await new Promise<{
          changes: number;
          samples: number;
          hz: number;
          ansiFps: number;
          maxRepSequences: number;
          width: number;
          height: number;
        }>((resolve) => {
          function sample(now: number) {
            const frame = (w["__lastAnsiFrame"] as string) || "";
            const reps = (frame.match(/\x1b\[\d+b/g) || []).length;
            if (reps > maxRepSequences) maxRepSequences = reps;
            const data = ctx.getImageData(
              Math.max(0, (canvas.width - 320) >> 1),
              Math.max(0, (canvas.height - 160) >> 1),
              Math.min(320, canvas.width),
              Math.min(160, canvas.height),
            ).data;
            let hash = 2166136261;
            for (let i = 1; i < data.length; i += 4) {
              hash = Math.imul(hash ^ data[i]!, 16777619);
            }
            if (samples && hash !== previous) changes++;
            samples++;
            previous = hash;
            if (now - start < 3000) requestAnimationFrame(sample);
            else {
              const elapsed = now - start;
              const endCount = (w["__lastAnsiFrameCount"] as number) || 0;
              resolve({
                changes,
                samples,
                hz: (changes * 1000) / elapsed,
                ansiFps: ((endCount - startCount) * 1000) / elapsed,
                maxRepSequences,
                width: canvas.width,
                height: canvas.height,
              });
            }
          }
          requestAnimationFrame(sample);
        });
      });
    await info.attach("actual-raster-cadence", {
      body: JSON.stringify(cadence),
      contentType: "application/json",
    });
    expect(cadence.maxRepSequences).toBe(0);
    expect(cadence.ansiFps).toBeGreaterThanOrEqual(50);
    expect(cadence.hz).toBeGreaterThanOrEqual(48);
    await page.screenshot({ path: info.outputPath("matrix-upgraded.png") });
  });

  test("Matrix WASM sustains near-60-FPS on noisy webcam input at 190x50 without horizontal-run flicker", async ({
    page,
  }, info) => {
    await page.goto(
      "/mirror?test2&fpsLimit=auto&playing=true&animationEnabled=true&matrixRain=true",
    );
    await expect(
      page.getByRole("button", { name: "Stop", exact: true }),
    ).toBeVisible();

    const bench = await page.evaluate(async () => {
      const wasmUrl: string = "/wasm/mirror.js";
      const { default: createModule } = await import(/* @vite-ignore */ wasmUrl);
      const m = await createModule({
        print: () => {},
        printErr: () => {},
        getRandomValue: () => crypto.getRandomValues(new Uint32Array(1))[0]!,
      });
      const session = new m.MirrorSessionBinding({});
      const fb = new m.MirrorFrameBinding();
      const ui = new m.SessionUiBinding();
      const cols = 190;
      const rows = 50;
      const sw = 320;
      const sh = 240;
      m.OptionsBinding.patch(
        {
          width: cols,
          height: rows,
          matrix_rain: true,
          renderer: 1, // TextRenderer.Glyph (browser default)
          stabilize: true,
          color_mode: 3, // truecolor
          render_mode: 0, // foreground
          fps: 60,
        },
        -1,
      );
      ui.resize(cols, rows);
      const renderer = new m.AsciiRendererBinding(cols, rows, 7.5, true, 2);
      const dims = renderer.dimensions();
      const canvas = document.createElement("canvas");
      canvas.width = dims.width;
      canvas.height = dims.height;
      const ctx = canvas.getContext("2d")!;
      const imgData = new ImageData(dims.width, dims.height);

      // Realistic noisy webcam-like RGBA frame (defeats flat-region caches).
      const rgba = new Uint8Array(sw * sh * 4);
      let s = 12345;
      for (let i = 0; i < sw * sh; i++) {
        s = (s * 1103515245 + 12345) & 0x7fffffff;
        rgba[i * 4] = ((i % sw) * 255) / sw + ((s >> 16) % 7);
        rgba[i * 4 + 1] = (((i / sw) | 0) * 255) / sh + ((s >> 20) % 7);
        rgba[i * 4 + 2] = 90 + ((s >> 24) % 7);
        rgba[i * 4 + 3] = 255;
      }

      // Warmup
      for (let k = 0; k < 5; k++) {
        const r = fb.processFrame(rgba, sw, sh, true);
        if (!r.ok || !r.text) throw new Error("WASM warmup frame failed");
        renderer.render(r.text, 0);
      }

      const N = 25;
      let totalMs = 0;
      let maxRepSequences = 0;
      let maxHorizontalIdenticalRun = 0;

      for (let k = 0; k < N; k++) {
        rgba[((k * 31) % (sw * sh)) * 4]! ^= 7;
        const t0 = performance.now();
        const r = fb.processFrame(rgba, sw, sh, true);
        if (!r.ok || !r.text) throw new Error("WASM processFrame failed");
        ui.media(r.text);
        const uiText = ui.tick(t0);
        const pixels = renderer.render(uiText ?? r.text, 0);
        imgData.data.set(pixels);
        ctx.putImageData(imgData, 0, 0);
        totalMs += performance.now() - t0;

        const reps = (r.text.match(/\x1b\[\d+b/g) || []).length;
        if (reps > maxRepSequences) maxRepSequences = reps;

        // Check first 5 rows for identical-color+glyph horizontal runs >= 6.
        const lines = r.text.split("\n").slice(0, 5);
        for (const line of lines) {
          let run = 0;
          let prevKey = "";
          let fg = "";
          let i = 0;
          while (i < line.length) {
            if (line[i] === "\x1b" && line[i + 1] === "[") {
              const end = line.indexOf("m", i);
              if (end !== -1) {
                fg = line.slice(i, end + 1);
                i = end + 1;
                continue;
              }
            }
            const ch = line[i]!;
            if (ch !== " " && ch !== "\r") {
              const key = fg + ch;
              run = key === prevKey ? run + 1 : 1;
              prevKey = key;
              if (run > maxHorizontalIdenticalRun) {
                maxHorizontalIdenticalRun = run;
              }
            } else {
              run = 0;
              prevKey = "";
            }
            i++;
          }
        }
      }

      renderer.delete();
      ui.delete();
      fb.delete();
      session.delete();

      const avgMs = totalMs / N;
      return {
        avgMs: +avgMs.toFixed(2),
        fps: +(1000 / avgMs).toFixed(1),
        maxRepSequences,
        maxHorizontalIdenticalRun,
        pixels: `${dims.width}x${dims.height}`,
      };
    });

    await info.attach("wasm-noisy-webcam-benchmark", {
      body: JSON.stringify(bench),
      contentType: "application/json",
    });
    expect(bench.maxRepSequences).toBe(0);
    expect(bench.maxHorizontalIdenticalRun).toBeLessThan(6);
    expect(bench.fps).toBeGreaterThanOrEqual(50);
  });

  test("Pressing ] (logs) and ? (help) in Matrix mode renders cleanly without Rasterization failed errors", async ({
    page,
  }, info) => {
    const consoleErrors: string[] = [];
    const pageErrors: string[] = [];
    page.on("console", (msg) => {
      if (msg.type() === "error") consoleErrors.push(msg.text());
    });
    page.on("pageerror", (err) => pageErrors.push(err.message));

    await page.goto(
      "/mirror?test2&fpsLimit=auto&playing=true&animationEnabled=true&matrixRain=true",
    );
    await expect(
      page.getByRole("button", { name: "Stop", exact: true }),
    ).toBeVisible();
    const canvas = page.locator("canvas.ascii-canvas");
    await expect
      .poll(() => canvas.evaluate((c: HTMLCanvasElement) => c.height))
      .toBeGreaterThan(300);
    await page.waitForTimeout(500);

    const sampleNonBlackPixels = () =>
      canvas.evaluate((c: HTMLCanvasElement) => {
        const ctx = c.getContext("2d")!;
        const data = ctx.getImageData(0, 0, c.width, c.height).data;
        let lit = 0;
        for (let i = 0; i < data.length; i += 16) {
          if (data[i]! > 16 || data[i + 1]! > 16 || data[i + 2]! > 16) lit++;
        }
        return lit;
      });

    // Focus the canvas and open the Log viewer overlay with ']'.
    consoleErrors.length = 0;
    pageErrors.length = 0;
    await canvas.click();
    await page.keyboard.press("]");
    await page.waitForTimeout(500);
    const logsLit = await sampleNonBlackPixels();
    await page.screenshot({ path: info.outputPath("matrix-logs-overlay.png") });
    expect(logsLit).toBeGreaterThan(200);
    expect(consoleErrors).toEqual([]);
    expect(pageErrors).toEqual([]);

    // Close Log viewer with ']' and open Help overlay with '?'.
    await page.keyboard.press("]");
    await page.waitForTimeout(300);
    await page.keyboard.press("Shift+?");
    await page.waitForTimeout(500);
    const helpLit = await sampleNonBlackPixels();
    expect(helpLit).toBeGreaterThan(200);
    expect(consoleErrors).toEqual([]);
    expect(pageErrors).toEqual([]);

    // Dismiss Help overlay with Escape and confirm rain keeps animating cleanly.
    await page.keyboard.press("Escape");
    await page.waitForTimeout(400);
    const countBefore = await page.evaluate(
      () =>
        ((window as unknown as Record<string, unknown>)[
          "__lastAnsiFrameCount"
        ] as number) || 0,
    );
    await page.waitForTimeout(400);
    const countAfter = await page.evaluate(
      () =>
        ((window as unknown as Record<string, unknown>)[
          "__lastAnsiFrameCount"
        ] as number) || 0,
    );
    expect(countAfter).toBeGreaterThan(countBefore);
    expect(consoleErrors).toEqual([]);
    expect(pageErrors).toEqual([]);
  });
});
