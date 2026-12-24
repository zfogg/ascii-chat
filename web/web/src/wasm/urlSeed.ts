import {
  configureWasmSeed,
  setWasmSeedPolicy,
  type WasmSeedTarget,
} from "@ascii-chat/shared/wasm";

/** Route seed changes through the initialized C module before changing history. */
export function installWasmUrlSeed(): void {
  let initialized: { target: WasmSeedTarget; seed: string | null } | undefined;
  setWasmSeedPolicy({
    read: () =>
      initialized
        ? initialized.seed
        : new URLSearchParams(window.location.search).get("seed"),
    initialized(target, seed) {
      initialized ??= { target, seed };
    },
  });

  const check = (url: URL) => {
    const seed = url.searchParams.get("seed");
    if (initialized && seed !== initialized.seed) {
      configureWasmSeed(initialized.target, seed);
    }
  };
  for (const key of ["pushState", "replaceState"] as const) {
    const original = window.history[key];
    window.history[key] = function (data, unused, url) {
      if (url == null) {
        original.call(this, data, unused, url);
        return;
      }
      const current = new URL(window.location.href);
      const next = new URL(url, current);
      if (next.origin === current.origin) {
        const seed = initialized
          ? initialized.seed
          : current.searchParams.get("seed");
        // Internal mode links omit query settings. Keep the page seed on route changes.
        if (
          next.pathname !== current.pathname &&
          !next.searchParams.has("seed") &&
          seed !== null
        ) {
          next.searchParams.set("seed", seed);
        }
        check(next);
      }
      original.call(this, data, unused, next);
    };
  }
  window.addEventListener("popstate", () =>
    check(new URL(window.location.href)),
  );
}
