import { ColorFilter, ColorMode, paletteTypes, TextRenderer } from "ascii-chat/options";
import { type AsciiChatOptions, AsciiChatSettingsModal } from "ascii-chat/react";
import { useState } from "react";
import { createRoot } from "react-dom/client";
import { AsciiChatCryptoModal } from "../../src/components/AsciiChatCryptoModal";
import { AsciiChatDeviceSetupModal } from "../../src/components/AsciiChatDeviceSetupModal";
import { ConnectionPanelModal } from "../../src/components/ConnectionPanelModal";
import { VideoUploadModal } from "../../src/components/VideoUploadModal";
import { DEFAULT_CRYPTO_SETTINGS } from "../../src/utils/cryptoSettings";
import { ConnectionState } from "../../src/wasm/client";
import "../../src/style.css";

function Harness() {
  const [open, setOpen] = useState(false);
  const [lastPatch, setLastPatch] = useState<AsciiChatOptions>({});
  const [settings, setSettings] = useState<AsciiChatOptions>({
    width: 80,
    height: 24,
    fps: 60,
    color_mode: ColorMode.Truecolor,
    color_filter: ColorFilter.None,
    palette_type: paletteTypes.standard,
    renderer: TextRenderer.Glyph,
    stabilize: true,
  });
  const close = () => setOpen(false);
  const modal = new URLSearchParams(window.location.search).get("modal");
  return (
    <main style={{ minHeight: "200vh" }}>
      <button onClick={() => setOpen(true)}>Open modal</button>
      <output data-testid="native-options" hidden>{JSON.stringify(settings)}</output>
      <output data-testid="native-patch" hidden>{JSON.stringify(lastPatch)}</output>
      {(modal === "settings-light" || modal === "settings-dark") && (
        <AsciiChatSettingsModal
          open={open}
          onClose={close}
          theme={modal === "settings-light" ? "light" : "dark"}
          config={settings}
          onChange={(next, patch) => {
            setSettings(next);
            setLastPatch(patch);
          }}
          mode={2}
        />
      )}
      {modal === "device" && <AsciiChatDeviceSetupModal open={open} onClose={close} />}
      {modal === "crypto" && (
        <AsciiChatCryptoModal
          open={open}
          onClose={close}
          settings={DEFAULT_CRYPTO_SETTINGS}
          onSave={close}
        />
      )}
      {modal === "upload" && (
        <VideoUploadModal
          isOpen={open}
          onClose={close}
          onFileSelect={close}
          allowImages
        />
      )}
      {modal === "connection" && (
        <ConnectionPanelModal
          isOpen={open}
          onClose={close}
          connectionState={ConnectionState.DISCONNECTED}
          status="Disconnected"
          publicKey={"0123456789abcdef".repeat(8)}
          serverUrl="ws://localhost:27226"
          onServerUrlChange={() => {}}
          onConnect={() => {}}
          onDisconnect={() => {}}
          isConnected={false}
        />
      )}
    </main>
  );
}

createRoot(document.getElementById("app")!).render(<Harness />);
