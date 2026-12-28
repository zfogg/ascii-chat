import { brand } from "@ascii-chat/shared/brand";
import { Footer, NotFound } from "@ascii-chat/shared/components";
import { service } from "@ascii-chat/shared/service";
import { SITES } from "@ascii-chat/shared/utils";
import { ACDSHead, Header } from "../components";

function NotFoundPage() {
  const handleLinkClick = (url: string, text: string) => {
    if (window.gtag) {
      window.gtag("event", "link_click", {
        link_url: url,
        link_text: text,
      });
    }
  };

  return (
    <div className="h-screen flex flex-col bg-gray-950 text-gray-100">
      <ACDSHead
        title={`404 - Page Not Found | ${brand.name} Discovery Service`}
        description="The page you're looking for doesn't exist."
        url={`${SITES.DISCOVERY}/404`}
      />
      <div className="fixed top-0 left-0 right-0 bg-gray-950 z-10">
        <Header />
      </div>
      <div className="flex-1 flex items-center justify-center pt-20 pb-32">
        <NotFound />
      </div>
      <div className="fixed bottom-0 left-0 right-0 bg-gray-950 z-10">
        <Footer
          links={[
            {
              href: brand.repository,
              label: "📦 GitHub",
              color: "text-cyan-400 hover:text-cyan-300",
              target: "_blank",
              rel: "noopener noreferrer",
              onClick: () =>
                handleLinkClick(
                  brand.repository,
                  "GitHub (footer 404)",
                ),
            },
            {
              href: `${service.docsSite}/group__module__acds.html`,
              label: "📚 ACDS Documentation",
              color: "text-teal-400 hover:text-teal-300",
              target: "_blank",
              rel: "noopener noreferrer",
              onClick: () =>
                handleLinkClick(
                  `${service.docsSite}/group__module__acds.html`,
                  "ACDS Documentation (footer 404)",
                ),
            },
            {
              href: `${brand.repository}/issues`,
              label: "🐛 Issues",
              color: "text-purple-400 hover:text-purple-300",
              target: "_blank",
              rel: "noopener noreferrer",
              onClick: () =>
                handleLinkClick(
                  `${brand.repository}/issues`,
                  "Issues (404)",
                ),
            },
            {
              href: `${brand.repository}/releases`,
              label: "📦 Releases",
              color: "text-pink-400 hover:text-pink-300",
              target: "_blank",
              rel: "noopener noreferrer",
              onClick: () =>
                handleLinkClick(
                  `${brand.repository}/releases`,
                  "Releases (404)",
                ),
            },
          ]}
          commitSha={__COMMIT_SHA__}
          onCommitClick={() =>
            handleLinkClick(
              `${brand.repository}/commit/${__COMMIT_SHA__}`,
              "Commit SHA",
            )}
          extraLine={`${brand.name} Discovery Service`}
        />
      </div>
    </div>
  );
}

export default NotFoundPage;
