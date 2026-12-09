import { fileURLToPath } from "node:url";
import { defaultClientConditions, defineConfig } from "vite-plus";

// Keep dependency discovery and hot reload from navigating live handshake tests.
export default defineConfig({
  resolve: {
    conditions: ["ascii-chat-source", ...defaultClientConditions],
    alias: {
      "@ascii-chat/shared": fileURLToPath(
        new URL("../../../packages/shared/src", import.meta.url),
      ),
    },
  },
  optimizeDeps: { entries: ["tests/network/crypto-policy.html"] },
  server: {
    host: "127.0.0.1",
    port: 30831,
    strictPort: true,
    hmr: false,
    headers: {
      "Cross-Origin-Embedder-Policy": "require-corp",
      "Cross-Origin-Opener-Policy": "same-origin",
    },
  },
});
