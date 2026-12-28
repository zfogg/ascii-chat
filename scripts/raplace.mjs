#!/usr/bin/env node
import { execFileSync, spawnSync } from "node:child_process";
import console from "node:console";
import { createHash } from "node:crypto";
import {
  chmodSync,
  copyFileSync,
  existsSync,
  mkdirSync,
  readFileSync,
  renameSync,
  rmSync,
  writeFileSync,
} from "node:fs";
import { homedir } from "node:os";
import { dirname, join, resolve } from "node:path";
import process from "node:process";
import { fileURLToPath } from "node:url";

const root = resolve(dirname(fileURLToPath(import.meta.url)), "..");
const releaseManifest = JSON.parse(
  readFileSync(resolve(root, ".raplace/release.json"), "utf8"),
);
const projectSpec = JSON.parse(
  readFileSync(resolve(root, ".raplace/cmake.json"), "utf8"),
);

const args = process.argv.slice(2);
let scope = "web";
let check = false;
let printBinary = false;
let noDownload = false;

for (let i = 0; i < args.length; i += 1) {
  const arg = args[i];
  if (arg === "--scope") {
    scope = args[++i] ?? "";
    if (!scope) throw new Error("--scope requires a snapshot group name");
  } else if (arg.startsWith("--scope=")) {
    scope = arg.slice("--scope=".length);
  } else if (arg === "--check") {
    check = true;
  } else if (arg === "--print-binary") {
    printBinary = true;
  } else if (arg === "--no-download") {
    noDownload = true;
  } else if (arg === "--help" || arg === "-h") {
    console.log(
      "Usage: node scripts/raplace.mjs [--scope <web|all|...>] [--check] [--print-binary] [--no-download]",
    );
    process.exit(0);
  } else {
    throw new Error(`Unknown argument: ${arg}`);
  }
}

function compareSemver(a, b) {
  const pa = a.split(".").map((n) => Number.parseInt(n, 10));
  const pb = b.split(".").map((n) => Number.parseInt(n, 10));
  for (let i = 0; i < Math.max(pa.length, pb.length); i += 1) {
    const diff = (pa[i] || 0) - (pb[i] || 0);
    if (diff !== 0) return diff;
  }
  return 0;
}

function checkBinary(executable, minVersion) {
  if (!executable) return null;
  const versionRun = spawnSync(executable, ["--version"], {
    encoding: "utf8",
    stdio: ["ignore", "pipe", "ignore"],
  });
  if (versionRun.error || versionRun.status !== 0) return null;
  const match = versionRun.stdout.trim().match(/^raplace\s+(\d+\.\d+\.\d+)/);
  if (!match) return null;
  if (minVersion && compareSemver(match[1], minVersion) < 0) return null;

  const helpRun = spawnSync(executable, ["render", "--help"], {
    encoding: "utf8",
    stdio: ["ignore", "pipe", "ignore"],
  });
  if (
    helpRun.error
    || helpRun.status !== 0
    || !helpRun.stdout.includes("--cache-dir")
    || !helpRun.stdout.includes("--config-types")
  ) {
    return null;
  }
  return { path: executable, version: match[1] };
}

function platformSpec() {
  const osMap = { linux: "linux", darwin: "darwin", win32: "windows" };
  const archMap = { x64: "amd64", arm64: "arm64" };
  const os = osMap[process.platform];
  const arch = archMap[process.arch];
  if (!os || !arch) {
    throw new Error(
      `Unsupported host platform for prebuilt raplace: ${process.platform}/${process.arch}`,
    );
  }
  return {
    key: `${os}-${arch}`,
    archiveExt: os === "windows" ? "zip" : "tar.gz",
    binName: os === "windows" ? "raplace.exe" : "raplace",
  };
}

function authHeaders() {
  const token = process.env.GITHUB_TOKEN || process.env.GH_TOKEN;
  const headers = { "User-Agent": "ascii-chat-raplace-bootstrap" };
  if (token) headers.Authorization = `Bearer ${token}`;
  return headers;
}

async function fetchBuffer(url) {
  const response = await fetch(url, { headers: authHeaders(), redirect: "follow" });
  if (!response.ok) {
    const error = new Error(`HTTP ${response.status} fetching ${url}`);
    error.status = response.status;
    throw error;
  }
  return Buffer.from(await response.arrayBuffer());
}

async function resolveExpectedSha256(platformKey, assetName, baseUrl) {
  const pinned = releaseManifest.sha256?.[platformKey];
  if (typeof pinned === "string" && /^[0-9a-f]{64}$/i.test(pinned)) {
    return pinned.toLowerCase();
  }
  const sumsText = (await fetchBuffer(`${baseUrl}/SHA256SUMS.txt`)).toString("utf8");
  for (const line of sumsText.split(/\r?\n/)) {
    const match = line.trim().match(/^([0-9a-f]{64})\s+\*?(.+)$/i);
    if (match && match[2].trim() === assetName) {
      return match[1].toLowerCase();
    }
  }
  throw new Error(`Checksum for ${assetName} not found in ${baseUrl}/SHA256SUMS.txt`);
}

function cacheBaseDir() {
  if (process.env.RAPLACE_BIN_CACHE_DIR) {
    return resolve(process.env.RAPLACE_BIN_CACHE_DIR);
  }
  if (existsSync(resolve(root, "node_modules"))) {
    return resolve(root, "node_modules/.cache/raplace");
  }
  return resolve(homedir(), ".cache/raplace");
}

function tryBuildBundled(minVersion) {
  const manifestPath = resolve(root, "deps/raplace/Cargo.toml");
  if (!existsSync(manifestPath)) return null;
  const cargoCheck = spawnSync("cargo", ["--version"], { stdio: "ignore" });
  if (cargoCheck.error || cargoCheck.status !== 0) return null;

  const targetDir = resolve(cacheBaseDir(), "cargo-target");
  console.log("Building bundled raplace from deps/raplace...");
  const build = spawnSync(
    "cargo",
    ["build", "--release", "--locked", "--manifest-path", manifestPath, "--target-dir", targetDir],
    { stdio: "inherit" },
  );
  if (build.error || build.status !== 0) return null;
  const binName = process.platform === "win32" ? "raplace.exe" : "raplace";
  const built = resolve(targetDir, "release", binName);
  return checkBinary(built, minVersion);
}

async function downloadRelease(spec) {
  const version = releaseManifest.version;
  const tag = `v${version}`;
  const repo = releaseManifest.repo;
  const baseUrl = `https://github.com/${repo}/releases/download/${tag}`;
  const assetName = `raplace-${tag}-${spec.key}.${spec.archiveExt}`;
  const assetUrl = `${baseUrl}/${assetName}`;

  const destDir = resolve(cacheBaseDir(), "bin", version, spec.key);
  const destBin = resolve(destDir, spec.binName);
  const cached = checkBinary(destBin, version);
  if (cached) return cached;

  console.log(`Downloading ${assetUrl}...`);
  const archiveBytes = await fetchBuffer(assetUrl);
  const expectedSha = await resolveExpectedSha256(spec.key, assetName, baseUrl);
  const actualSha = createHash("sha256").update(archiveBytes).digest("hex");
  if (actualSha !== expectedSha) {
    throw new Error(
      `SHA-256 mismatch for ${assetName}: expected ${expectedSha}, got ${actualSha}`,
    );
  }

  mkdirSync(destDir, { recursive: true });
  const stageDir = resolve(destDir, `.tmp-${process.pid}-${Date.now()}`);
  mkdirSync(stageDir, { recursive: true });
  try {
    const archivePath = resolve(stageDir, assetName);
    writeFileSync(archivePath, archiveBytes);
    if (spec.archiveExt === "zip") {
      execFileSync(
        "powershell",
        [
          "-NoProfile",
          "-NonInteractive",
          "-Command",
          `Expand-Archive -LiteralPath '${archivePath.replaceAll("'", "''")}' -DestinationPath '${
            stageDir.replaceAll("'", "''")
          }' -Force`,
        ],
        { stdio: "inherit" },
      );
    } else {
      execFileSync("tar", ["-xzf", archivePath, "-C", stageDir], { stdio: "inherit" });
    }
    const extracted = resolve(stageDir, spec.binName);
    if (!existsSync(extracted)) {
      throw new Error(`Downloaded archive ${assetName} did not contain ${spec.binName}`);
    }
    if (process.platform !== "win32") chmodSync(extracted, 0o755);
    renameSync(extracted, destBin);
  } finally {
    rmSync(stageDir, { recursive: true, force: true });
  }

  const verified = checkBinary(destBin, version);
  if (!verified) {
    throw new Error(`Downloaded raplace binary at ${destBin} failed verification`);
  }
  return verified;
}

async function resolveBinary() {
  const minVersion = releaseManifest.version;

  if (process.env.RAPLACE_EXECUTABLE) {
    const explicit = checkBinary(process.env.RAPLACE_EXECUTABLE, minVersion);
    if (!explicit) {
      throw new Error(
        `RAPLACE_EXECUTABLE (${process.env.RAPLACE_EXECUTABLE}) is missing or older than ${minVersion}`,
      );
    }
    return explicit;
  }

  const spec = platformSpec();
  const home = homedir();
  const candidates = [
    resolve(cacheBaseDir(), "bin", minVersion, spec.key, spec.binName),
    ...(process.platform === "win32"
      ? [resolve(home, "bin/raplace.exe")]
      : [resolve(home, ".local/bin/raplace")]),
    spec.binName,
  ];
  for (const candidate of candidates) {
    const found = checkBinary(candidate, minVersion);
    if (found) return found;
  }

  if (!noDownload) {
    try {
      return await downloadRelease(spec);
    } catch (downloadError) {
      const built = tryBuildBundled(minVersion);
      if (built) return built;
      throw new Error(
        `Unable to obtain raplace >= ${minVersion}: ${downloadError.message}. `
          + `Install raplace on PATH, set RAPLACE_EXECUTABLE, or publish ${releaseManifest.repo} tag v${minVersion}.`,
        { cause: downloadError },
      );
    }
  }

  const built = tryBuildBundled(minVersion);
  if (built) return built;
  throw new Error(
    `raplace >= ${minVersion} not found locally and --no-download was specified.`,
  );
}

function snapshotFiles(targetScope) {
  const groups = projectSpec.snapshots ?? {};
  if (targetScope === "all") {
    const seen = new Set();
    for (const items of Object.values(groups)) {
      for (const item of items) seen.add(item);
    }
    return [...seen];
  }
  if (!Object.hasOwn(groups, targetScope)) {
    throw new Error(
      `Unknown snapshot scope "${targetScope}". Available: all, ${Object.keys(groups).join(", ")}`,
    );
  }
  return groups[targetScope];
}

function normalizeEol(bytes) {
  return bytes.toString("utf8").replaceAll("\r\n", "\n");
}

function publishSnapshots(generatedDir, files, checkOnly) {
  const stale = [];
  for (const rel of files) {
    const src = resolve(generatedDir, rel);
    const dst = resolve(root, rel);
    if (!existsSync(src)) {
      throw new Error(`Expected rendered template output missing: ${src}`);
    }
    const srcBytes = readFileSync(src);
    if (checkOnly) {
      if (!existsSync(dst) || normalizeEol(srcBytes) !== normalizeEol(readFileSync(dst))) {
        stale.push(rel);
      }
      continue;
    }
    if (existsSync(dst) && srcBytes.equals(readFileSync(dst))) {
      continue;
    }
    mkdirSync(dirname(dst), { recursive: true });
    copyFileSync(src, dst);
  }
  if (stale.length > 0) {
    console.error("Stale Raplace generated files:");
    for (const file of stale) console.error(`  - ${file}`);
    console.error("Regenerate with: node scripts/raplace.mjs --scope " + scope);
    process.exit(1);
  }
}

const resolved = await resolveBinary();
if (printBinary) {
  console.log(resolved.path);
  process.exit(0);
}

const workBase = join(cacheBaseDir(), "render");
const generatedDir = join(workBase, "generated");
const cacheDir = join(workBase, "cache");
mkdirSync(workBase, { recursive: true });

execFileSync(
  resolved.path,
  [
    "render",
    "--root",
    root,
    "--output",
    generatedDir,
    "--cache-dir",
    cacheDir,
    "--config-types=project",
    "--verify-content",
    "--allow-overwrite",
  ],
  { stdio: "inherit" },
);

publishSnapshots(generatedDir, snapshotFiles(scope), check);
