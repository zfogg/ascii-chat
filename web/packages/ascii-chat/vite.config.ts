import { readdirSync } from "node:fs";
import { isBuiltin } from "node:module";
import { defaultClientConditions, defineConfig } from "vite-plus";

const networkEntries = Object.fromEntries(
  readdirSync(new URL("./src/network", import.meta.url))
    .filter((file) => file.endsWith(".ts") && !["index.ts", "wasm.ts", "browserHost.worker.ts"].includes(file))
    .map((file) => [`network/${file.slice(0, -3)}`, `src/network/${file}`]),
);

export default defineConfig({
  base: "./",
  resolve: { conditions: ["ascii-chat-source", ...defaultClientConditions] },
  worker: { format: "es" },
  build: {
    target: "es2022",
    lib: {
      entry: {
        index: "src/index.ts",
        options: "src/options.ts",
        react: "src/react.ts",
        wasm: "src/wasm/index.ts",
        hooks: "src/hooks/index.ts",
        video: "src/video/index.ts",
        network: "src/network/index.ts",
        crypto: "src/crypto/index.ts",
        util: "src/util/index.ts",
        ...networkEntries,
        "capture/cameraRate": "src/capture/cameraRate.ts",
        "capture/faceFollow": "src/capture/faceFollow.ts",
        "http/node": "src/http/node.ts",
        "http/express": "src/http/express.ts",
        "http/fastify": "src/http/fastify.ts",
        "http/koa": "src/http/koa.ts",
      },
      formats: ["es"],
      cssFileName: "modals",
      fileName: (_format, entry) => `${entry}.js`,
    },
    rolldownOptions: {
      // This CommonJS shim requires React. Let the consumer's bundler resolve
      // it alongside the React peer instead of embedding a dynamic require.
      external: (id) => isBuiltin(id) || /^(react|react-dom|use-sync-external-store)(\/|$)/.test(id),
      output: { chunkFileNames: "[name]-[hash].js" },
    },
  },
});
