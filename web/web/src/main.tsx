import ErrorBoundary from "@ascii-chat/shared/components/ErrorBoundary";
import { HeadingProvider } from "@ascii-chat/shared/components/Heading";
import ReactDOM from "react-dom/client";
import { BrowserRouter } from "react-router-dom";
import { App } from "./App";
import { installWasmUrlSeed } from "./wasm/urlSeed";
import "./style.css";

installWasmUrlSeed();

ReactDOM.createRoot(document.getElementById("app")!).render(
  <ErrorBoundary>
    <BrowserRouter>
      <HeadingProvider>
        <App />
      </HeadingProvider>
    </BrowserRouter>
  </ErrorBoundary>,
);
