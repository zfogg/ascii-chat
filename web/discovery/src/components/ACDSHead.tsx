import { brand } from "@ascii-chat/shared/brand";
import { Head, HeadProps } from "@ascii-chat/shared/components";
import { SITES } from "@ascii-chat/shared/utils";

type ACDSHeadProps = Partial<HeadProps> & {
  title?: string;
  description?: string;
  url?: string;
};

export function ACDSHead({
  title = `${brand.name} Discovery Service | Official Public Keys`,
  description =
    `${brand.name} Discovery Service (ACDS) official public keys. ${brand.name} is coded to download and trust keys from this site over HTTPS.`,
  keywords =
    "ascii-chat, ascii art, discovery service, ACDS, session discovery, session signaling, terminal video chat, WebRTC, NAT traversal, peer-to-peer",
  url = `${SITES.DISCOVERY}/`,
  ogImage = `${SITES.DISCOVERY}/og-image.png`,
  ogImageAlt = `${brand.name} Discovery Service (ACDS) official public keys`,
  ...props
}: ACDSHeadProps) {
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
