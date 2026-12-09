import { copyFile, mkdir, readFile, writeFile } from "node:fs/promises";
import { resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { readWasmProtocolVersion } from "../../../scripts/lib/wasm-version.mjs";

const repo = fileURLToPath(new URL("../../../", import.meta.url));
const build = resolve(
  repo,
  // renderer-web is emitted beside the other CMake WASM targets. Keep an
  // override for release packaging, but make the repository build work with
  // the normal `cmake --build build/web --target renderer-web` layout.
  process.env.ASCII_CHAT_WASM_ARTIFACT_DIR ?? "build/web",
);
const dest = new URL("./dist/", import.meta.url);
const protocolVersion = readWasmProtocolVersion(build);
await mkdir(dest, { recursive: true });
for (
  const file of ["renderer.js", "renderer.wasm", "renderer-bindings.d.ts", "client.js", "client.wasm", "crypto.wasm"]
) {
  await copyFile(resolve(build, file), new URL(file, dest));
}
await copyFile(resolve(build, "crypto.js"), new URL("crypto-engine.js", dest));
const bindings = "wasm/generated/";
await mkdir(new URL(bindings, dest), { recursive: true });
for (const file of ["mirror-bindings.d.ts", "client-bindings.d.ts"]) {
  await copyFile(new URL(`src/${bindings}${file}`, import.meta.url), new URL(`${bindings}${file}`, dest));
}
const rendererSource = await readFile(new URL("renderer.js", dest), "utf8");
const rendererTypes = await readFile(
  new URL("renderer-bindings.d.ts", dest),
  "utf8",
);
if (!rendererSource.length) {
  throw new Error("Renderer JavaScript artifact is empty");
}
for (const binding of ["AsciiRendererBinding"]) {
  if (!rendererTypes.includes(binding)) {
    throw new Error(`Renderer artifact does not export ${binding}`);
  }
}
await copyFile(
  new URL("../../../LICENSE.txt", import.meta.url),
  new URL("LICENSE.txt", dest),
);
await writeFile(
  new URL("renderer-manifest.json", dest),
  `${
    JSON.stringify(
      {
        module: "renderer",
        protocolVersion,
        codecs: ["raw"],
        transports: [],
        rendererModes: ["luminance", "glyph"],
        features: {
          stabilization: true,
          frameStabilization: true,
          faceStabilization: false,
          renderLoop: true,
          pixelCallback: true,
        },
      },
      null,
      2,
    )
  }\n`,
);
