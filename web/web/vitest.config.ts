import react from "@vitejs/plugin-react";
import path from "path";
import { defaultServerConditions, defineConfig } from "vite-plus";

export default defineConfig({
  define: {
    // Vite replaces this in the application build. Mirror it here so modules
    // shared with the application can be imported by Vitest.
    __COMMIT_SHA__: JSON.stringify("test"),
  },
  plugins: [react()],
  test: {
    server: { deps: { inline: ["ascii-chat"] } },
    globals: true,
    environment: "jsdom",
    setupFiles: "./tests/setup.ts",
    testTimeout: 15_000,
    include: ["tests/**/*.test.ts", "tests/**/*.test.tsx"],
    exclude: ["tests/e2e/**/*"],
  },
  resolve: {
    conditions: ["ascii-chat-source", ...defaultServerConditions],
    alias: {
      "@": path.resolve(__dirname, "./src"),
      "@ascii-chat/shared": path.resolve(__dirname, "../packages/shared/src"),
    },
  },
});
