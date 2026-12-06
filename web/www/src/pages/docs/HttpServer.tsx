import { CodeBlock, Heading } from "@ascii-chat/shared/components";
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
            <p className="text-lg sm:text-xl text-gray-300">
              Convert images, animated GIFs, and videos to ASCII from a script or your own app.
            </p>
          </header>

          <section className="docs-section-spacing">
            <Heading level={2} className="text-cyan-400">
              ⚡ Quick Start
            </Heading>
            <p className="docs-paragraph">
              Start <code>api-server</code> on loopback.
            </p>
            <CodeBlock language="bash">{"ascii-chat api-server --address 127.0.0.1 --port 27228"}</CodeBlock>
            <p className="docs-paragraph">
              From another terminal, check that it’s running and render a photo as plain text.
            </p>
            <CodeBlock language="bash">
              {"curl --fail-with-body http://127.0.0.1:27228/health\n\n"
                + "curl --fail-with-body -H 'Content-Type: image/png' --data-binary @photo.png \\\n"
                + "  'http://127.0.0.1:27228/convert?output=text&format=text&width=80'\n"}
            </CodeBlock>
            <p className="docs-paragraph">
              Port <code>27228</code> is the default. If MCP is already listening there, choose another port with{" "}
              <code>--port</code> and use it in the requests below.
            </p>
          </section>

          <section className="docs-section-spacing">
            <Heading level={2} className="text-pink-400">
              🎬 Upload Media
            </Heading>
            <p className="docs-paragraph">
              Send raw image bytes with an <code>image/*</code> content type. For video, use{" "}
              <code>application/octet-stream</code> or send a multipart upload with a field named{" "}
              <code>image</code>. This example sends an MP4 and saves the ASCII frames and their timestamps as JSON.
            </p>
            <CodeBlock language="bash">
              {"curl --fail-with-body -F 'image=@clip.mp4' \\\n"
                + "  'http://127.0.0.1:27228/convert?output=text&format=json&width=100&height=40' \\\n"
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
