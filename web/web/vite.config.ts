import react from "@vitejs/plugin-react";
import { execFileSync, execSync } from "child_process";
import { createHash } from "node:crypto";
import { cpSync, readFileSync } from "node:fs";
import path from "path";
import sitemap from "vite-plugin-sitemap";
import { defaultClientConditions, defineConfig } from "vite-plus";
import { service } from "../packages/shared/src/service.ts";

// Static checks load this config too. Publish only when Vite serves or builds the app.
function publishWasmAssets() {
  if (process.env.ASCII_CHAT_WASM_PREPARED === "1") return;
  execFileSync(
    process.execPath,
    [path.resolve(__dirname, "scripts/wasm-build.mjs"), "--publish-only"],
    { stdio: "inherit" },
  );
}
const wasmManifestPath = path.resolve(__dirname, "src/wasm/dist/manifest.json");
const wasmVersion = createHash("sha256")
  .update(readFileSync(wasmManifestPath))
  .digest("hex")
  .slice(0, 32);
const publicDirectory = path.resolve(__dirname, "public");
const wasmAssets = new Set(["manifest.json", "mirror.js", "mirror.wasm", "client.js", "client.wasm"]);

const getCommitSha = () => {
  // Check deployment platform environment variables in order
  const envVars = [
    process.env.VERCEL_GIT_COMMIT_SHA, // Vercel
    process.env.SOURCE_COMMIT, // Coolify
    process.env.GITHUB_SHA, // GitHub Actions
    process.env.CI_COMMIT_SHA, // GitLab
  ];

  for (const envVar of envVars) {
    if (envVar) {
      return envVar.substring(0, 8);
    }
  }

  try {
    return (process.env.ASCII_CHAT_BUILD_COMMIT || execSync("git rev-parse HEAD").toString().trim()).substring(0, 8);
  } catch {
    return "unknown";
  }
};

export default defineConfig({
  define: {
    __COMMIT_SHA__: JSON.stringify(getCommitSha()),
    __WASM_ASSET_BASE__: JSON.stringify(`/wasm/${wasmVersion}/`),
  },
  plugins: [
    {
      name: "wasm-assets",
      configureServer(server) {
        publishWasmAssets();
        server.watcher.add(wasmManifestPath);
        const reload = (file: string) => {
          if (path.resolve(file) === wasmManifestPath) void server.restart();
        };
        server.watcher.on("change", reload);
        server.httpServer?.once("close", () => {
          server.watcher.off("change", reload);
        });
      },
      configurePreviewServer() {
        publishWasmAssets();
      },
    },
    {
      name: "wasm-assets-build",
      apply: "build",
      buildStart: publishWasmAssets,
      writeBundle({ dir }) {
        // The dev server keeps older WASM versions for open tabs. Production
        // bundles carry only the verified version used by this build.
        cpSync(publicDirectory, dir ?? "dist", {
          recursive: true,
          filter(source) {
            const [directory, name, file] = path.relative(publicDirectory, source).split(path.sep);
            return directory !== "wasm" || !name || wasmAssets.has(name)
              || (name === wasmVersion && (!file || wasmAssets.has(file)));
          },
        });
      },
    },
    react(),
    sitemap({
      hostname: service.webSite,
      dynamicRoutes: ["/", "/mirror", "/client", "/discovery"],
      changefreq: "daily",
      priority: 1.0,
      lastmod: process.env.ASCII_CHAT_BUILD_DATE ? new Date(process.env.ASCII_CHAT_BUILD_DATE) : new Date(),
    }),
  ],
  resolve: {
    conditions: ["ascii-chat-source", ...defaultClientConditions],
    alias: {
      "@": path.resolve(__dirname, "./src"),
      "@ascii-chat/shared": path.resolve(__dirname, "../packages/shared/src"),
    },
    extensions: [".ts", ".tsx", ".js", ".jsx"],
    dedupe: ["react", "react-dom", "react-helmet-async"],
  },
  server: {
    // Development: http://localhost:3000
    // Production: https://web.ascii-chat.com
    // API proxy: /api requests route to localhost:3001 (via API_PORT env var)
    port: service.webDevPort,
    headers: {
      "Cross-Origin-Embedder-Policy": "require-corp",
      "Cross-Origin-Opener-Policy": "same-origin",
      "Access-Control-Allow-Origin": "*",
      "Cross-Origin-Resource-Policy": "cross-origin",
    },
    proxy: {
      "/api": {
        target: `http://localhost:${process.env.API_PORT || service.webApiDevPort}`,
        changeOrigin: true,
      },
      "/fonts": {
        target: `http://localhost:${service.wwwDevPort}`,
        changeOrigin: true,
      },
    },
  },
  build: {
    copyPublicDir: false,
    target: "esnext",
    minify: "terser",
    chunkSizeWarningLimit: 600,
    rollupOptions: {
      input: {
        main: "./index.html",
        404: "./404.html",
      },
      output: {
        manualChunks(id) {
          // Terminal library
          if (id.includes("xterm")) {
            return "xterm";
          }
          // Dependencies
          if (id.includes("node_modules")) {
            return "deps";
          }
        },
      },
    },
  },
  worker: {
    format: "es",
  },
  optimizeDeps: {
    exclude: ["@ffmpeg/ffmpeg", "@ffmpeg/util"],
  },
});
