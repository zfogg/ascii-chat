import { execFileSync, spawnSync } from "node:child_process";
import { createHash } from "node:crypto";
import { readFileSync } from "node:fs";
import { resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { syncSnapshots } from "raplace";

const root = fileURLToPath(new URL("../", import.meta.url));
const websites = ["www", "discovery", "web"];
const packages = {
  www: "www",
  discovery: "discovery",
  web: "web",
  shared: "@ascii-chat/shared",
  asciiChatPackage: "ascii-chat",
  atlas: "ascii-chat-code-atlas",
};
const args = process.argv.slice(2);
const selected = new Set(args.length === 0 ? websites : args.includes("all") ? Object.keys(packages) : args);
for (const name of args) {
  if (name !== "all" && !Object.hasOwn(packages, name)) {
    throw new Error(`Unknown web build target: ${name}. Choose all, ${Object.keys(packages).join(", ")}.`);
  }
}

const env = { ...process.env };
function run(command, args, cwd = root) {
  const result = spawnSync(command, args, { cwd, env, stdio: "inherit" });
  if (result.error) throw result.error;
  if (result.status !== 0) process.exit(result.status ?? 1);
}

function git(args) {
  return execFileSync("git", args, { cwd: root, encoding: "utf8", stdio: ["ignore", "pipe", "ignore"] }).trim();
}

// The Vite configs embed the commit and sitemap modification time.
try {
  const [commit, date] = git(["log", "-1", "--format=%H%n%cI"]).split(/\r?\n/);
  env.ASCII_CHAT_BUILD_COMMIT = commit;
  env.ASCII_CHAT_BUILD_DATE = date;
} catch {
  // Vercel and Docker builds can run from a source archive.
  env.ASCII_CHAT_BUILD_COMMIT = "unknown";
  env.ASCII_CHAT_BUILD_DATE = new Date().toISOString().slice(0, 10);
}
env.ASCII_CHAT_BUILD_RUNTIME = `${process.platform}-${process.arch}-${process.version}`;

await syncSnapshots({ root, scope: "web", env });

if (selected.has("www") || selected.has("web")) {
  const wasmMode = env.ASCII_CHAT_WASM_ARTIFACT_DIR
    ? "--prepare"
    : env.VERCEL === "1"
    ? "--download-release"
    : selected.has("web")
    ? "--prepare"
    : "--publish-only";
  run(process.execPath, ["web/web/scripts/wasm-build.mjs", wasmMode]);
  env.ASCII_CHAT_WASM_PREPARED = "1";
}

if (selected.has("discovery") || (selected.has("www") && !env.VERCEL)) {
  const bash = process.platform === "win32"
    ? resolve(git(["--exec-path"]), "../../../bin/bash.exe")
    : "bash";
  if (selected.has("discovery")) {
    run(bash, ["scripts/generate-keys.sh"], resolve(root, "web/discovery"));
  }
  if (selected.has("www") && !env.VERCEL) {
    run(
      bash,
      [
        "-c",
        "if command -v cmake >/dev/null && command -v mandoc >/dev/null; then exec bash scripts/manpage-build.sh; fi",
      ],
      resolve(root, "web/www"),
    );
  }
}

if (selected.has("asciiChatPackage")) {
  const artifactDir = resolve(root, env.ASCII_CHAT_WASM_ARTIFACT_DIR ?? "build/web");
  const digest = createHash("sha256");
  for (const file of [
    "renderer.js",
    "renderer.wasm",
    "renderer-bindings.d.ts",
    "client.js",
    "client.wasm",
    "crypto.js",
    "crypto.wasm",
    "generated/ascii-chat/version.h",
  ]) {
    const bytes = readFileSync(resolve(artifactDir, file));
    digest.update(createHash("sha256").update(bytes).digest());
  }
  env.ASCII_CHAT_PACKAGE_WASM_HASH = digest.digest("hex");
}

if (selected.has("atlas")) {
  env.ASCII_CHAT_ATLAS_INPUT_HASH = execFileSync(
    "uv",
    ["run", "--no-project", "python", "generate.py", "--cache-key"],
    {
      cwd: resolve(root, "web/openai-sites/code-atlas"),
      env,
      encoding: "utf8",
    },
  ).trim();
}

run(process.execPath, [
  resolve(root, "node_modules/turbo/bin/turbo"),
  "run",
  "build:artifact",
  "--summarize",
  ...Array.from(selected, (name) => `--filter=${packages[name]}`),
]);
