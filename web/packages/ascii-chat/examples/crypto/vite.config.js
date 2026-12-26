import { defineConfig } from "vite";

export default defineConfig({
  optimizeDeps: { exclude: ["ascii-chat/network", "ascii-chat/crypto", "ascii-chat/util"] },
  server: {
    headers: {
      "Cross-Origin-Opener-Policy": "same-origin",
      "Cross-Origin-Embedder-Policy": "require-corp",
    },
  },
});
