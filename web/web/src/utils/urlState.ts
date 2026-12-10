export * from "ascii-chat/util";
import {
  readUrlValue as readPackageUrlValue,
  writeUrlValue as writePackageUrlValue,
} from "ascii-chat/util";

export function readUrlValue<T>(key: string, fallback: T, fragment = false): T {
  return readPackageUrlValue(key, fallback, fragment, true);
}

export function writeUrlValue(
  key: string,
  value: unknown,
  fragment = false,
  defaults?: unknown,
): void {
  writePackageUrlValue(key, value, fragment, defaults, true);
}
