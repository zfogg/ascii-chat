import { CodeBlock, Heading } from "@ascii-chat/shared/components";
import { service } from "@ascii-chat/shared/service";
import { SITES } from "@ascii-chat/shared/utils";
import { useEffect } from "react";
import { AsciiChatHead, Footer, TrackedLink } from "../../components";
import { pageMetadata } from "../../metadata";
import { setBreadcrumbSchema, useScrollToHash } from "../../utils";

export default function HttpServer() {
  useScrollToHash(100);
  useEffect(() => {
    setBreadcrumbSchema([
      { name: "Home", path: "/" },
      { name: "Documentation", path: "/docs" },
      { name: "HTTP Server", path: "/docs/http-server" },
    ]);
  }, []);

  return (
    <>
      <AsciiChatHead
        title={pageMetadata.httpServer.title}
        description={pageMetadata.httpServer.description}
        url={`${SITES.MAIN}/docs/http-server`}
      />
      <div className="bg-gray-950 text-gray-100 flex flex-col flex-1">
        <div className="flex-1 flex flex-col docs-container">
          <header className="mb-12 sm:mb-16">
            <Heading level={1} className="mb-4">
              <span aria-hidden="true">🔌</span> HTTP Server
            </Heading>
            <div className="mb-5 rounded-lg border border-amber-400/35 bg-amber-400/10 p-4 sm:p-5">
              <span className="mb-2 inline-block rounded-full bg-amber-300 px-3 py-1 text-xs font-bold text-gray-950">
                Coming soon
              </span>
              <p className="text-gray-100">
                <code className="text-amber-200">api.ascii-chat.com</code>{" "}
                will be the public HTTP API for rendering images and video as ASCII from your code or command line.
              </p>
            </div>
            <p className="text-lg text-gray-300">
              The HTTP API can feel like the least wieldy option at first. When the CLI or{" "}
              <a href={SITES.WEB} className="text-cyan-300 underline underline-offset-4 hover:text-cyan-200">
                web app
              </a>{" "}
              doesn’t have the ASCII art feature you need, you can make the request with <code>curl</code>{" "}
              or call the API from your own app.
            </p>
          </header>

          <section className="docs-section-spacing">
            <Heading level={2} className="text-cyan-400">
              ⚡ Quick Start
            </Heading>
            <p className="docs-paragraph">
              Start <code>api-server</code> on loopback.
            </p>
            <CodeBlock language="bash">
              {`ascii-chat api-server --address 127.0.0.1 --port ${service.mcpPort}`}
            </CodeBlock>
            <p className="docs-paragraph">
              From another terminal, check that it’s running and render a photo as plain text.
            </p>
            <CodeBlock language="bash">
              {`curl http://127.0.0.1:${service.mcpPort}/health\n\n`
                + "curl -H 'Content-Type: image/png' --data-binary @photo.png \\\n"
                + `  'http://127.0.0.1:${service.mcpPort}/convert?output=text&format=text&width=80'\n`}
            </CodeBlock>
            <p className="docs-paragraph">
              Port <code>{service.mcpPort}</code>{" "}
              is the default. If MCP is already listening there, choose another port with <code>--port</code>{" "}
              and use it in the requests below.
            </p>
          </section>

          <section className="docs-section-spacing">
            <Heading level={2} className="text-pink-400">
              🎬 Upload Media
            </Heading>
            <p className="docs-paragraph">
              Send raw image bytes with an <code>image/*</code> content type. For video, use{" "}
              <code>application/octet-stream</code> or send a multipart upload with a field named{" "}
              <code>image</code>. This multipart example saves the rendered frame and its timestamp as JSON.
            </p>
            <CodeBlock language="bash">
              {"curl -F 'image=@photo.png' \\\n"
                + `  'http://127.0.0.1:${service.mcpPort}/convert?output=text&format=json&width=100&height=40' \\\n`
                + "  -o frames.json"}
            </CodeBlock>
          </section>

          <section className="docs-section-spacing">
            <Heading level={2} className="text-teal-400">
              🎨 Choose a Response Format
            </Heading>
            <dl className="card accent-teal space-y-4">
              <div>
                <dt className="mb-1 text-teal-300">
                  <code>output=text&amp;format=text</code>
                </dt>
                <dd className="text-gray-300">The first rendered frame as plain text.</dd>
              </div>
              <div>
                <dt className="mb-1 text-teal-300">
                  <code>output=text&amp;format=html</code>
                </dt>
                <dd className="text-gray-300">
                  The first rendered frame in an HTML <code>&lt;pre&gt;</code> element.
                </dd>
              </div>
              <div>
                <dt className="mb-1 text-teal-300">
                  <code>output=text&amp;format=json</code>
                </dt>
                <dd className="text-gray-300">
                  A <code>frames</code> array with <code>text</code> and <code>timestamp_ms</code> for each frame.
                </dd>
              </div>
              <div>
                <dt className="mb-1 text-teal-300">
                  <code>output=files</code>
                </dt>
                <dd className="text-gray-300">
                  The default. A <code>multipart/mixed</code> response with one text attachment per frame.
                </dd>
              </div>
            </dl>
            <p className="docs-paragraph mt-5">
              Use <code>width</code> and <code>height</code> for the character grid. Try <code>renderer=braille</code>
              {" "}
              for more detail per cell, or <code>color=truecolor</code> when your client can display ANSI color.
            </p>
          </section>

          <section className="docs-section-spacing">
            <Heading level={2} className="text-yellow-400">
              ⚙️ Set Server Limits
            </Heading>
            <p className="docs-paragraph">
              Configure upload size, rendered output, and frames per job when starting the server. See{" "}
              <TrackedLink
                to="/docs/network#http-render-limits"
                label="HTTP Server - Rendering limits"
                className="text-cyan-300 underline underline-offset-4 hover:text-cyan-200"
              >
                HTTP rendering limits
              </TrackedLink>{" "}
              for defaults and size examples.
            </p>
            <div className="info-box-note text-cyan-100">
              Connecting an AI assistant? Use the{" "}
              <TrackedLink
                to="/docs/mcp"
                label="HTTP Server - MCP Server"
                className="text-cyan-300 underline underline-offset-4 hover:text-cyan-200"
              >
                MCP Server
              </TrackedLink>{" "}
              for tool calls and hosted download links.
            </div>
          </section>

          <Footer />
        </div>
      </div>
    </>
  );
}
