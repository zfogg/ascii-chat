/// <reference types="node" />

import { defineConfig } from "@playwright/test";
import { fileURLToPath } from "node:url";
import base from "./playwright.config";

// Keep hardware, native-server, and performance diagnostics out of PR checks.
// The transport spec uses real browser WebSockets against a local test server.
export default defineConfig({
  ...base,
  testMatch: [
    "error-overlay.integration.spec.ts",
    "connection-ci.spec.ts",
    "crypto-key-lock.spec.ts",
    "settings-lifecycle.spec.ts",
    "settings-persistence.spec.ts",
    "session-ui.spec.ts",
    "mirror-file-upload.spec.ts",
    "wasm-assets.spec.ts",
    "seed.spec.ts",
    "runtime-settings.spec.ts",
    "face-follow.spec.ts",
    "screen-sharing.spec.ts",
    "captions.spec.ts",
  ],
  grepInvert:
    /connected web client shows its C network logs|native host applies live browser settings|@native-captions/,
  workers: 1,
  timeout: 60_000,
  retries: 0,
  reporter: [
    ["list"],
    [
      "html",
      {
        open: "never",
        outputFolder: fileURLToPath(
          new URL("./playwright-report", import.meta.url),
        ),
      },
    ],
    [
      "junit",
      {
        outputFile: fileURLToPath(
          new URL("./test-results/playwright.xml", import.meta.url),
        ),
      },
    ],
  ],
  use: {
    ...base.use,
    trace: "retain-on-failure",
    video: "retain-on-failure",
  },
  webServer: {
    command: "vp dev --host 127.0.0.1 --port 3000 --strictPort",
    url: "http://127.0.0.1:3000",
    reuseExistingServer: false,
    timeout: 120_000,
  },
});
