import { fileURLToPath } from "node:url";
import { expect, type Page, test } from "./browser-fixture";

function moduleUrl(path: string): string {
  return (
    "/@fs/" +
    fileURLToPath(new URL(path, import.meta.url))
      .replaceAll("\\", "/")
      .replace(/^\/+/, "")
  );
}

const mirrorModuleUrl = moduleUrl(
  "../../../packages/shared/src/wasm/mirror.ts",
);
const rasterWorkerUrl = moduleUrl(
  "../../../packages/shared/src/components/AsciiRenderer/RasterWorker.ts",
);

async function openMirror(page: Page, seed?: string) {
  const query = seed === undefined ? "" : `?${new URLSearchParams({ seed })}`;
  await page.goto(`/mirror${query}`, { waitUntil: "domcontentloaded" });
  await expect
    .poll(() =>
      page.evaluate(async (url) => {
        return Boolean((await import(url)).getMirrorModule());
      }, mirrorModuleUrl),
    )
    .toBe(true);
}

async function renderSeededFrame(page: Page) {
  return page.evaluate(async (url) => {
    const { RasterWorker } = await import(url);
    const cols = 40;
    const rows = 16;
    const text =
      "\x1b[H" +
      Array.from(
        { length: rows },
        () => "\x1b[38;2;70;210;180m" + "@".repeat(cols),
      ).join("\r\n");
    const pixels = await new Promise<Uint8ClampedArray<ArrayBuffer>>(
      (resolve, reject) => {
        const worker = new RasterWorker(
          "mirror",
          (result: { pixels: Uint8ClampedArray<ArrayBuffer> }) => {
            worker.close();
            resolve(result.pixels);
          },
          (error: Error) => {
            worker.close();
            reject(error);
          },
        );
        worker.write({ text, cols, rows, matrix: false, zalgo: 9 });
      },
    );
    const digest = await crypto.subtle.digest("SHA-256", pixels);
    return Array.from(new Uint8Array(digest));
  }, rasterWorkerUrl);
}

test("UTF-8 URL seeds reproduce WASM raster output across reloads", async ({
  page,
}) => {
  await openMirror(page, "星雨🌈 + 42");
  const original = await renderSeededFrame(page);
  await page.reload({ waitUntil: "domcontentloaded" });
  await expect
    .poll(() =>
      page.evaluate(async (url) => {
        return Boolean((await import(url)).getMirrorModule());
      }, mirrorModuleUrl),
    )
    .toBe(true);
  expect(await renderSeededFrame(page)).toEqual(original);

  await openMirror(page, "星雨🌈 + 43");
  expect(await renderSeededFrame(page)).not.toEqual(original);
});

test("C rejects a second seed and JavaScript blocks URL changes", async ({
  page,
}) => {
  await openMirror(page, "");
  const status = await page.evaluate(async (url) => {
    const module = (await import(url)).getMirrorModule();
    return module.configureRandomSeed(true, "星");
  }, mirrorModuleUrl);
  expect(status).not.toBe(0);

  for (const edit of ["pushState", "replaceState"] as const) {
    await expect(
      page.evaluate((method) => {
        window.history[method](null, "", "?seed=different");
      }, edit),
    ).rejects.toThrow(`WASM seed rejected (${status})`);
    expect(new URL(page.url()).searchParams.get("seed")).toBe("");
  }
  await expect(
    page.evaluate(() => window.history.replaceState(null, "", "?zalgo=2")),
  ).rejects.toThrow(/WASM seed rejected/);
  await page.evaluate(() =>
    window.history.replaceState(null, "", "?seed=&zalgo=2"),
  );
  expect(new URL(page.url()).searchParams.get("zalgo")).toBe("2");
  await page.evaluate(() =>
    window.history.pushState(null, "", "/client?zalgo=2"),
  );
  expect(new URL(page.url()).searchParams.get("seed")).toBe("");

  await openMirror(page);
  await expect(
    page.evaluate(() => {
      window.history.replaceState(null, "", "?seed=added");
    }),
  ).rejects.toThrow(`WASM seed rejected (${status})`);
});

test("client WASM also locks the startup URL seed", async ({ page }) => {
  await page.goto("/client?seed=client");
  const status = await page.evaluate(async (url) => {
    const { getClientWasmModule, initClientWasm } = await import(url);
    await initClientWasm();
    return getClientWasmModule().configureRandomSeed(false, "");
  }, "/src/wasm/client.ts");
  expect(status).not.toBe(0);
  await expect(
    page.evaluate(() => {
      window.history.replaceState(null, "", "?seed=changed");
    }),
  ).rejects.toThrow(`WASM seed rejected (${status})`);
  expect(new URL(page.url()).searchParams.get("seed")).toBe("client");
});
