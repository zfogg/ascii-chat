import { brand } from "@ascii-chat/shared/brand";
import { Head, HeadProps } from "@ascii-chat/shared/components";
import { SITES } from "@ascii-chat/shared/utils";

type AsciiChatHeadProps = Partial<HeadProps> & {
  title?: string;
  description?: string;
  url?: string;
};

export function AsciiChatHead({
  title = brand.title,
  description = `${brand.siteDescription} ${brand.siteSummary}`,
  keywords =
    "ascii-chat, terminal video chat, ascii art, video conferencing, terminal, command line, encryption, webrtc, end-to-end encryption, real-time communication",
  url = `${SITES.MAIN}/`,
  ogImage = `${SITES.MAIN}/og-image.png`,
  ogImageAlt = `${brand.name} terminal video chat application`,
  twitterCreator = brand.twitterHandle,
  ...props
}: AsciiChatHeadProps) {
  return (
    <Head
      title={title}
      description={description}
      keywords={keywords}
      url={url}
      ogImage={ogImage}
      ogImageAlt={ogImageAlt}
      twitterCreator={twitterCreator}
      {...props}
    />
  );
}
