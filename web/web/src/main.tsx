import ErrorBoundary from "@ascii-chat/shared/components/ErrorBoundary";
import { HeadingProvider } from "@ascii-chat/shared/components/Heading";
import { AsciiChatProvider } from "ascii-chat/react";
import ReactDOM from "react-dom/client";
import { BrowserRouter } from "react-router-dom";
import { App } from "./App";
import { installWasmUrlSeed } from "./wasm/urlSeed";
import { loadCryptoSettings } from "./utils/cryptoSettings";
import { getMediaDevicePreferences } from "./utils/mediaDevicePreferences";
import "./style.css";

installWasmUrlSeed();

ReactDOM.createRoot(document.getElementById("app")!).render(
  <ErrorBoundary>
    <BrowserRouter>
      <HeadingProvider>
        <AsciiChatProvider
          initialCryptoSettings={loadCryptoSettings}
          initialDevicePreferences={getMediaDevicePreferences}
        >
          <App />
        </AsciiChatProvider>
      </HeadingProvider>
    </BrowserRouter>
  </ErrorBoundary>,
);
