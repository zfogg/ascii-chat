import { useEffect, useState, useSyncExternalStore } from "react";
import { getUnlockedBrowserKeys, inspectPublicKey, subscribeBrowserKeyLocks, validateSshPrivateKey } from "./keys.js";
import type { CryptoSettings } from "./types.js";

interface KeyDetails {
  fingerprint: string;
  comment?: string | undefined;
}

type DetailsById = Record<string, KeyDetails | null>;

export async function sshFingerprint(publicKey: Uint8Array): Promise<string> {
  const algorithm = new TextEncoder().encode("ssh-ed25519");
  const blob = new Uint8Array(8 + algorithm.length + publicKey.length);
  const view = new DataView(blob.buffer);
  view.setUint32(0, algorithm.length);
  blob.set(algorithm, 4);
  view.setUint32(4 + algorithm.length, publicKey.length);
  blob.set(publicKey, 8 + algorithm.length);
  const digest = new Uint8Array(await crypto.subtle.digest("SHA-256", blob));
  return `SHA256:${btoa(String.fromCharCode(...digest)).replace(/=+$/, "")}`;
}

export function shortFingerprint(fingerprint: string): string {
  const digits = fingerprint.replace(/^SHA256:/, "");
  return `${digits.slice(0, 4)}…${digits.slice(-4)}`;
}

export function useKeyDetails(
  settings: Pick<CryptoSettings, "privateKeys" | "verificationKeys" | "activePrivateKeyId" | "authenticationEnabled">,
  enabled: boolean,
  all: boolean,
) {
  const { privateKeys, verificationKeys, activePrivateKeyId, authenticationEnabled } = settings;
  const unlockedKeys = useSyncExternalStore(subscribeBrowserKeyLocks, getUnlockedBrowserKeys, getUnlockedBrowserKeys);
  const [details, setDetails] = useState<{ publicKeys: DetailsById; privateKeys: DetailsById }>({
    publicKeys: {},
    privateKeys: {},
  });

  useEffect(() => {
    if (!enabled) return;
    let current = true;
    void (async () => {
      const publicEntries = await Promise.all(verificationKeys.map(async (key) => {
        try {
          const parsed = await inspectPublicKey(key.contents);
          const rawFingerprint = await sshFingerprint(parsed.bytes);
          const comment = parsed.comment?.replace(/[\p{Cc}\p{Cf}]/gu, " ").trim();
          return [key.id, {
            rawFingerprint,
            fingerprint: parsed.fingerprint?.toUpperCase() ?? rawFingerprint,
            comment: comment || undefined,
          }] as const;
        } catch {
          return [key.id, null] as const;
        }
      }));
      if (!current) return;
      const publicKeys = Object.fromEntries(publicEntries);

      const identities = all ? privateKeys : privateKeys.filter(
        (key) => authenticationEnabled && key.id === activePrivateKeyId,
      );
      const privateEntries = await Promise.all(identities.map(async (key) => {
        if (key.protectedOpenPgp && !unlockedKeys.has(key.contents.trim())) return [key.id, null] as const;
        let secret: Uint8Array | undefined;
        try {
          secret = await validateSshPrivateKey(key.contents);
          const rawFingerprint = await sshFingerprint(secret.subarray(32));
          const matches = publicEntries.map(([, entry]) => entry).filter(
            (entry) => entry?.rawFingerprint === rawFingerprint,
          );
          return [
            key.id,
            matches.find((entry) => entry?.comment) ?? matches[0] ?? {
              fingerprint: rawFingerprint,
            },
          ] as const;
        } catch {
          return [key.id, null] as const;
        } finally {
          secret?.fill(0);
        }
      }));
      if (current) setDetails({ publicKeys, privateKeys: Object.fromEntries(privateEntries) });
    })();
    return () => {
      current = false;
    };
  }, [privateKeys, verificationKeys, activePrivateKeyId, authenticationEnabled, enabled, all, unlockedKeys]);

  return { ...details, unlockedKeys };
}
