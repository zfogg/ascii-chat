import { Heading } from "@ascii-chat/shared/components";
import { SITES } from "@ascii-chat/shared/utils";
import { useEffect } from "react";
import { AsciiChatHead, Footer } from "../../components";
import {
  AcdsNoteBox,
  DesignPhilosophySection,
  DisablingAuthSection,
  DisablingEncryptionSection,
  DiscoverySecuritySection,
  GotchasSection,
  GPGKeyAuthSection,
  HowItWorksSection,
  KeyFlagArgumentsSection,
  KeyWhitelistingSection,
  KnownHostsSection,
  LearnMoreSection,
  PasswordEncryptionSection,
  SecurityFlagsReferenceSection,
  ServerVerificationSection,
  SSHKeyAuthSection,
  TechnicalDetailsSection,
} from "../../components/docs/crypto";
import { pageMetadata } from "../../metadata";
import { setBreadcrumbSchema, useScrollToHash } from "../../utils";

export default function Crypto() {
  useScrollToHash(100);
  useEffect(() => {
    setBreadcrumbSchema([
      { name: "Home", path: "/" },
      { name: "Documentation", path: "/docs" },
      { name: "Crypto & Security", path: "/docs/crypto" },
    ]);
  }, []);
  return (
    <>
      <AsciiChatHead
        title={pageMetadata.crypto.title}
        description={pageMetadata.crypto.description}
        url={`${SITES.MAIN}/docs/crypto`}
      />
      <div className="bg-gray-950 text-gray-100 flex flex-col flex-1">
        <div className="flex-1 flex flex-col docs-container">
          {/* Header */}
          <header className="mb-12 sm:mb-16">
            <Heading level={1} className="heading-1 mb-4">
              <span className="text-purple-400">🔐</span> Crypto & Security
            </Heading>
            <p className="text-lg sm:text-xl text-gray-300">
              End-to-end encryption with Ed25519 authentication, X25519 key exchange, and comprehensive security
              controls
            </p>
          </header>

          <AcdsNoteBox />
          <DesignPhilosophySection />
          <HowItWorksSection />
          <TechnicalDetailsSection />
          <SecurityFlagsReferenceSection />
          <SSHKeyAuthSection />
          <GPGKeyAuthSection />
          <KeyFlagArgumentsSection />
          <PasswordEncryptionSection />
          <ServerVerificationSection />
          <KnownHostsSection />
          <KeyWhitelistingSection />
          <DiscoverySecuritySection />
          <DisablingEncryptionSection />
          <DisablingAuthSection />
          <GotchasSection />
          <LearnMoreSection />

          <Footer />
        </div>
      </div>
    </>
  );
}
