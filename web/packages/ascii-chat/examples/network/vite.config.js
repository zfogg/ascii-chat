import { defineConfig } from "vite";

import { WebSocketServer } from "ws";

const echo = {
  name: "acip-loopback",
  configureServer({ httpServer }) {
    const server = new WebSocketServer({ noServer: true });
    httpServer.on("upgrade", (request, socket, head) => {
      if (request.url !== "/acip-loopback") return;
      server.handleUpgrade(request, socket, head, (connection) => {
        connection.on("message", (packet) => {
          // Split the packet to exercise incremental stream decoding.
          connection.send(packet.subarray(0, 8));
          connection.send(packet.subarray(8));
        });
      });
    });
    httpServer.on("close", () => server.close());
  },
};

export default defineConfig({
  plugins: [echo],
  optimizeDeps: {
    exclude: ["ascii-chat/network", "ascii-chat/crypto", "ascii-chat/util"],
    include: ["react"],
  },
  server: {
    headers: {
      "Cross-Origin-Opener-Policy": "same-origin",
      "Cross-Origin-Embedder-Policy": "require-corp",
    },
  },
});
