import { Heading } from "@ascii-chat/shared/components";
import { SITES } from "@ascii-chat/shared/utils";
import { useEffect } from "react";
import { AsciiChatHead, Footer } from "../../components";
import {
  AudioSetupSection,
  DisplayOptionsSection,
  ImportantNotesSection,
  KeyboardShortcutsSection,
  MediaStreamingSection,
  WebcamSetupSection,
} from "../../components/docs/hardware";
import { pageMetadata } from "../../metadata";
import { setBreadcrumbSchema, useScrollToHash } from "../../utils";

export default function Hardware() {
  useScrollToHash(100);
  useEffect(() => {
    setBreadcrumbSchema([
      { name: "Home", path: "/" },
      { name: "Documentation", path: "/docs" },
      { name: "Hardware", path: "/docs/hardware" },
    ]);
  }, []);
  return (
    <>
      <AsciiChatHead
        title={pageMetadata.hardware.title}
        description={pageMetadata.hardware.description}
        url={`${SITES.MAIN}/docs/hardware`}
      />
      <div className="bg-gray-950 text-gray-100 flex flex-col flex-1">
        <div className="flex-1 flex flex-col docs-container">
          <header className="mb-12 sm:mb-16">
            <Heading level={1} className="heading-1 mb-4">
              <span className="text-pink-400">⚙️</span> Hardware Setup
            </Heading>
            <p className="text-lg sm:text-xl text-gray-300">
              Webcam, microphone, speaker, and display configuration for ascii-chat
            </p>
          </header>

          <ImportantNotesSection />
          <WebcamSetupSection />
          <AudioSetupSection />
          <MediaStreamingSection />
          <DisplayOptionsSection />
          <KeyboardShortcutsSection />

          <Footer />
        </div>
      </div>
    </>
  );
}
