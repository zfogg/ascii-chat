import { CodeBlock, Heading } from "@ascii-chat/shared/components";
import { TrackedLink } from "../..";

export default function HttpRenderLimitsSection() {
  return (
    <section className="docs-section-spacing">
      <Heading level={2} id="http-render-limits" className="text-pink-400">
        🔌 HTTP Rendering Limits
      </Heading>
      <p className="docs-paragraph">
        These startup flags are available only in{" "}
        <TrackedLink
          to="/docs/http-server"
          label="Network - HTTP Server"
          className="text-cyan-300 underline underline-offset-4"
        >
          <code>api-server</code>
        </TrackedLink>{" "}
        and{" "}
        <TrackedLink
          to="/docs/mcp"
          label="Network - MCP Server"
          className="text-cyan-300 underline underline-offset-4"
        >
          <code>mcp-server</code>
        </TrackedLink>
        . Check the mode’s <code>--help</code> for the flags supported by your installed build.
      </p>
      <div className="card accent-pink">
        <dl>
          <div className="pb-4">
            <dt className="mb-1 text-pink-300">
              <code>--http-upload-limit SIZE</code>
            </dt>
            <dd className="text-gray-300">
              <strong className="text-gray-100">512 MiB</strong> per HTTP request body in <code>api-server</code> and
              {" "}
              <strong className="text-gray-100">1 GiB</strong> of decoded media in{" "}
              <code>mcp-server</code>. MCP allows extra space in the request for base64 and JSON. Set the flag to{" "}
              <code>0</code> to use the mode’s default.
            </dd>
          </div>
          <div className="border-t border-gray-800 py-4">
            <dt className="mb-1 text-pink-300">
              <code>--http-renderer-max-output SIZE</code>
            </dt>
            <dd className="text-gray-300">
              <strong className="text-gray-100">1 GB</strong>{" "}
              for HTTP conversion output and rendered files returned by MCP as paths or download links. The MCP{" "}
              <code>output=base64</code> result has a separate cap of{" "}
              <strong className="text-gray-100">500,000 encoded bytes</strong>. Inline MCP text is capped at{" "}
              <strong className="text-gray-100">8 MiB</strong>.
            </dd>
          </div>
          <div className="border-t border-gray-800 pt-4">
            <dt className="mb-1 text-pink-300">
              <code>--http-renderer-max-frames N</code>
            </dt>
            <dd className="text-gray-300">
              <strong className="text-gray-100">36,000 frames</strong>{" "}
              per job, equivalent to ten minutes of media at 60 fps. This applies to animated GIFs and video.
            </dd>
          </div>
        </dl>
      </div>
      <p className="docs-paragraph mt-5">
        Bare numbers are bytes. Sizes also accept decimal values and units such as <code>0.5MB</code>,{" "}
        <code>"1.2 GiB"</code>, and <code>"1024 bits"</code>. Quote values that contain a space. <code>MB</code> and
        {" "}
        <code>GB</code> use powers of 1,000, while <code>MiB</code> and <code>GiB</code>{" "}
        use powers of 1,024. Bit counts are converted to whole bytes.
      </p>
      <CodeBlock language="bash">
        {"ascii-chat api-server --http-upload-limit \"256 MiB\"\nascii-chat mcp-server --http-renderer-max-output \"250 MB\" --http-renderer-max-frames 1800"}
      </CodeBlock>
    </section>
  );
}
