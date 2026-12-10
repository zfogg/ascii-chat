import { readUrlValue, writeUrlValue } from "../util/urlState.js";
const STORAGE_KEY = "ascii-chat.crypto-settings.v1";
export const MAX_CRYPTO_KEYS = 32;

import type { CryptoSettings, VerificationKeyTarget } from "./types.js";
export type {
  CryptoSettings,
  StoredIdentityKey,
  StoredVerificationKey,
  VerificationKeyTarget,
} from "./types.js";

export const DEFAULT_CRYPTO_SETTINGS: CryptoSettings = {
  customEncryption: null,
  authenticationEnabled: true,
  skipServerVerification: false,
  password: "",
  privateKeys: [],
  activePrivateKeyId: null,
  verificationKeys: [],
  activeVerificationKeyIds: {},
};

function loadStoredCryptoSettings(): CryptoSettings {
  if (typeof localStorage === "undefined") return DEFAULT_CRYPTO_SETTINGS;
  try {
    const parsed = JSON.parse(
      localStorage.getItem(STORAGE_KEY) || "null",
    ) as Partial<CryptoSettings> | null;
    if (!parsed) return DEFAULT_CRYPTO_SETTINGS;
    const privateKeys = Array.isArray(parsed.privateKeys)
      ? parsed.privateKeys.slice(0, MAX_CRYPTO_KEYS)
      : [];
    const verificationKeys = Array.isArray(parsed.verificationKeys)
      ? parsed.verificationKeys.slice(0, MAX_CRYPTO_KEYS)
      : [];
    const activePrivateKeyId = privateKeys.some((key) => key.id === parsed.activePrivateKeyId)
      ? parsed.activePrivateKeyId || null
      : null;
    const activeVerificationKeyIds = {
      ...parsed.activeVerificationKeyIds,
    };
    for (const target of ["client-server", "discovery-service"] as const) {
      if (
        !verificationKeys.some(
          (key) => key.id === activeVerificationKeyIds[target] && key.target === target,
        )
      ) {
        delete activeVerificationKeyIds[target];
      }
    }
    return {
      ...DEFAULT_CRYPTO_SETTINGS,
      ...parsed,
      privateKeys,
      activePrivateKeyId,
      verificationKeys,
      activeVerificationKeyIds,
    };
  } catch {
    return DEFAULT_CRYPTO_SETTINGS;
  }
}

export function saveCryptoSettings(settings: CryptoSettings): void {
  const previousUrl = window.location.href;
  try {
    writeCryptoUrl(settings);
    localStorage.setItem(
      STORAGE_KEY,
      JSON.stringify({
        ...settings,
        privateKeys: settings.privateKeys.slice(0, MAX_CRYPTO_KEYS),
        verificationKeys: settings.verificationKeys.slice(0, MAX_CRYPTO_KEYS),
      }),
    );
  } catch (error) {
    window.history.replaceState(window.history.state, "", previousUrl);
    throw error;
  }
}

export function getActivePrivateKey(settings: CryptoSettings): string | undefined {
  if (!settings.authenticationEnabled || !settings.activePrivateKeyId) return;
  const key = settings.privateKeys.find(
    (candidate) => candidate.id === settings.activePrivateKeyId,
  );
  if (!key) return;
  return key.contents;
}

export function getActivePassword(settings: CryptoSettings): string | undefined {
  return settings.authenticationEnabled && settings.password ? settings.password : undefined;
}

export function getActiveVerificationKey(
  settings: CryptoSettings,
  target: VerificationKeyTarget,
): string | undefined {
  const activeId = settings.activeVerificationKeyIds[target];
  if (!activeId) return;
  const key = settings.verificationKeys.find(
    (candidate) => candidate.id === activeId && candidate.target === target,
  );
  if (!key) return;
  return key.contents;
}

// Key material stays in browser storage; URLs carry selections and controls.
export function readCryptoUrl(settings: CryptoSettings): CryptoSettings {
  const controls = readUrlValue(
    "cryptoOptions",
    {
      customEncryption: settings.customEncryption,
      authenticationEnabled: settings.authenticationEnabled,
      skipServerVerification: settings.skipServerVerification,
      activePrivateKeyId: settings.activePrivateKeyId,
      activeVerificationKeyIds: settings.activeVerificationKeyIds,
    },
    false,
    true,
  );
  const encryption = readUrlValue(
    "cryptoOptions",
    {
      customEncryption: null as boolean | null,
    },
    false,
    true,
  );
  const identity = readUrlValue(
    "cryptoOptions",
    {
      activePrivateKeyId: null as string | null,
    },
    false,
    true,
  );
  const params = new URLSearchParams(window.location.search);
  let legacy: Record<string, unknown> = {};
  try {
    legacy = JSON.parse(params.get("cryptoOptions") || "{}");
  } catch {
    // Ignore malformed legacy values.
  }
  if (params.has("customEncryption") || Object.hasOwn(legacy ?? {}, "customEncryption")) {
    controls.customEncryption = encryption.customEncryption;
  }
  if (params.has("activePrivateKeyId") || Object.hasOwn(legacy ?? {}, "activePrivateKeyId")) {
    controls.activePrivateKeyId = identity.activePrivateKeyId;
  }
  return {
    ...settings,
    ...controls,
    password: readUrlValue("password", settings.password, true),
  };
}
export function writeCryptoUrl(settings: CryptoSettings): void {
  const defaults = loadStoredCryptoSettings();
  writeUrlValue(
    "cryptoOptions",
    {
      customEncryption: settings.customEncryption,
      authenticationEnabled: settings.authenticationEnabled,
      skipServerVerification: settings.skipServerVerification,
      activePrivateKeyId: settings.activePrivateKeyId,
      activeVerificationKeyIds: settings.activeVerificationKeyIds,
    },
    false,
    defaults,
    true,
  );
  writeUrlValue("password", settings.password, true, defaults.password);
}
export function loadCryptoSettings(): CryptoSettings {
  let settings = loadStoredCryptoSettings();
  if (readUrlValue("crypto", false)) {
    try {
      const draft = JSON.parse(
        sessionStorage.getItem("ascii-chat.crypto-draft") || "null",
      ) as CryptoSettings | null;
      if (draft) {
        settings = {
          ...settings,
          privateKeys: draft.privateKeys,
          verificationKeys: draft.verificationKeys,
        };
      }
    } catch {
      // Ignore an unavailable or malformed draft; saved keys remain usable.
    }
  }
  return readCryptoUrl(settings);
}
