import { StrictMode } from "react";
import ReactDOM from "react-dom/client";
import { Layout } from "./components";
import { NotFoundPage } from "./pages";
import "./style.css";

ReactDOM.createRoot(document.getElementById("app")!).render(
  <StrictMode>
    <Layout>
      <NotFoundPage />
    </Layout>
  </StrictMode>,
);
