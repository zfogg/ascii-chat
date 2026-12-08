export type VerificationKeyTarget = "client-server" | "discovery-service";

export interface StoredIdentityKey {
  id: string;
  name: string;
  contents: string;
  protectedOpenPgp?: boolean;
}

export interface StoredVerificationKey {
  id: string;
  name: string;
  contents: string;
  target: VerificationKeyTarget;
}

export interface CryptoSettings {
  /** null follows the transport default: app crypto on for ws, off for wss. */
  customEncryption: boolean | null;
  authenticationEnabled: boolean;
  skipServerVerification: boolean;
  password: string;
  privateKeys: StoredIdentityKey[];
  activePrivateKeyId: string | null;
  verificationKeys: StoredVerificationKey[];
  activeVerificationKeyIds: Partial<Record<VerificationKeyTarget, string>>;
}
