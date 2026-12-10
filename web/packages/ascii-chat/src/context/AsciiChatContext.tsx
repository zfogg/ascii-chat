import {
  createContext,
  type Dispatch,
  type ReactNode,
  type SetStateAction,
  useContext,
  useMemo,
  useState,
  useSyncExternalStore,
} from "react";
import { DEFAULT_CRYPTO_SETTINGS, type CryptoSettings } from "../crypto/settings.js";
import { getUnlockedBrowserKeys, subscribeBrowserKeyLocks } from "../crypto/keys.js";
import type { AsciiChatOptions } from "../options.js";

export interface AsciiChatDevicePreferences {
  cameraId: string;
  microphoneId: string;
  speakerId: string;
}

export interface AsciiChatContextValue {
  options: AsciiChatOptions;
  setOptions: Dispatch<SetStateAction<AsciiChatOptions>>;
  cryptoSettings: CryptoSettings;
  setCryptoSettings: Dispatch<SetStateAction<CryptoSettings>>;
  unlockedKeys: ReadonlySet<string>;
  devicePreferences: AsciiChatDevicePreferences;
  setDevicePreferences: Dispatch<SetStateAction<AsciiChatDevicePreferences>>;
  connection: Record<string, string>;
  setConnection: Dispatch<SetStateAction<Record<string, string>>>;
}

export const AsciiChatContext = createContext<AsciiChatContextValue | null>(null);

export interface AsciiChatProviderProps {
  children: ReactNode;
  initialOptions?: AsciiChatOptions;
  initialCryptoSettings?: CryptoSettings | (() => CryptoSettings);
  initialDevicePreferences?: AsciiChatDevicePreferences | (() => AsciiChatDevicePreferences);
}

export function AsciiChatProvider({
  children,
  initialOptions = {},
  initialCryptoSettings = DEFAULT_CRYPTO_SETTINGS,
  initialDevicePreferences = { cameraId: "", microphoneId: "", speakerId: "" },
}: AsciiChatProviderProps) {
  const [options, setOptions] = useState(initialOptions);
  const [cryptoSettings, setCryptoSettings] = useState(initialCryptoSettings);
  const unlockedKeys = useSyncExternalStore(
    subscribeBrowserKeyLocks,
    getUnlockedBrowserKeys,
    getUnlockedBrowserKeys,
  );
  const [devicePreferences, setDevicePreferences] = useState(initialDevicePreferences);
  const [connection, setConnection] = useState<Record<string, string>>({});
  const value = useMemo(
    () => ({
      options,
      setOptions,
      cryptoSettings,
      setCryptoSettings,
      unlockedKeys,
      devicePreferences,
      setDevicePreferences,
      connection,
      setConnection,
    }),
    [options, cryptoSettings, unlockedKeys, devicePreferences, connection],
  );
  return <AsciiChatContext.Provider value={value}>{children}</AsciiChatContext.Provider>;
}

export function useAsciiChatContext(): AsciiChatContextValue {
  const context = useContext(AsciiChatContext);
  if (!context) throw new Error("useAsciiChatContext requires AsciiChatProvider");
  return context;
}
