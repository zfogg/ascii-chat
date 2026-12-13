export * from "ascii-chat/util";
import { useUrlState as usePackageUrlState } from "ascii-chat/util";

export function useUrlState<T>(
  key: string,
  initial: T | (() => T),
  fragment = false,
  migrateInitial?: (value: T) => T,
  enabled = true,
) {
  return usePackageUrlState(key, initial, fragment, migrateInitial, enabled, true, true);
}
