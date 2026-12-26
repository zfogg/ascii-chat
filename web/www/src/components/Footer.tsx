import { brand } from "@ascii-chat/shared/brand";
import { Footer as SharedFooter } from "@ascii-chat/shared/components";
import { SITES } from "@ascii-chat/shared/utils";

export default function Footer() {
  return (
    <SharedFooter
      links={[
        {
          href: "https://github.com/zfogg/ascii-chat",
          label: "📦 GitHub",
          color: "text-cyan-400 hover:text-cyan-300",
          target: "_blank",
          rel: "noopener noreferrer",
        },
        {
          href: "https://github.com/zfogg/ascii-chat/issues",
          label: "🐛 Issues",
          color: "text-purple-400 hover:text-purple-300",
          target: "_blank",
          rel: "noopener noreferrer",
        },
        {
          href: "https://github.com/zfogg/ascii-chat/releases",
          label: "📦 Releases",
          color: "text-teal-400 hover:text-teal-300",
          target: "_blank",
          rel: "noopener noreferrer",
        },
        {
          href: SITES.DISCOVERY,
          label: "🔍 Discovery",
          color: "text-pink-400 hover:text-pink-300",
          target: "_blank",
          rel: "noopener noreferrer",
        },
        {
          href: SITES.WEB,
          label: "🌐 Web Client",
          color: "text-yellow-400 hover:text-yellow-300",
          target: "_blank",
          rel: "noopener noreferrer",
        },
      ]}
      commitSha={__COMMIT_SHA__}
      extraLine={`ascii-chat · ${brand.motto.title}`}
      className="mt-auto pb-4"
    />
  );
}
