import { defineConfig } from "vite-plus";

export default defineConfig({
  staged: {
    "*": () => "dprint check --staged --allow-no-files",
  },
  lint: {
    ignorePatterns: [
      "deps/**",
      "web/web/src/wasm/dist/**",
      ".deps-cache/**",
      "build*/**",
      "node_modules/**",
    ],
    options: { typeAware: true, typeCheck: true },
  },
});
