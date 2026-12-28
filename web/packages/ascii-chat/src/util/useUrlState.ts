import { type SetStateAction, useCallback, useEffect, useRef, useState } from "react";
import { migrateLegacyUrlState, readUrlValue, writeUrlValue } from "./urlState.js";

export function useUrlState<T>(
  key: string,
  initial: T | (() => T),
  fragment = false,
  migrateInitial?: (value: T) => T,
  enabled = true,
  migrateLegacy = false,
  flat = false,
) {
  const [fallback] = useState(() => (initial instanceof Function ? initial() : initial));
  const [value, setValue] = useState(() => {
    const restored = enabled ? readUrlValue(key, fallback, fragment, flat) : fallback;
    return migrateInitial ? migrateInitial(restored) : restored;
  });
  const current = useRef(value);
  const wasEnabled = useRef(enabled);
  const migrateRef = useRef(migrateInitial);
  migrateRef.current = migrateInitial;
  const update = useCallback(
    (action: SetStateAction<T>) => {
      const next = action instanceof Function ? action(current.current) : action;
      current.current = next;
      if (enabled) writeUrlValue(key, next, fragment, fallback, flat);
      setValue(next);
    },
    [key, fragment, fallback, enabled, flat],
  );
  useEffect(() => {
    if (!enabled) {
      wasEnabled.current = false;
      return;
    }
    if (migrateLegacy) migrateLegacyUrlState();
    if (!wasEnabled.current) {
      const restored = readUrlValue(key, fallback, fragment, flat);
      current.current = migrateRef.current ? migrateRef.current(restored) : restored;
      setValue(current.current);
    }
    wasEnabled.current = true;
    writeUrlValue(key, current.current, fragment, fallback, flat);
    const restore = () => {
      const next = readUrlValue(key, fallback, fragment, flat);
      current.current = next;
      setValue(next);
    };
    window.addEventListener("popstate", restore);
    window.addEventListener("hashchange", restore);
    return () => {
      window.removeEventListener("popstate", restore);
      window.removeEventListener("hashchange", restore);
    };
  }, [key, fragment, fallback, enabled, migrateLegacy, flat]);
  return [value, update] as const;
}
