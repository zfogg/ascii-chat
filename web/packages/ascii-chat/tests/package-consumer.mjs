import { execFileSync } from "node:child_process";
import { mkdir, mkdtemp, readdir, readFile, rm, writeFile } from "node:fs/promises";
import { createRequire } from "node:module";
import { dirname, resolve, sep } from "node:path";
import { fileURLToPath } from "node:url";

const packageDir = resolve(dirname(fileURLToPath(import.meta.url)), "..");
const buildDir = resolve(packageDir, "../../../build-wasm");
await mkdir(buildDir, { recursive: true });
const sample = await mkdtemp(resolve(buildDir, "npm-consumer-"));
const { version } = JSON.parse(
  await readFile(resolve(packageDir, "package.json"), "utf8"),
);
const runNpm = (args, cwd) => execFileSync("npm", args, { cwd, stdio: "inherit" });
try {
  runNpm(["pack", "--pack-destination", sample], packageDir);
  const packageManifest = JSON.parse(
    await readFile(resolve(packageDir, "dist/renderer-manifest.json"), "utf8"),
  );
  if (
    packageManifest.module !== "renderer"
    || !packageManifest.features?.renderLoop
    || !packageManifest.features?.pixelCallback
    || !packageManifest.codecs?.includes("raw")
  ) {
    throw new Error("Renderer capability manifest is incomplete");
  }
  await writeFile(
    resolve(sample, "package.json"),
    JSON.stringify({ private: true, type: "module" }),
  );
  runNpm(
    [
      "install",
      "--ignore-scripts",
      `./ascii-chat-${version}.tgz`,
    ],
    sample,
  );
  await writeFile(
    resolve(sample, "index.ts"),
    `import { CanvasRenderer, createRenderer, renderAscii, ColorMode, TextRenderer, type RendererModule } from "ascii-chat";
import { paletteTypes } from "ascii-chat/options";
import type { MainModule } from "ascii-chat/bindings";
import { RuntimeOptionsStore, type MirrorModule } from "ascii-chat/wasm";
import { cameraRateStore } from "ascii-chat/capture/cameraRate";
import { AnnexBVideoDecoder, openVideoSource, probeVideoCodecs, VideoUploadEncoder } from "ascii-chat/video";
import { createNetworkWasmModule, SocketBridge, WebRTCBridge } from "ascii-chat/network";
import { createCryptoWasmModule, inspectPublicKey, useKeyDetails } from "ascii-chat/crypto";
import { loadWasmModule, WorkerRequests } from "ascii-chat/util";
const factory: typeof CanvasRenderer.create = createRenderer;
const color: ColorMode = ColorMode.Truecolor;
const compatible = (module: MainModule): RendererModule => module;
const fromMirror = (module: MirrorModule) => CanvasRenderer.fromModule(module);
const renderGlyphs = () => renderAscii(new Uint8Array(32 * 32 * 4), 32, 32, {
  options: { renderer: TextRenderer.Glyph },
});
void [factory, color, compatible, fromMirror, renderGlyphs, paletteTypes.standard, RuntimeOptionsStore, cameraRateStore,
  AnnexBVideoDecoder, openVideoSource, probeVideoCodecs, VideoUploadEncoder, createNetworkWasmModule,
  SocketBridge, WebRTCBridge, createCryptoWasmModule, inspectPublicKey, useKeyDetails, loadWasmModule, WorkerRequests];
`,
  );
  const require = createRequire(import.meta.url);
  execFileSync(
    process.execPath,
    [
      require.resolve("typescript/bin/tsc"),
      "--noEmit",
      "--target",
      "ES2022",
      "--module",
      "NodeNext",
      "--moduleResolution",
      "NodeNext",
      "index.ts",
    ],
    { cwd: sample, stdio: "inherit" },
  );
  execFileSync(
    process.execPath,
    [
      "--input-type=module",
      "-e",
      `import { ColorMode, renderAscii } from "ascii-chat";
import { paletteTypes } from "ascii-chat/options";
import { RuntimeOptionsStore } from "ascii-chat/wasm";
import { probeVideoCodecs } from "ascii-chat/video";
if (ColorMode.Truecolor !== 3 || paletteTypes.standard !== 1 || typeof RuntimeOptionsStore !== "function"
  || typeof renderAscii !== "function") process.exit(1);
const { encode, decode } = await probeVideoCodecs(320, 240, 30);
if (!Array.isArray(encode) || !Array.isArray(decode)) process.exit(1);
for (const entry of ["renderer.wasm", "network.js", "network.wasm", "crypto.js", "crypto.wasm", "video", "react"])
  import.meta.resolve("ascii-chat/" + entry);`,
    ],
    { cwd: sample, stdio: "inherit" },
  );
  const assets = await readdir(resolve(sample, "node_modules/ascii-chat/dist/assets"));
  for (const worker of ["raster.worker", "faceFollow.worker", "cryptoKeyParser.worker", "browserHost.worker"]) {
    if (!assets.some((asset) => asset.startsWith(`${worker}-`) && asset.endsWith(".js"))) {
      throw new Error(`Packed ascii-chat package is missing ${worker}`);
    }
  }
  console.log(
    "Packed ascii-chat works in an isolated JavaScript and TypeScript project",
  );
} finally {
  if (!resolve(sample).startsWith(buildDir + sep)) {
    throw new Error("Refusing to clean outside build-wasm");
  }
  await rm(sample, { recursive: true, force: true });
}
