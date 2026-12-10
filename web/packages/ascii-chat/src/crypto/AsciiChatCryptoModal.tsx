import {
  AsciiChatModal as Modal,
  AsciiChatModalHeader,
  AsciiChatModalSwitch,
} from "@ascii-chat/shared/components/modal/AsciiChatModal";
import { type ReactNode, useContext, useEffect, useRef, useState } from "react";
import { AsciiChatContext } from "../context/AsciiChatContext.js";
import { useUrlState } from "../util/useUrlState.js";
import { useKeyDetails } from "./useKeyDetails.js";
import "./AsciiChatCryptoModal.css";
import {
  BrowserKeyLockedError,
  forgetUnlockedBrowserKey,
  readCryptoKeyFile,
  validateSshPrivateKey,
  validateSshPublicKey,
} from "./index.js";
import type {
  CryptoSettings,
  StoredIdentityKey,
  StoredVerificationKey,
  VerificationKeyTarget,
} from "./settings.js";
import { MAX_CRYPTO_KEYS, readCryptoUrl, writeCryptoUrl } from "./settings.js";

export interface AsciiChatCryptoModalProps {
  open: boolean;
  settings?: CryptoSettings;
  requestedUnlockId?: string | null;
  persistUrlState?: boolean;
  onClose: () => void;
  onSave?: (settings: CryptoSettings) => void;
}

function KeyTable({ label, children }: { label: string; children: ReactNode }) {
  return (
    <table className="crypto-key-list" aria-label={label}>
      <colgroup>
        <col />
        <col />
        <col className="crypto-key-actions-column" />
      </colgroup>
      <thead>
        <tr>
          <th scope="col">Key</th>
          <th scope="col">Comment</th>
          <th scope="col">Actions</th>
        </tr>
      </thead>
      <tbody>{children}</tbody>
    </table>
  );
}

function newId(): string {
  return globalThis.crypto?.randomUUID?.() || `${Date.now()}-${Math.random()}`;
}

export function AsciiChatCryptoModal(props: AsciiChatCryptoModalProps) {
  const context = useContext(AsciiChatContext);
  const settings = props.settings ?? context?.cryptoSettings;
  if (!settings) throw new Error("AsciiChatCryptoModal requires settings or AsciiChatProvider");
  return (
    <AsciiChatCryptoModalContent
      {...props}
      settings={settings}
      onSave={(next) => {
        props.onSave?.(next);
        context?.setCryptoSettings(next);
        if (!props.onSave) props.onClose();
      }}
    />
  );
}

function AsciiChatCryptoModalContent({
  open,
  settings,
  requestedUnlockId = null,
  persistUrlState = false,
  onClose,
  onSave,
}: AsciiChatCryptoModalProps & {
  settings: CryptoSettings;
  onSave: (settings: CryptoSettings) => void;
}) {
  const [draft, setDraft] = useState(() => (persistUrlState ? readCryptoUrl(settings) : settings));
  const [privateName, setPrivateName] = useUrlState(
    "privateName",
    "",
    false,
    undefined,
    persistUrlState,
  );
  const [privateContents, setPrivateContents] = useState(() =>
    persistUrlState ? sessionStorage.getItem("ascii-chat.crypto-private-entry") || "" : "",
  );
  useEffect(() => {
    if (persistUrlState) sessionStorage.setItem("ascii-chat.crypto-private-entry", privateContents);
  }, [privateContents, persistUrlState]);
  const [privateError, setPrivateError] = useState("");
  const [privateProtected, setPrivateProtected] = useState(false);
  const [privatePassphrase, setPrivatePassphrase] = useState("");
  const [unlockId, setUnlockId] = useState<string | null>(null);
  const unlockInput = useRef<HTMLInputElement>(null);
  const [unlockError, setUnlockError] = useState("");
  const [authError, setAuthError] = useState("");
  const [verificationName, setVerificationName] = useUrlState(
    "verificationName",
    "",
    false,
    undefined,
    persistUrlState,
  );
  const [verificationContents, setVerificationContents] = useUrlState(
    "verificationContents",
    "",
    false,
    undefined,
    persistUrlState,
  );
  const [verificationTarget, setVerificationTarget] = useUrlState<VerificationKeyTarget>(
    "verificationTarget",
    "client-server",
    false,
    undefined,
    persistUrlState,
  );
  const [verificationError, setVerificationError] = useState("");
  const keyDetails = useKeyDetails(draft, open, true);
  const [privateEntryOpen, setPrivateEntryOpen] = useUrlState(
    "privateEntryOpen",
    false,
    false,
    undefined,
    persistUrlState,
  );
  const [verificationEntryOpen, setVerificationEntryOpen] = useUrlState(
    "verificationEntryOpen",
    false,
    false,
    undefined,
    persistUrlState,
  );
  const [addingPrivateKey, setAddingPrivateKey] = useState(false);
  const [addingVerificationKey, setAddingVerificationKey] = useState(false);

  const [previousInputs, setPreviousInputs] = useState({ open, settings });
  if (previousInputs.open !== open || previousInputs.settings !== settings) {
    setPreviousInputs({ open, settings });
    if (open) setDraft(persistUrlState ? readCryptoUrl(settings) : settings);
    setPrivatePassphrase("");
    setUnlockId(open ? requestedUnlockId : null);
    setUnlockError("");
  }

  useEffect(() => {
    if (open && persistUrlState) {
      writeCryptoUrl(draft);
      sessionStorage.setItem("ascii-chat.crypto-draft", JSON.stringify(draft));
    }
  }, [open, draft, persistUrlState]);
  useEffect(() => {
    if (open && unlockId) unlockInput.current?.focus();
  }, [open, unlockId]);

  if (!open) return null;

  const update = (changes: Partial<CryptoSettings>) =>
    setDraft((current) => ({ ...current, ...changes }));

  const addPrivateKey = async () => {
    if (draft.privateKeys.length >= MAX_CRYPTO_KEYS || addingPrivateKey) return;
    setAddingPrivateKey(true);
    try {
      const contents = privateContents.trim();
      if (draft.privateKeys.some((key) => key.contents === contents)) {
        setPrivateError("This private key is already in the list.");
        return;
      }
      const bytes = await validateSshPrivateKey(
        contents,
        privateProtected ? privatePassphrase : undefined,
      );
      bytes.fill(0);
      const key: StoredIdentityKey = {
        id: newId(),
        name: privateName.trim() || `Identity ${draft.privateKeys.length + 1}`,
        contents,
        protectedOpenPgp: privateProtected,
      };
      setDraft((current) =>
        current.privateKeys.length >= MAX_CRYPTO_KEYS
          ? current
          : {
              ...current,
              privateKeys: [...current.privateKeys, key],
              activePrivateKeyId: key.id,
            },
      );
      setPrivateName("");
      setPrivateContents("");
      setPrivateProtected(false);
      setPrivateError("");
      setPrivateEntryOpen(false);
    } catch (error) {
      setPrivateProtected(privateProtected || error instanceof BrowserKeyLockedError);
      setPrivateError(error instanceof Error ? error.message : String(error));
    } finally {
      setPrivatePassphrase("");
      setAddingPrivateKey(false);
    }
  };

  const unlockKey = draft.privateKeys.find((key) => key.id === unlockId);
  const close = () => {
    for (const key of draft.privateKeys) {
      if (
        key.protectedOpenPgp &&
        !settings.privateKeys.some((saved) => saved.contents === key.contents)
      ) {
        forgetUnlockedBrowserKey(key.contents);
      }
    }
    onClose();
  };
  const unlockSavedKey = async (key: StoredIdentityKey) => {
    setAddingPrivateKey(true);
    try {
      const bytes = await validateSshPrivateKey(key.contents, privatePassphrase);
      bytes.fill(0);
      setUnlockId(null);
    } catch (error) {
      setUnlockError(error instanceof Error ? error.message : String(error));
    } finally {
      setPrivatePassphrase("");
      setAddingPrivateKey(false);
    }
  };

  const addVerificationKey = async () => {
    if (draft.verificationKeys.length >= MAX_CRYPTO_KEYS || addingVerificationKey) {
      return;
    }
    setAddingVerificationKey(true);
    try {
      await validateSshPublicKey(verificationContents);
      const key: StoredVerificationKey = {
        id: newId(),
        name: verificationName.trim() || `Verification key ${draft.verificationKeys.length + 1}`,
        contents: verificationContents.trim(),
        target: verificationTarget,
      };
      setDraft((current) =>
        current.verificationKeys.length >= MAX_CRYPTO_KEYS
          ? current
          : {
              ...current,
              verificationKeys: [...current.verificationKeys, key],
              activeVerificationKeyIds: {
                ...current.activeVerificationKeyIds,
                [verificationTarget]: key.id,
              },
            },
      );
      setVerificationName("");
      setVerificationContents("");
      setVerificationError("");
      setVerificationEntryOpen(false);
    } catch (error) {
      setVerificationError(error instanceof Error ? error.message : String(error));
    } finally {
      setAddingVerificationKey(false);
    }
  };

  const readFile = async (
    file: File | undefined,
    setContents: (value: string) => void,
    setName: (value: string) => void,
    validate: (value: string) => void | Promise<void>,
  ) => {
    if (!file) return;
    const contents = await readCryptoKeyFile(file);
    setContents(contents);
    setName(file.name);
    await validate(contents);
  };

  const privateRows = draft.privateKeys.map((key) => {
    const active = key.id === draft.activePrivateKeyId;
    const unlocked = keyDetails.unlockedKeys.has(key.contents.trim());
    const details = key.protectedOpenPgp && !unlocked ? null : keyDetails.privateKeys[key.id];
    return (
      <tr key={key.id} className={`crypto-key-row${active ? " is-active" : ""}`}>
        <th scope="row" className="crypto-key-name">
          <strong>{key.name}</strong>
          <small>
            {key.protectedOpenPgp
              ? unlocked
                ? "ED25519 · UNLOCKED"
                : "ED25519 · LOCKED"
              : "PRIVATE IDENTITY · ED25519"}
          </small>
          {details?.fingerprint && (
            <code className="crypto-key-fingerprint">{details.fingerprint}</code>
          )}
        </th>
        <td className="crypto-key-comment" dir="auto">
          {details?.comment ?? (details === null && !key.protectedOpenPgp ? "Unavailable" : "—")}
        </td>
        <td>
          <div className="crypto-row-actions">
            {key.protectedOpenPgp && (
              <button
                type="button"
                className="crypto-row-button"
                disabled={addingPrivateKey}
                onClick={() => {
                  if (unlocked) {
                    forgetUnlockedBrowserKey(key.contents);
                    return;
                  }
                  setPrivatePassphrase("");
                  setUnlockError("");
                  setUnlockId(key.id);
                  setPrivateEntryOpen(false);
                }}
              >
                {unlocked ? "Lock key" : "Unlock key"}
              </button>
            )}
            <button
              type="button"
              className="crypto-row-button"
              disabled={active}
              onClick={() => update({ activePrivateKeyId: key.id })}
            >
              {active ? "Active" : "Set active"}
            </button>
            <button
              type="button"
              className="crypto-row-button is-delete"
              onClick={() =>
                update({
                  privateKeys: draft.privateKeys.filter((item) => item.id !== key.id),
                  activePrivateKeyId: active ? null : draft.activePrivateKeyId,
                })
              }
            >
              Delete key
            </button>
          </div>
        </td>
      </tr>
    );
  });

  const verificationRows = draft.verificationKeys.map((key) => {
    const active = draft.activeVerificationKeyIds[key.target] === key.id;
    const targetLabel = key.target === "client-server" ? "CHAT SERVER" : "DISCOVERY SERVICE";
    const details = keyDetails.publicKeys[key.id];
    return (
      <tr key={key.id} className={`crypto-key-row${active ? " is-active" : ""}`}>
        <th scope="row" className="crypto-key-name">
          <strong>{key.name}</strong>
          <small>{targetLabel}</small>
          {details?.fingerprint && (
            <code className="crypto-key-fingerprint">{details.fingerprint}</code>
          )}
        </th>
        <td className="crypto-key-comment" dir="auto">
          {details?.comment ?? (details === null ? "Unavailable" : "—")}
        </td>
        <td>
          <div className="crypto-row-actions">
            <button
              type="button"
              className="crypto-row-button"
              disabled={active}
              onClick={() =>
                update({
                  activeVerificationKeyIds: {
                    ...draft.activeVerificationKeyIds,
                    [key.target]: key.id,
                  },
                })
              }
            >
              {active ? "Active" : "Set active"}
            </button>
            <button
              type="button"
              className="crypto-row-button is-delete"
              onClick={() => {
                const activeVerificationKeyIds = {
                  ...draft.activeVerificationKeyIds,
                };
                if (activeVerificationKeyIds[key.target] === key.id) {
                  delete activeVerificationKeyIds[key.target];
                }
                update({
                  verificationKeys: draft.verificationKeys.filter((item) => item.id !== key.id),
                  activeVerificationKeyIds,
                });
              }}
            >
              Delete key
            </button>
          </div>
        </td>
      </tr>
    );
  });

  const passwordError =
    draft.authenticationEnabled &&
    draft.password.length > 0 &&
    (draft.password.length < 8 || draft.password.length > 255);

  return (
    <Modal open={open} onClose={close} className="crypto-modal">
      <AsciiChatModalHeader
        title="Crypto"
        description="Set up ascii-chat encryption, authentication, and server verification."
        onClose={close}
        closeLabel="Close"
      />

      <div className="crypto-scope">
        <span className="crypto-scope-mark">●</span>
        <span>
          <b>Shared browser settings</b>
          &nbsp;Used by Client and Discovery modes on this site.
        </span>
      </div>

      <div className="crypto-modal-body">
        <section className="crypto-section">
          <div className="crypto-section-head">
            <h3>Encryption and authentication</h3>
            <p>Controls the ascii-chat security layer</p>
          </div>
          <div className="crypto-section-content">
            <div className="crypto-toggle-row">
              <div className="crypto-toggle-copy">
                <strong>ascii-chat&apos;s custom end-to-end encryption</strong>
                <small>Encrypt ascii-chat call traffic between this browser and the peer.</small>
                <small>
                  Automatic enables ACIP encryption for WS and for password authentication. WSS uses
                  TLS by default. Disabled keeps authentication available without ACIP payload
                  encryption.
                </small>
              </div>
              <select
                aria-label="ascii-chat's custom end-to-end encryption"
                value={
                  draft.customEncryption === null ? "auto" : draft.customEncryption ? "on" : "off"
                }
                onChange={(event) =>
                  update({
                    customEncryption:
                      event.target.value === "auto" ? null : event.target.value === "on",
                  })
                }
              >
                <option value="auto">Automatic</option>
                <option value="on">Enabled</option>
                <option value="off">Disabled</option>
              </select>
            </div>

            <div className="crypto-toggle-row">
              <div className="crypto-toggle-copy">
                <strong>Require authentication</strong>
                <small>
                  Prove identity with a password, an identity key, or both when requested.
                </small>
              </div>
              <AsciiChatModalSwitch
                checked={draft.authenticationEnabled}
                label="Require authentication"
                onChange={() =>
                  update({
                    authenticationEnabled: !draft.authenticationEnabled,
                  })
                }
              />
            </div>

            <div className="crypto-field">
              <label htmlFor="crypto-password">Shared password</label>
              <input
                id="crypto-password"
                aria-label="Custom crypto password"
                type="password"
                autoComplete="new-password"
                minLength={8}
                maxLength={255}
                placeholder="Enter shared password"
                value={draft.password}
                onChange={(event) => {
                  setAuthError("");
                  update({ password: event.target.value });
                }}
              />
              <p className="crypto-help">
                Optional. Use the same password as the server. Password plus identity key enables
                both checks.
              </p>
              {(authError || passwordError) && (
                <p role="alert" className="crypto-error">
                  {authError || "Use a password between 8 and 255 characters, or clear the field."}
                </p>
              )}
            </div>

            <div className="crypto-field">
              <span className="crypto-field-label">Private keys</span>
              <p className="crypto-help">
                Choose which identity this browser presents. Keep multiple keys here and switch
                without importing again.
              </p>
              <div className="crypto-key-actions">
                <span className="crypto-help">Active key is shared by Client and Discovery.</span>
                <span
                  className="crypto-key-count"
                  aria-label={`${draft.privateKeys.length} of ${MAX_CRYPTO_KEYS} private keys`}
                >
                  {draft.privateKeys.length}/{MAX_CRYPTO_KEYS}
                </span>
                <button
                  type="button"
                  className="crypto-add"
                  disabled={draft.privateKeys.length >= MAX_CRYPTO_KEYS}
                  aria-expanded={privateEntryOpen}
                  onClick={() => {
                    setUnlockId(null);
                    setPrivatePassphrase("");
                    setPrivateEntryOpen((value) => !value);
                  }}
                >
                  ＋ Add private key
                </button>
                <button
                  type="button"
                  className="crypto-row-button is-delete"
                  disabled={draft.privateKeys.length === 0}
                  onClick={() => update({ privateKeys: [], activePrivateKeyId: null })}
                >
                  Delete all private keys
                </button>
              </div>
              {privateRows.length ? (
                <KeyTable label="Private keys">{privateRows}</KeyTable>
              ) : (
                <p className="crypto-help">No private keys added yet.</p>
              )}
              {unlockKey && (
                <form
                  className="crypto-key-entry"
                  onSubmit={(event) => {
                    event.preventDefault();
                    void unlockSavedKey(unlockKey);
                  }}
                >
                  <label className="crypto-field" htmlFor="unlock-openpgp-passphrase">
                    OpenPGP passphrase for {unlockKey.name}
                    <input
                      id="unlock-openpgp-passphrase"
                      ref={unlockInput}
                      type="password"
                      autoComplete="off"
                      value={privatePassphrase}
                      onChange={(event) => setPrivatePassphrase(event.target.value)}
                    />
                  </label>
                  {unlockError && (
                    <p role="alert" className="crypto-error">
                      {unlockError}
                    </p>
                  )}
                  <div className="crypto-key-actions">
                    <span className="crypto-help">
                      The key stays unlocked until you lock it, reload, or close the page.
                    </span>
                    <button
                      type="submit"
                      className="crypto-add"
                      disabled={addingPrivateKey || !privatePassphrase}
                    >
                      Unlock for this session
                    </button>
                  </div>
                </form>
              )}
              {privateEntryOpen && !unlockKey && (
                <div className="crypto-key-entry">
                  <div className="crypto-field-label">OpenSSH or OpenPGP Ed25519 private key</div>
                  <p className="crypto-help">
                    OpenPGP keys may be passphrase-protected. OpenSSH keys must be unencrypted. Use
                    Choose file for binary OpenPGP exports (.gpg/.pgp), or paste the armored text
                    (.asc).
                  </p>
                  <div className="crypto-input-action">
                    <input
                      aria-label="Private key name"
                      type="text"
                      placeholder="Name this key"
                      value={privateName}
                      onChange={(event) => setPrivateName(event.target.value)}
                    />
                    <button
                      type="button"
                      className="crypto-add"
                      onClick={() => document.getElementById("private-key-file")?.click()}
                    >
                      Choose file…
                    </button>
                    <input
                      id="private-key-file"
                      aria-label="Private key file"
                      type="file"
                      accept=".pem,.key,.asc,.gpg,.pgp"
                      hidden
                      onChange={(event) =>
                        void readFile(
                          event.target.files?.[0],
                          (value) => {
                            setPrivateContents(value);
                            setPrivateProtected(false);
                            setPrivatePassphrase("");
                          },
                          setPrivateName,
                          async (contents) => {
                            try {
                              const bytes = await validateSshPrivateKey(contents);
                              bytes.fill(0);
                              setPrivateError("");
                            } catch (error) {
                              setPrivateProtected(error instanceof BrowserKeyLockedError);
                              setPrivateError(
                                error instanceof BrowserKeyLockedError
                                  ? ""
                                  : error instanceof Error
                                    ? error.message
                                    : String(error),
                              );
                            }
                          },
                        )
                      }
                    />
                  </div>
                  <div className="crypto-field">
                    <label htmlFor="private-key-text">Or paste key contents</label>
                    <textarea
                      id="private-key-text"
                      aria-label="Private key text"
                      placeholder="-----BEGIN OPENSSH PRIVATE KEY-----"
                      value={privateContents}
                      onChange={(event) => {
                        setPrivateContents(event.target.value);
                        setPrivateProtected(false);
                        setPrivateError("");
                        setPrivatePassphrase("");
                      }}
                    />
                    {privateError && (
                      <p role="alert" className="crypto-error">
                        {privateError}
                      </p>
                    )}
                  </div>
                  {privateProtected && (
                    <label className="crypto-field" htmlFor="import-openpgp-passphrase">
                      OpenPGP passphrase
                      <input
                        id="import-openpgp-passphrase"
                        type="password"
                        autoComplete="off"
                        value={privatePassphrase}
                        onChange={(event) => setPrivatePassphrase(event.target.value)}
                      />
                    </label>
                  )}
                  <div className="crypto-key-actions">
                    <span className="crypto-help">
                      Key contents stay in this browser profile. OpenPGP public keys may be armored
                      (.asc) or binary (.gpg/.pgp); select binary keys with Choose file…
                    </span>
                    <button
                      type="button"
                      className="crypto-add"
                      disabled={
                        addingPrivateKey ||
                        (privateProtected && !privatePassphrase) ||
                        draft.privateKeys.length >= MAX_CRYPTO_KEYS
                      }
                      onClick={() => void addPrivateKey()}
                    >
                      {addingPrivateKey ? "Validating…" : "Add to list"}
                    </button>
                  </div>
                </div>
              )}
            </div>

            <div className="crypto-warning">
              <span>◆</span>
              <span>
                <b>Private key storage:</b> saving remembers the key contents in this browser&apos;s
                local storage so both modes can use them. Protected OpenPGP keys stay encrypted in
                browser storage. You’ll need to unlock them again after reloading. Unencrypted keys
                are readable by anyone with access to this browser profile.
              </span>
            </div>
          </div>

          <div className="crypto-section-head is-subsection">
            <h3>Verify who you connect to</h3>
            <p>Public keys only</p>
          </div>
          <div className="crypto-section-content">
            <div className="crypto-field">
              <span className="crypto-field-label">Server verification keys</span>
              <p className="crypto-help">
                Select the trusted public key for each service. An unmatched identity is rejected.
              </p>
              <div className="crypto-key-actions is-verification-actions">
                <span className="crypto-help">Active keys are shared by Client and Discovery.</span>
                <span
                  className="crypto-key-count"
                  aria-label={`${draft.verificationKeys.length} of ${MAX_CRYPTO_KEYS} public keys`}
                >
                  {draft.verificationKeys.length}/{MAX_CRYPTO_KEYS}
                </span>
                <button
                  type="button"
                  className="crypto-add"
                  disabled={draft.verificationKeys.length >= MAX_CRYPTO_KEYS}
                  aria-expanded={verificationEntryOpen}
                  onClick={() => setVerificationEntryOpen((value) => !value)}
                >
                  ＋ Add verification key
                </button>
                <button
                  type="button"
                  className="crypto-row-button is-delete"
                  disabled={draft.verificationKeys.length === 0}
                  onClick={() => {
                    update({
                      verificationKeys: [],
                      activeVerificationKeyIds: {},
                    });
                  }}
                >
                  Delete all public keys
                </button>
              </div>
              {verificationRows.length ? (
                <KeyTable label="Public verification keys">{verificationRows}</KeyTable>
              ) : (
                <p className="crypto-help">No server verification keys added yet.</p>
              )}
              {verificationEntryOpen && (
                <div className="crypto-key-entry">
                  <label className="crypto-field-label" htmlFor="verification-target">
                    This key verifies
                  </label>
                  <select
                    id="verification-target"
                    aria-label="Verification key target"
                    value={verificationTarget}
                    onChange={(event) =>
                      setVerificationTarget(event.target.value as VerificationKeyTarget)
                    }
                  >
                    <option value="client-server">Chat server</option>
                    <option value="discovery-service">Discovery service</option>
                  </select>
                  <div className="crypto-field">
                    <label htmlFor="verification-key-name">Key name</label>
                    <input
                      id="verification-key-name"
                      aria-label="Verification key name"
                      type="text"
                      placeholder="e.g. Home server"
                      value={verificationName}
                      onChange={(event) => setVerificationName(event.target.value)}
                    />
                  </div>
                  <div className="crypto-field">
                    <div className="crypto-input-action">
                      <label className="crypto-field-label" htmlFor="verification-key-text">
                        SSH or OpenPGP Ed25519 public key
                      </label>
                      <button
                        type="button"
                        className="crypto-add"
                        onClick={() => document.getElementById("verification-key-file")?.click()}
                      >
                        Choose file…
                      </button>
                      <input
                        id="verification-key-file"
                        aria-label="Verification key file"
                        type="file"
                        accept=".pub,.asc,.gpg,.pgp,.key,.txt"
                        hidden
                        onChange={(event) =>
                          void readFile(
                            event.target.files?.[0],
                            setVerificationContents,
                            setVerificationName,
                            async (contents) => {
                              try {
                                await validateSshPublicKey(contents);
                                setVerificationError("");
                              } catch (error) {
                                setVerificationError(
                                  error instanceof Error ? error.message : String(error),
                                );
                              }
                            },
                          )
                        }
                      />
                    </div>
                    <textarea
                      id="verification-key-text"
                      aria-label="Verification key text"
                      placeholder="Paste public-key contents"
                      value={verificationContents}
                      onChange={(event) => setVerificationContents(event.target.value)}
                    />
                    {verificationError && (
                      <p role="alert" className="crypto-error">
                        {verificationError}
                      </p>
                    )}
                  </div>
                  <div className="crypto-key-actions">
                    <span className="crypto-help">Choose a file or paste text above.</span>
                    <button
                      type="button"
                      className="crypto-add"
                      disabled={
                        addingVerificationKey || draft.verificationKeys.length >= MAX_CRYPTO_KEYS
                      }
                      onClick={() => void addVerificationKey()}
                    >
                      {addingVerificationKey ? "Validating…" : "Add to list"}
                    </button>
                  </div>
                </div>
              )}
            </div>

            <div className="crypto-toggle-row">
              <div className="crypto-toggle-copy">
                <strong>Skip server identity verification</strong>
                <small>
                  Allow connecting without a matching trusted server key. This can expose you to
                  impersonation.
                </small>
              </div>
              <AsciiChatModalSwitch
                checked={draft.skipServerVerification}
                label="Skip server identity verification"
                onChange={() =>
                  update({
                    skipServerVerification: !draft.skipServerVerification,
                  })
                }
              />
            </div>
          </div>
        </section>
      </div>

      <footer className="crypto-modal-foot">
        <div className="crypto-storage">
          {persistUrlState ? (
            <>
              Saved on this browser · shared by Client and Discovery
              <br />
              Protected OpenPGP keys stay encrypted in browser storage.
            </>
          ) : (
            "Settings are managed by this application."
          )}
        </div>
        <div className="crypto-actions">
          <button type="button" className="crypto-secondary" onClick={close}>
            Cancel
          </button>
          <button
            type="button"
            className="crypto-primary"
            onClick={() => {
              if (passwordError) {
                setAuthError("Use a password between 8 and 255 characters, or clear the field.");
                return;
              }
              for (const key of settings.privateKeys) {
                if (
                  key.protectedOpenPgp &&
                  !draft.privateKeys.some((saved) => saved.contents === key.contents)
                ) {
                  forgetUnlockedBrowserKey(key.contents);
                }
              }
              onSave(draft);
            }}
          >
            Save security settings
          </button>
        </div>
      </footer>
    </Modal>
  );
}
