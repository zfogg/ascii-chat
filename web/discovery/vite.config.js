import react from "@vitejs/plugin-react";
import { execSync } from "child_process";
import dotenv from "dotenv";
import path from "path";
import { fileURLToPath } from "url";
import sitemap from "vite-plugin-sitemap";
import { defaultClientConditions, defineConfig } from "vite-plus";
import { service } from "../packages/shared/src/service.ts";

// Load .env file
dotenv.config();

const __dirname = path.dirname(fileURLToPath(import.meta.url));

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

  // Fall back to git command for local development
  try {
    return (process.env.ASCII_CHAT_BUILD_COMMIT || execSync("git rev-parse HEAD").toString().trim()).substring(0, 8);
  } catch {
    return "unknown";
  }
};

// https://vite.dev/config/
export default defineConfig({
  define: {
    __COMMIT_SHA__: JSON.stringify(getCommitSha()),
    "import.meta.env.VITE_SSH_PUBLIC_KEY": JSON.stringify(
      process.env.SSH_PUBLIC_KEY || "",
    ),
    "import.meta.env.VITE_GPG_PUBLIC_KEY": JSON.stringify(
      process.env.GPG_PUBLIC_KEY || "",
    ),
    "import.meta.env.VITE_DISCOVERY_WEBRTC_SERVERS": JSON.stringify(
      process.env.DISCOVERY_WEBRTC_SERVERS || "",
    ),
    "import.meta.env.VITE_DISCOVERY_STUN_SERVERS": JSON.stringify(
      process.env.DISCOVERY_STUN_SERVERS || "",
    ),
    "import.meta.env.VITE_DISCOVERY_TURN_SERVERS": JSON.stringify(
      process.env.DISCOVERY_TURN_SERVERS || "",
    ),
  },
  resolve: {
    conditions: ["ascii-chat-source", ...defaultClientConditions],
    alias: {
      "@ascii-chat/shared": path.resolve(__dirname, "../packages/shared/src"),
    },
    extensions: [".ts", ".tsx", ".js", ".jsx"],
    dedupe: ["react", "react-dom"],
  },
  server: {
    port: service.discoveryDevPort,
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
  plugins: [
    react(),
    sitemap({
      hostname: service.discoverySite,
      lastmod: process.env.ASCII_CHAT_BUILD_DATE ? new Date(process.env.ASCII_CHAT_BUILD_DATE) : undefined,
    }),
  ],
  build: {
    chunkSizeWarningLimit: 600,
    rollupOptions: {
      output: {
        manualChunks(id) {
          // Dependencies
          if (id.includes("node_modules")) {
            return "deps";
          }
        },
      },
    },
  },
});
