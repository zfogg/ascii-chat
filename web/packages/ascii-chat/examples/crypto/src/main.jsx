import { configureCryptoWasm, readCryptoKeyFile, useKeyDetails } from "ascii-chat/crypto";
import { AsciiChatCryptoModal, AsciiChatProvider, useAsciiChatContext } from "ascii-chat/react";
import "ascii-chat/modals.css";
import moduleUrl from "ascii-chat/crypto.js?url";
import wasmUrl from "ascii-chat/crypto.wasm?url";
import React, { useMemo, useState } from "react";
import { createRoot } from "react-dom/client";

configureCryptoWasm({
  moduleUrl: new URL(moduleUrl, location.href).href,
  wasmUrl: new URL(wasmUrl, location.href).href,
});

const sample =
  "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIMZfWgP4Ej4hd1BWKsopS/M0ubqx8NQO8uoiZ9mPrkad ascii-chat-e2e-server";

function Inspector() {
  const [modalOpen, setModalOpen] = useState(false);
  const { cryptoSettings } = useAsciiChatContext();
  const [text, setText] = useState(sample);
  const [submission, setSubmission] = useState(null);
  const [fileError, setFileError] = useState("");
  const settings = useMemo(
    () => ({
      privateKeys: [],
      verificationKeys: submission
        ? [
            {
              id: submission.id,
              name: "Public key",
              contents: submission.contents,
              target: "client-server",
            },
          ]
        : [],
      activePrivateKeyId: null,
      authenticationEnabled: false,
    }),
    [submission],
  );
  const { publicKeys } = useKeyDetails(settings, submission !== null, false);
  const details = submission ? publicKeys[submission.id] : undefined;
  const result =
    details === null
      ? "Invalid Ed25519 public key"
      : details
        ? `${details.fingerprint} ${details.comment ?? ""}`.trim()
        : submission
          ? "Inspecting…"
          : "";

  return (
    <>
      <h1>Inspect public keys</h1>
      <button onClick={() => setModalOpen(true)}>Crypto settings</button>
      <AsciiChatCryptoModal
        open={modalOpen}
        onClose={() => setModalOpen(false)}
        onSave={(next) => {
          const id = next.activeVerificationKeyIds["client-server"];
          const selected = next.verificationKeys.find((key) => key.id === id);
          if (selected) {
            setSubmission({ id: selected.id, contents: selected.contents });
          }
          setModalOpen(false);
        }}
      />
      <p>Saved verification keys: {cryptoSettings.verificationKeys.length}</p>
      <p>Read the fingerprint of an OpenSSH or OpenPGP Ed25519 public key in your browser.</p>
      <label htmlFor="key">Public key</label>
      <textarea id="key" rows={5} value={text} onChange={(event) => setText(event.target.value)} />
      <label>
        Import public key file{" "}
        <input
          type="file"
          onChange={async (event) => {
            const file = event.target.files?.[0];
            if (!file) return;
            setFileError("");
            try {
              setText(await readCryptoKeyFile(file));
            } catch (error) {
              setFileError(error.message);
            }
          }}
        />
      </label>
      <p>
        <button onClick={() => setSubmission({ id: crypto.randomUUID(), contents: text })}>
          Inspect key
        </button>
      </p>
      {fileError && <p role="alert">{fileError}</p>}
      <output aria-label="Inspection result">{result}</output>
    </>
  );
}

createRoot(document.getElementById("app")).render(
  <AsciiChatProvider>
    <Inspector />
  </AsciiChatProvider>,
);
