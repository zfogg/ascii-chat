import { brand } from "@ascii-chat/shared/brand";
import { Head } from "@ascii-chat/shared/components/Head";
import { HeadProps } from "@ascii-chat/shared/components/Head";
import { SITES } from "@ascii-chat/shared/utils";

type AsciiChatWebHeadProps = Partial<HeadProps> & {
  title?: string;
  description?: string;
  url?: string;
};

export function AsciiChatWebHead({
  title = `${brand.name} Web Client`,
  description =
    "Real-time video chat with ASCII art rendering, end-to-end encryption, and WebRTC support. Experience the terminal aesthetic in your browser.",
  keywords =
    "ascii-chat, webassembly, wasm, browser video chat, ascii art, video conferencing, terminal, encryption, webrtc, real-time communication, mirror mode",
  url = `${SITES.WEB}/`,
  ogImage = `${SITES.WEB}/og-image.png`,
  ogImageAlt = `${brand.name} web client`,
  ...props
}: AsciiChatWebHeadProps) {
  return (
    <Head
      title={title}
      description={description}
      keywords={keywords}
      url={url}
      ogImage={ogImage}
      ogImageAlt={ogImageAlt}
      {...props}
    />
  );
}
