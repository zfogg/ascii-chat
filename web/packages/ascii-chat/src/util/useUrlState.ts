import { type SetStateAction, useCallback, useEffect, useRef, useState } from "react";
import { migrateLegacyUrlState, readUrlValue, writeUrlValue } from "./urlState.js";

export function useUrlState<T>(
  key: string,
  initial: T | (() => T),
  fragment = false,
  migrateInitial?: (value: T) => T,
  enabled = true,
  migrateLegacy = false,
) {
  const [fallback] = useState(() => (initial instanceof Function ? initial() : initial));
  const [value, setValue] = useState(() => {
    const restored = enabled ? readUrlValue(key, fallback, fragment) : fallback;
    return migrateInitial ? migrateInitial(restored) : restored;
  });
  const current = useRef(value);
  const wasEnabled = useRef(enabled);
  const update = useCallback(
    (action: SetStateAction<T>) => {
      const next = action instanceof Function ? action(current.current) : action;
      current.current = next;
      if (enabled) writeUrlValue(key, next, fragment, fallback);
      setValue(next);
    },
    [key, fragment, fallback, enabled],
  );
  useEffect(() => {
    if (!enabled) {
      wasEnabled.current = false;
      return;
    }
    if (migrateLegacy) migrateLegacyUrlState();
    if (!wasEnabled.current) {
      const restored = readUrlValue(key, fallback, fragment);
      current.current = migrateInitial ? migrateInitial(restored) : restored;
      setValue(current.current);
    }
    wasEnabled.current = true;
    writeUrlValue(key, current.current, fragment, fallback);
    const restore = () => {
      const next = readUrlValue(key, fallback, fragment);
      current.current = next;
      setValue(next);
    };
    window.addEventListener("popstate", restore);
    window.addEventListener("hashchange", restore);
    return () => {
      window.removeEventListener("popstate", restore);
      window.removeEventListener("hashchange", restore);
    };
  }, [key, fragment, fallback, enabled, migrateInitial, migrateLegacy]);
  return [value, update] as const;
}
