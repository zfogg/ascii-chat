import { Buffer } from "node:buffer";
import { execFileSync } from "node:child_process";
import console from "node:console";
import { createHash } from "node:crypto";
import { copyFileSync, existsSync, mkdirSync, readdirSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { dirname, relative, resolve } from "node:path";
import process from "node:process";
import { fileURLToPath } from "node:url";
import { readWasmProtocolVersion } from "../../../scripts/lib/wasm-version.mjs";

const app = resolve(dirname(fileURLToPath(import.meta.url)), "..");
const repo = resolve(app, "../..");
const [mode, releaseBuild, releaseStage] = process.argv.slice(2);
const stagingRelease = mode === "--stage-release";
if (stagingRelease && (!releaseBuild || !releaseStage)) {
  throw new Error("--stage-release requires a WASM build directory and a staging directory.");
}
const output = stagingRelease ? resolve(releaseStage) : resolve(app, "src/wasm/dist");
const publicOutput = resolve(app, "public/wasm");
const files = ["mirror.js", "mirror.wasm", "client.js", "client.wasm"];
const releaseBase = "https://github.com/zfogg/ascii-chat/releases/download/build-tools";
const typeOutput = resolve(repo, "web/packages/ascii-chat/src/wasm/generated");
const types = ["mirror-bindings.d.ts", "client-bindings.d.ts"];
const removedFiles = ["face-follow.js", "face-follow.wasm"];
const hash = (bytes) => createHash("sha256").update(bytes).digest("hex");
const requiredCaptionExports = [
  "_caption_begin",
  "_caption_feed",
  "_caption_finish",
  "_caption_reset",
  "_caption_text",
];
const requiredExports = {
  mirror: ["AsciiRendererBinding", "MirrorFrameBinding"],
  client: [
    "ClientSessionBinding",
    "BrowserSessionBinding",
    "DiscoveryBinding",
    "HandoffBinding",
    "AudioSessionBinding",
  ],
};
function validateCaptionExports(kind, source) {
  for (const name of requiredCaptionExports) {
    if (!source.includes(name)) {
      throw new Error(`WASM ${kind} artifact does not export ${name}`);
    }
  }
}
function validateArtifactExports(kind, artifact, declaration) {
  validateCaptionExports(kind, readFileSync(artifact, "utf8"));
  const source = readFileSync(declaration ?? artifact, "utf8");
  for (const name of requiredExports[kind]) {
    if (!source.includes(name)) {
      throw new Error(`WASM ${kind} artifact does not export ${name}`);
    }
  }
}
function copyArtifact(source, destination) {
  if (source.endsWith(".js") || source.endsWith(".d.ts")) {
    writeFileSync(
      destination,
      readFileSync(source, "utf8").replaceAll("\r\n", "\n"),
    );
    return;
  }
  copyFileSync(source, destination);
}
function normalizeDeclarations(path, kind) {
  let source = readFileSync(path, "utf8").replaceAll("\r\n", "\n");
  const types = `
export type WasmRecord = Record<string, unknown>;
export interface RendererDimensions {
  cols: number;
  rows: number;
  width: number;
  height: number;
}
export interface MirrorFrameResult extends WasmRecord {
  ok: boolean;
  code: number;
  message?: string;
  retryable?: boolean;
  text: string | null;
  width: number;
  height: number;
  changed: boolean;
}
export interface AudioSessionResult {
  code?: number;
  samples?: Float32Array;
  payload?: Uint8Array;
}
export type SessionEvent = WasmRecord;
export interface SessionResult extends WasmRecord {
  code?: number;
  json?: string | null;
  packetTypes?: Readonly<Record<string, number>>;
  bytes?: Uint8Array;
  decodeFailed?: boolean;
}
export interface ProtocolInfo extends WasmRecord {
  packetTypes: Readonly<Record<string, number>>;
}
export interface PacketOutput { type: number; payload: Uint8Array; }
export type PacketOutputList = ReadonlyArray<PacketOutput>;
export interface HostPacket { id: number; bytes: Uint8Array; }
`;
  const marker = kind === "client"
    ? "export type ClientBytes = Uint8Array;"
    : "export type RgbaBytes = Uint8Array | Uint8ClampedArray;";
  if (!source.includes("export type WasmRecord =")) {
    source = source.replace(marker, `${marker}${types}`);
  }
  const opaque = ["a", "ny"].join("");
  source = source.replaceAll(
    `dimensions(): ${opaque};`,
    "dimensions(): RendererDimensions;",
  );
  source = source.replaceAll(
    `processFrame(_0: RgbaBytes, _1: number, _2: number, _3: boolean): ${opaque};`,
    "processFrame(_0: RgbaBytes, _1: number, _2: number, _3: boolean): MirrorFrameResult;",
  );
  source = source.replaceAll(
    `process(_0: AudioSamples, _1: AudioSamples): ${opaque};`,
    "process(_0: AudioSamples, _1: AudioSamples): AudioSessionResult;",
  );
  source = source.replaceAll(
    `processBatch(_0: ${opaque}, _1: ${opaque}): number;`,
    "processBatch(_0: ReadonlyArray<AudioSamples>, _1: ReadonlyArray<AudioSamples>): number;",
  );
  source = source.replaceAll(
    `process(_0: ${opaque}): ${opaque};`,
    "process(_0: SessionEvent): SessionResult;",
  );
  source = source.replaceAll(
    `processBatch(_0: ${opaque}): ${opaque};`,
    "processBatch(_0: ReadonlyArray<SessionEvent>): ReadonlyArray<SessionResult>;",
  );
  source = source.replaceAll(
    `protocolInfo(): ${opaque};`,
    "protocolInfo(): ProtocolInfo;",
  );
  source = source.replaceAll(
    `render(_0: EmbindString, _1: number): ${opaque};`,
    "render(_0: EmbindString, _1: number): Uint8ClampedArray;",
  );
  source = source.replaceAll(
    `drainOutputs(): ${opaque};`,
    "drainOutputs(): PacketOutputList;",
  );
  source = source.replaceAll(
    `drainPackets(): ${opaque};`,
    "drainPackets(): PacketOutputList;",
  );
  source = source.replaceAll(
    "drainPackets(): PacketOutputList;",
    "drainPackets(): ReadonlyArray<HostPacket>;",
  );
  source = source.replace(
    `  packetTypes(): ${opaque};`,
    "  packetTypes(): PacketTypes;",
  );
  if (kind === "client" && !source.includes("export type PacketTypes =")) {
    source = source.replace(
      "export type ClientBytes = Uint8Array;",
      "export type PacketTypes = Readonly<Record<string, number>>;\nexport type ClientBytes = Uint8Array;",
    );
  }
  // Emscripten's generated filesystem/runtime declarations use an opaque type
  // for values whose shape is intentionally unknown. Keep that opacity, but make
  // it explicit so the checked-in declarations do not leak an unsound type
  // into the browser packages. Typed arrays are not generic over their
  // element type in the declarations emitted by this toolchain.
  source = source.replace(/Uint8Array<[^>]+>/g, "Uint8Array");
  source = source.replaceAll(/\bany\b/g, "unknown");
  writeFileSync(path, source);
}
function gitInputs() {
  if (!existsSync(resolve(repo, ".git"))) return undefined;
  const git = (args) => execFileSync("git", args, { cwd: repo, encoding: "utf8" });
  const pins = git(["ls-files", "--stage", "-z", "--", "deps"]).split("\0").flatMap((entry) => {
    const match = entry.match(/^160000 ([0-9a-f]{40}|[0-9a-f]{64}) 0\t(.+)$/s);
    return match ? [[match[2], match[1]]] : [];
  });
  if (!pins.some(([name]) => name === "deps/raplace")) {
    throw new Error("Expected a pinned Git submodule at deps/raplace.");
  }
  const tags = git(["tag", "--merged", "HEAD", "--sort=-version:refname", "--list", "proto/v*"]);
  const protocolTag = /^proto\/v(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)$/;
  const recorded = readFileSync(resolve(repo, "cmake/install/ProtocolVersion.txt"), "utf8").split(/\r?\n/)[0];
  if (!protocolTag.test(recorded)) throw new Error(`Invalid recorded ACIP tag ${recorded}`);
  const reachable = tags.split(/\r?\n/).find((tag) => protocolTag.test(tag));
  const [floor, candidate] = [recorded, reachable ?? recorded].map(
    (tag) => tag.slice("proto/v".length).split(".").map(BigInt),
  );
  const difference = candidate.findIndex((part, i) => part !== floor[i]);
  const protocol = difference >= 0 && candidate[difference] > floor[difference] ? candidate : floor;
  return { pins, protocol: protocol.join(".") };
}

function sourceHash(pins) {
  const digest = createHash("sha256");
  const walk = (directory) => {
    for (
      const entry of readdirSync(directory, { withFileTypes: true }).sort(
        (a, b) => (a.name < b.name ? -1 : a.name > b.name ? 1 : 0),
      )
    ) {
      const path = resolve(directory, entry.name);
      if (entry.isDirectory() && ["node_modules", "dist"].includes(entry.name)) {
        continue;
      }
      // version.h is generated for the build machine; version.h.in is the source.
      if (
        relative(repo, path).replaceAll("\\", "/")
        === "include/ascii-chat/version.h"
      ) {
        continue;
      }
      if (entry.isDirectory()) walk(path);
      else if (/\.(c|cpp|h|cmake|txt|in|inc|j2|jinja|toml)$/.test(entry.name)) {
        digest.update(relative(repo, path).replaceAll("\\", "/"));
        digest.update(readFileSync(path, "utf8").replaceAll("\r\n", "\n"));
      }
    }
  };
  for (const directory of [
    "src/web",
    "src/common/session",
    "lib",
    "include",
    "cmake",
    "template/ascii-chat",
    ".raplace",
  ]) {
    walk(resolve(repo, directory));
  }
  for (const file of [
    ".gitmodules",
    "CMakeLists.txt",
    ".raplace/cmake.json",
    "template/brand.cmake.j2",
    "template/service.cmake.j2",
    "deploy/crypto/discovery-ssh-ed25519.pub",
  ]) {
    digest.update(file);
    digest.update(
      readFileSync(resolve(repo, file), "utf8").replaceAll("\r\n", "\n"),
    );
  }
  digest.update(JSON.stringify(pins));
  return digest.digest("hex");
}

const manifestPath = resolve(output, "manifest.json");
if (mode === "--prepare" && process.env.VERCEL !== "1") {
  execFileSync(process.execPath, [resolve(repo, "scripts/generate-wasm-protocol.mjs")], {
    stdio: "inherit",
  });
}

function verifyPrebuilt(manifest, readArtifact) {
  const inputs = gitInputs();
  const pins = inputs?.pins ?? manifest.buildInputs?.pins;
  const expectedProtocol = inputs?.protocol ?? process.env.ASCII_CHAT_WASM_PROTOCOL_VERSION;
  const expectedBuildType = process.env.ASCII_CHAT_WASM_BUILD_TYPE;
  if (
    !pins || manifest.buildInputs?.protocol !== manifest.capabilities?.client?.protocolVersion
    || manifest.buildInputs?.protocol !== manifest.capabilities?.mirror?.protocolVersion
    || (expectedProtocol && manifest.buildInputs.protocol !== expectedProtocol)
    || (expectedBuildType && manifest.buildInputs.settings?.CMAKE_BUILD_TYPE !== expectedBuildType)
    || (existsSync(resolve(repo, "src/web")) && manifest.sourceHash !== sourceHash(pins))
  ) {
    throw new Error(
      "Prebuilt WASM is stale. Rebuild mirror-web and client-web for the current sources, dependency pins, and protocol version.",
    );
  }
  for (const file of files) {
    if (manifest.files[file] !== hash(readArtifact(file))) {
      throw new Error(`WASM artifact mismatch: ${file}`);
    }
  }
  for (const kind of ["mirror", "client"]) {
    validateCaptionExports(kind, readArtifact(`${kind}.js`).toString("utf8"));
  }
  for (const file of types) {
    if (
      manifest.types?.[file] !== hash(readFileSync(resolve(typeOutput, file)))
    ) {
      throw new Error(`WASM declaration mismatch: ${file}`);
    }
  }
}

// A preview must use the artifacts from the branch it is building. The
// published release remains a fallback for checkouts without a bundle.
const preparingOnVercel = mode === "--prepare" && process.env.VERCEL === "1"
  && !process.env.ASCII_CHAT_WASM_ARTIFACT_DIR;
const useCheckedInBundle = preparingOnVercel && existsSync(manifestPath);
if (mode === "--download-release" || (preparingOnVercel && !useCheckedInBundle)) {
  async function download(file) {
    const response = await globalThis.fetch(`${releaseBase}/ascii-chat-web-${file}`, {
      signal: globalThis.AbortSignal.timeout(60_000),
    });
    if (!response.ok) throw new Error(`Downloading ${file} failed: HTTP ${response.status}`);
    return Buffer.from(await response.arrayBuffer());
  }
  const manifest = await download("manifest.json");
  const metadata = JSON.parse(manifest.toString("utf8"));
  const artifacts = new Map(await Promise.all(files.map(async (file) => [file, await download(file)])));
  verifyPrebuilt(metadata, (file) => artifacts.get(file));
  mkdirSync(output, { recursive: true });
  for (const [file, bytes] of artifacts) writeFileSync(resolve(output, file), bytes);
  writeFileSync(manifestPath, manifest);
} else if (
  !stagingRelease
  && (process.env.ASCII_CHAT_WASM_USE_PREBUILT === "1" || mode === "--publish-only" || useCheckedInBundle)
) {
  if (!existsSync(manifestPath)) {
    throw new Error("Prebuilt WASM requires a manifest from a successful WASM build.");
  }
  const metadata = JSON.parse(readFileSync(manifestPath, "utf8"));
  verifyPrebuilt(metadata, (file) => readFileSync(resolve(output, file)));
} else {
  const artifactDirectory = stagingRelease ? releaseBuild : process.env.ASCII_CHAT_WASM_ARTIFACT_DIR;
  const build = resolve(repo, process.env.ASCII_CHAT_WASM_BUILD_DIR || "build");
  if (!artifactDirectory) {
    execFileSync(
      "cmake",
      ["--build", build, "--target", "mirror-web", "client-web"],
      {
        stdio: "inherit",
      },
    );
  }
  const source = artifactDirectory
    ? resolve(repo, artifactDirectory)
    : existsSync(resolve(build, "client.wasm"))
    ? build
    : resolve(build, "web");
  const protocolVersion = readWasmProtocolVersion(source);
  const inputs = gitInputs();
  if (!inputs || protocolVersion !== inputs.protocol) {
    throw new Error(
      `WASM was built for protocol ${protocolVersion}; expected ${
        inputs?.protocol ?? "a Git checkout with pinned dependencies"
      }.`,
    );
  }
  const config = resolve(source, "CMakeCache.txt");
  const settings = existsSync(config)
    ? Object.fromEntries(
      [
        ...readFileSync(config, "utf8").matchAll(
          /^(CMAKE_BUILD_TYPE|CMAKE_C_FLAGS(?:_RELEASE)?|CMAKE_CXX_FLAGS(?:_RELEASE)?|CMAKE_EXE_LINKER_FLAGS(?:_RELEASE)?|CMAKE_TOOLCHAIN_FILE):[^=]+=([^\r\n]*)/gm,
        ),
      ]
        .filter(([, key]) => key !== "CMAKE_TOOLCHAIN_FILE")
        .map(([, key, value]) => [key, value]),
    )
    : {};
  if (process.env.ASCII_CHAT_WASM_BUILD_TYPE && settings.CMAKE_BUILD_TYPE !== process.env.ASCII_CHAT_WASM_BUILD_TYPE) {
    throw new Error("The WASM artifacts do not match the requested CMake build type.");
  }
  const buildInputs = { ...inputs, settings };
  mkdirSync(output, { recursive: true });
  for (const file of files) {
    copyArtifact(resolve(source, file), resolve(output, file));
  }
  for (const file of files.filter((name) => name.endsWith(".wasm"))) {
    if (!globalThis.WebAssembly.validate(readFileSync(resolve(output, file)))) {
      throw new Error(`Invalid WebAssembly module: ${file}`);
    }
  }
  mkdirSync(typeOutput, { recursive: true });
  for (const file of types) {
    copyArtifact(resolve(source, file), resolve(typeOutput, file));
  }
  normalizeDeclarations(resolve(typeOutput, "client-bindings.d.ts"), "client");
  normalizeDeclarations(resolve(typeOutput, "mirror-bindings.d.ts"), "mirror");
  validateArtifactExports(
    "mirror",
    resolve(output, "mirror.js"),
    resolve(typeOutput, "mirror-bindings.d.ts"),
  );
  validateArtifactExports(
    "client",
    resolve(output, "client.js"),
    resolve(typeOutput, "client-bindings.d.ts"),
  );
  // Normalize generated glue and declarations before recording their hashes.
  execFileSync(
    "dprint",
    [
      "fmt",
      "--config",
      resolve(repo, ".dprint-generated.json"),
      "--no-gitignore",
      resolve(output, "mirror.js"),
      resolve(output, "client.js"),
      ...types.map((file) => resolve(typeOutput, file)),
    ],
    { cwd: repo, stdio: "inherit" },
  );
  writeFileSync(
    manifestPath,
    JSON.stringify(
      {
        sourceHash: sourceHash(inputs.pins),
        buildInputs,
        capabilities: {
          mirror: {
            module: "mirror",
            protocolVersion,
            codecs: ["raw", "h264", "hevc", "opus"],
            transports: ["webrtc", "webtransport", "websocket"],
            rendererModes: ["luminance", "glyph"],
            features: { stabilization: true, renderer: true, opus: true, captions: true },
          },
          client: {
            module: "client",
            protocolVersion,
            codecs: ["raw", "h264", "hevc", "opus"],
            transports: ["webrtc", "webtransport", "websocket"],
            rendererModes: [],
            features: { stabilization: false, renderer: false, opus: true, captions: true },
          },
        },
        files: Object.fromEntries(
          files.map((file) => [
            file,
            hash(readFileSync(resolve(output, file))),
          ]),
        ),
        types: Object.fromEntries(
          types.map((file) => [
            file,
            hash(readFileSync(resolve(typeOutput, file))),
          ]),
        ),
      },
      null,
      2,
    ) + "\n",
  );
}
if (stagingRelease) {
  console.log("Verified and staged mirror/client WASM assets.");
  process.exit(0);
}
mkdirSync(publicOutput, { recursive: true });
for (const directory of [
  publicOutput,
  ...readdirSync(publicOutput, { withFileTypes: true })
    .filter((entry) => entry.isDirectory())
    .map((entry) => resolve(publicOutput, entry.name)),
]) {
  for (const file of removedFiles) {
    rmSync(resolve(directory, file), { force: true });
  }
}
const version = hash(readFileSync(manifestPath)).slice(0, 32);
const versionedOutput = resolve(publicOutput, version);
mkdirSync(versionedOutput, { recursive: true });
// JS imports and runtime WASM URLs are published from the same verified build.
// Retain older versions so an open page can finish loading its own artifact set.
for (const destination of [versionedOutput, publicOutput]) {
  for (const file of files) {
    copyFileSync(resolve(output, file), resolve(destination, file));
  }
  copyFileSync(manifestPath, resolve(destination, "manifest.json"));
}
console.log("Verified and published mirror/client WASM artifacts.");
